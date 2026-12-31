/******************************************************************************
- Filename:    omnivault_m4.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Clean-room POSIX m4 Macro Processor built on Layer 0 arch-utils
               (utility_lexer_cfg_m4, utility_expr WRAP32, utility_slice).
               Pure ANSI C89, zero <ctype.h>, zero //, zero %zu/%lld,
               ASan/UBSan clean, static musl 128 KB stack safe.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "omnivault_m4.h"
#include "utility_slice.h"
#include "utility_arena.h"
#include "utility_lexer.h"
#include "utility_expression.h"

/* --- Hard Security & Static-musl Stack Safety Caps --- */
#define M4_MAX_FRAME_DEPTH    128U
#define M4_MAX_CALL_DEPTH      64U
#define M4_MAX_EXPANSIONS  100000U
#define M4_MAX_OUTPUT_BYTES   ((size_t)(16U * 1024U * 1024U))
#define M4_MAX_FILE_BYTES     ((size_t)(4U * 1024U * 1024U))
#define M4_MAX_WRAP_ITEMS     256U
#define M4_MAX_INC_DIRS        32U
#define M4_MAX_DIVS            10U
#define M4_DELIM_MAX           32U
#define M4_SYMTAB_BUCKETS     256U

/* --- Pure ASCII Helpers (Zero <ctype.h>) --- */
static int m4_is_space(unsigned char c) {
    return (c == (unsigned char)' '  || c == (unsigned char)'\t' ||
            c == (unsigned char)'\n' || c == (unsigned char)'\r' ||
            c == (unsigned char)'\v' || c == (unsigned char)'\f') ? 1 : 0;
}

static int m4_is_digit(unsigned char c) {
    return (c >= (unsigned char)'0' && c <= (unsigned char)'9') ? 1 : 0;
}

/* --- Owned Growable Byte Buffer --- */
typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} m4_buf_t;

static void m4_buf_init(m4_buf_t *b) {
    b->data = NULL;
    b->len = 0U;
    b->cap = 0U;
}

static void m4_buf_free(m4_buf_t *b) {
    if (b && b->data) {
        free(b->data);
    }
    if (b) {
        b->data = NULL;
        b->len = 0U;
        b->cap = 0U;
    }
}

static int m4_buf_reserve(m4_buf_t *b, size_t extra, size_t hard_cap) {
    size_t need;
    size_t ncap;
    char *nb;

    if (!b) return -1;
    if (extra > hard_cap || b->len > hard_cap - extra) {
        return -1;
    }
    need = b->len + extra + 1U;
    if (need <= b->cap) {
        return 0;
    }
    ncap = (b->cap == 0U) ? 64U : b->cap;
    while (ncap < need) {
        if (ncap > (hard_cap + 1U) / 2U) {
            ncap = hard_cap + 1U;
            break;
        }
        ncap *= 2U;
    }
    if (ncap < need) {
        return -1;
    }
    nb = (char *)realloc(b->data, ncap);
    if (!nb) {
        return -1;
    }
    b->data = nb;
    b->cap = ncap;
    return 0;
}

static int m4_buf_append(m4_buf_t *b, const char *s, size_t n, size_t hard_cap) {
    if (!b || (!s && n > 0U)) return -1;
    if (m4_buf_reserve(b, n, hard_cap) != 0) return -1;
    if (n > 0U) {
        memcpy(b->data + b->len, s, n);
        b->len += n;
    }
    b->data[b->len] = '\0';
    return 0;
}

static int m4_buf_append_cstr(m4_buf_t *b, const char *s, size_t hard_cap) {
    if (!s) return 0;
    return m4_buf_append(b, s, strlen(s), hard_cap);
}

static int m4_buf_append_ch(m4_buf_t *b, char c, size_t hard_cap) {
    return m4_buf_append(b, &c, 1U, hard_cap);
}

/* --- Forward Declarations --- */
typedef struct m4_ctx m4_ctx_t;

typedef struct {
    char  *data;
    size_t len;
} m4_arg_t;

typedef struct {
    m4_arg_t *items;
    size_t    count;
    size_t    cap;
} m4_arglist_t;

typedef void (*m4_builtin_fn)(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out);

typedef struct m4_def {
    int            is_builtin;
    int            needs_paren;
    m4_builtin_fn  fn;
    char          *body;
    size_t         body_len;
    struct m4_def *prev;
} m4_def_t;

typedef struct m4_sym {
    char          *name;
    size_t         name_len;
    m4_def_t      *top;
    struct m4_sym *next;
} m4_sym_t;

/* Input frame owns its own heap buffer (NEVER tied to arg scratch arena!) */
typedef struct {
    char            *owned_buf;
    size_t           buf_len;
    utility_lexer_t  lex;
    int              is_file;
} m4_frame_t;

struct m4_ctx {
    m4_frame_t   frames[M4_MAX_FRAME_DEPTH];
    size_t       frame_depth;
    size_t       call_depth;
    size_t       expansion_count;
    size_t       total_emitted;

    m4_sym_t    *buckets[M4_SYMTAB_BUCKETS];

    char         lquote[M4_DELIM_MAX];
    size_t       lquote_len;
    char         rquote[M4_DELIM_MAX];
    size_t       rquote_len;
    char         com_start[M4_DELIM_MAX];
    size_t       com_start_len;
    char         com_end[M4_DELIM_MAX];
    size_t       com_end_len;

    int          cur_div; /* 0 = stdout/out_mem, 1..9 = buffered, <0 = discard */
    m4_buf_t     divs[M4_MAX_DIVS];

    char        *wraps[M4_MAX_WRAP_ITEMS];
    size_t       wrap_lens[M4_MAX_WRAP_ITEMS];
    size_t       wrap_count;

    const char  *inc_dirs[M4_MAX_INC_DIRS];
    size_t       inc_dir_count;

    FILE        *out_fp;     /* non-NULL when streaming to FILE* */
    m4_buf_t    *out_mem;    /* non-NULL when capturing into memory buffer */
    FILE        *err_fp;

    int          exited;
    int          exit_code;
    int          faulted;
};

/* --- Symbol Table Helpers --- */
static unsigned long m4_hash_bytes(const char *s, size_t n) {
    unsigned long h = 5381UL;
    size_t i;
    for (i = 0U; i < n; i++) {
        h = ((h << 5) + h) ^ (unsigned long)(unsigned char)s[i];
    }
    return h;
}

static m4_sym_t *m4_sym_find(m4_ctx_t *ctx, const char *name, size_t len) {
    unsigned long h = m4_hash_bytes(name, len) % M4_SYMTAB_BUCKETS;
    m4_sym_t *s = ctx->buckets[h];
    while (s) {
        if (s->name_len == len && (len == 0U || memcmp(s->name, name, len) == 0)) {
            return s;
        }
        s = s->next;
    }
    return NULL;
}

static m4_sym_t *m4_sym_get_or_create(m4_ctx_t *ctx, const char *name, size_t len) {
    unsigned long h = m4_hash_bytes(name, len) % M4_SYMTAB_BUCKETS;
    m4_sym_t *s = m4_sym_find(ctx, name, len);
    if (s) return s;

    s = (m4_sym_t *)calloc(1U, sizeof(m4_sym_t));
    if (!s) return NULL;
    s->name = (char *)malloc(len + 1U);
    if (!s->name) {
        free(s);
        return NULL;
    }
    if (len > 0U) {
        memcpy(s->name, name, len);
    }
    s->name[len] = '\0';
    s->name_len = len;
    s->next = ctx->buckets[h];
    ctx->buckets[h] = s;
    return s;
}

static void m4_def_free_one(m4_def_t *d) {
    if (!d) return;
    if (d->body) free(d->body);
    free(d);
}

static int m4_define_user(m4_ctx_t *ctx, const char *name, size_t nlen,
                          const char *body, size_t blen, int is_push) {
    m4_sym_t *s;
    m4_def_t *d;
    if (!name || nlen == 0U) return 0;
    s = m4_sym_get_or_create(ctx, name, nlen);
    if (!s) return -1;

    d = (m4_def_t *)calloc(1U, sizeof(m4_def_t));
    if (!d) return -1;
    d->is_builtin = 0;
    d->needs_paren = 0;
    d->body = (char *)malloc(blen + 1U);
    if (!d->body) {
        free(d);
        return -1;
    }
    if (blen > 0U) {
        memcpy(d->body, body, blen);
    }
    d->body[blen] = '\0';
    d->body_len = blen;

    if (is_push) {
        d->prev = s->top;
        s->top = d;
    } else {
        /* POSIX define replaces top definition (preserving pushdef stack below if any?
           POSIX/GNU m4: define replaces top entry if present, else pushes) */
        if (s->top) {
            m4_def_t *old = s->top;
            d->prev = old->prev;
            s->top = d;
            m4_def_free_one(old);
        } else {
            d->prev = NULL;
            s->top = d;
        }
    }
    return 0;
}

static int m4_define_builtin(m4_ctx_t *ctx, const char *name, int needs_paren, m4_builtin_fn fn) {
    m4_sym_t *s = m4_sym_get_or_create(ctx, name, strlen(name));
    m4_def_t *d;
    if (!s) return -1;
    d = (m4_def_t *)calloc(1U, sizeof(m4_def_t));
    if (!d) return -1;
    d->is_builtin = 1;
    d->needs_paren = needs_paren;
    d->fn = fn;
    d->prev = s->top;
    s->top = d;
    return 0;
}

static void m4_undefine(m4_ctx_t *ctx, const char *name, size_t nlen) {
    m4_sym_t *s = m4_sym_find(ctx, name, nlen);
    m4_def_t *cur;
    if (!s) return;
    cur = s->top;
    while (cur) {
        m4_def_t *prev = cur->prev;
        m4_def_free_one(cur);
        cur = prev;
    }
    s->top = NULL;
}

static void m4_popdef(m4_ctx_t *ctx, const char *name, size_t nlen) {
    m4_sym_t *s = m4_sym_find(ctx, name, nlen);
    m4_def_t *old;
    if (!s || !s->top) return;
    old = s->top;
    s->top = old->prev;
    m4_def_free_one(old);
}

/* --- Lexer Delimiter Sync Across All Active Input Frames --- */
static void m4_apply_delims_to_lexer(const m4_ctx_t *ctx, utility_lexer_t *lex) {
    utility_slice_t lq, rq, cs, ce;

    lq.data = (ctx->lquote_len > 0U) ? ctx->lquote : NULL;
    lq.len  = ctx->lquote_len;
    rq.data = (ctx->rquote_len > 0U) ? ctx->rquote : NULL;
    rq.len  = ctx->rquote_len;
    cs.data = (ctx->com_start_len > 0U) ? ctx->com_start : NULL;
    cs.len  = ctx->com_start_len;
    ce.data = (ctx->com_end_len > 0U) ? ctx->com_end : NULL;
    ce.len  = ctx->com_end_len;

    if (ctx->lquote_len > 0U && ctx->rquote_len > 0U &&
        !(ctx->lquote_len == ctx->rquote_len &&
          memcmp(ctx->lquote, ctx->rquote, ctx->lquote_len) == 0)) {
        lex->cfg.flags |= UTILITY_LEX_FLAG_NESTED_QUOTES;
    } else {
        lex->cfg.flags &= ~UTILITY_LEX_FLAG_NESTED_QUOTES;
    }

    (void)utility_lexer_set_quotes(lex, lq, rq);
    (void)utility_lexer_set_comments(lex, cs, ce);
}

static void m4_sync_all_lexers(m4_ctx_t *ctx) {
    size_t i;
    for (i = 0U; i < ctx->frame_depth; i++) {
        m4_apply_delims_to_lexer(ctx, &ctx->frames[i].lex);
    }
}

/* --- Input Frame Push / Pop (Each Frame Owns Its Own Heap Buffer!) --- */
static int m4_push_input_copy(m4_ctx_t *ctx, const char *data, size_t len, int is_file) {
    char *copy;
    m4_frame_t *fr;
    utility_lexer_cfg_t lcfg;
    utility_slice_t sl;

    if (len == 0U && !is_file) {
        return 0;
    }
    if (ctx->frame_depth >= M4_MAX_FRAME_DEPTH) {
        if (ctx->err_fp) {
            fprintf(ctx->err_fp, "m4: maximum expansion/include depth (%lu) exceeded\n",
                    (unsigned long)M4_MAX_FRAME_DEPTH);
        }
        ctx->faulted = 1;
        return -1;
    }
    copy = (char *)malloc(len + 1U);
    if (!copy) {
        ctx->faulted = 1;
        return -1;
    }
    if (len > 0U) {
        memcpy(copy, data, len);
    }
    copy[len] = '\0';

    fr = &ctx->frames[ctx->frame_depth];
    fr->owned_buf = copy;
    fr->buf_len = len;
    fr->is_file = is_file;

    lcfg = utility_lexer_cfg_m4();
    sl.data = copy;
    sl.len = len;
    if (utility_lexer_init(&fr->lex, sl, &lcfg, NULL) != UTILITY_SUCCESS) {
        free(copy);
        ctx->faulted = 1;
        return -1;
    }
    m4_apply_delims_to_lexer(ctx, &fr->lex);
    ctx->frame_depth++;
    return 0;
}

static void m4_pop_frame(m4_ctx_t *ctx) {
    m4_frame_t *fr;
    if (ctx->frame_depth == 0U) return;
    ctx->frame_depth--;
    fr = &ctx->frames[ctx->frame_depth];
    if (fr->owned_buf) {
        free(fr->owned_buf);
        fr->owned_buf = NULL;
    }
    fr->buf_len = 0U;
}

static int m4_next_token(m4_ctx_t *ctx, utility_token_t *out) {
    utility_diag_t diag;
    while (ctx->frame_depth > 0U) {
        m4_frame_t *fr = &ctx->frames[ctx->frame_depth - 1U];
        utility_error_t rc = utility_lexer_next(&fr->lex, out, &diag);
        if (rc != UTILITY_SUCCESS) {
            if (ctx->err_fp) {
                fprintf(ctx->err_fp, "m4: lex error at %lu:%lu: %s\n",
                        (unsigned long)diag.line, (unsigned long)diag.col,
                        diag.msg ? diag.msg : "error");
            }
            ctx->faulted = 1;
            return -1;
        }
        if (out->kind == UTILITY_TOK_EOF) {
            m4_pop_frame(ctx);
            continue;
        }
        return 1;
    }
    out->kind = UTILITY_TOK_EOF;
    out->lexeme = utility_slice_empty();
    out->payload = utility_slice_empty();
    return 0;
}

static int m4_peek_token(m4_ctx_t *ctx, utility_token_t *out) {
    utility_diag_t diag;
    while (ctx->frame_depth > 0U) {
        m4_frame_t *fr = &ctx->frames[ctx->frame_depth - 1U];
        utility_error_t rc = utility_lexer_peek(&fr->lex, out, &diag);
        if (rc != UTILITY_SUCCESS) {
            ctx->faulted = 1;
            return -1;
        }
        if (out->kind == UTILITY_TOK_EOF) {
            m4_pop_frame(ctx);
            continue;
        }
        return 1;
    }
    out->kind = UTILITY_TOK_EOF;
    out->lexeme = utility_slice_empty();
    out->payload = utility_slice_empty();
    return 0;
}

/* --- Output & Diversion Sink --- */
static int m4_emit_raw(m4_ctx_t *ctx, m4_buf_t *target_arg, const char *data, size_t len) {
    if (len == 0U) return 0;
    if (target_arg) {
        if (m4_buf_append(target_arg, data, len, M4_MAX_OUTPUT_BYTES) != 0) {
            ctx->faulted = 1;
            return -1;
        }
        return 0;
    }
    if (ctx->cur_div < 0) {
        return 0; /* Discard diversion */
    }
    if (len > M4_MAX_OUTPUT_BYTES || ctx->total_emitted > M4_MAX_OUTPUT_BYTES - len) {
        if (ctx->err_fp) {
            fprintf(ctx->err_fp, "m4: maximum output byte limit (%lu) exceeded\n",
                    (unsigned long)M4_MAX_OUTPUT_BYTES);
        }
        ctx->faulted = 1;
        return -1;
    }
    ctx->total_emitted += len;

    if (ctx->cur_div == 0) {
        if (ctx->out_mem) {
            if (m4_buf_append(ctx->out_mem, data, len, M4_MAX_OUTPUT_BYTES) != 0) {
                ctx->faulted = 1;
                return -1;
            }
        } else if (ctx->out_fp) {
            if (fwrite(data, 1U, len, ctx->out_fp) != len) {
                ctx->faulted = 1;
                return -1;
            }
        }
    } else if (ctx->cur_div >= 1 && ctx->cur_div < (int)M4_MAX_DIVS) {
        if (m4_buf_append(&ctx->divs[ctx->cur_div], data, len, M4_MAX_OUTPUT_BYTES) != 0) {
            ctx->faulted = 1;
            return -1;
        }
    }
    return 0;
}

/* --- Argument List Management --- */
static void m4_arglist_init(m4_arglist_t *al) {
    al->items = NULL;
    al->count = 0U;
    al->cap = 0U;
}

static void m4_arglist_free(m4_arglist_t *al) {
    size_t i;
    if (!al) return;
    for (i = 0U; i < al->count; i++) {
        if (al->items[i].data) free(al->items[i].data);
    }
    if (al->items) free(al->items);
    al->items = NULL;
    al->count = 0U;
    al->cap = 0U;
}

static int m4_arglist_push(m4_arglist_t *al, const char *s, size_t len) {
    char *copy;
    if (al->count >= al->cap) {
        size_t ncap = (al->cap == 0U) ? 8U : (al->cap * 2U);
        m4_arg_t *ni = (m4_arg_t *)realloc(al->items, ncap * sizeof(m4_arg_t));
        if (!ni) return -1;
        al->items = ni;
        al->cap = ncap;
    }
    copy = (char *)malloc(len + 1U);
    if (!copy) return -1;
    if (len > 0U) memcpy(copy, s, len);
    copy[len] = '\0';
    al->items[al->count].data = copy;
    al->items[al->count].len = len;
    al->count++;
    return 0;
}

static const char *m4_arg_cstr(const m4_arglist_t *al, size_t idx, size_t *out_len) {
    if (!al || idx >= al->count) {
        if (out_len) *out_len = 0U;
        return "";
    }
    if (out_len) *out_len = al->items[idx].len;
    return al->items[idx].data ? al->items[idx].data : "";
}

/* --- File Reader Helper (Bounded + Path Hygiene) --- */
static int m4_read_file_bounded(m4_ctx_t *ctx, const char *path, char **out_buf, size_t *out_len) {
    FILE *fp = NULL;
    long sz;
    char *buf;
    size_t got;
    size_t i;

    if (!path || path[0] == '\0') return -1;
    *out_buf = NULL;
    *out_len = 0U;

    fp = fopen(path, "rb");
    if (!fp && path[0] != '/') {
        for (i = 0U; i < ctx->inc_dir_count && !fp; i++) {
            size_t dlen = strlen(ctx->inc_dirs[i]);
            size_t plen = strlen(path);
            char *full = (char *)malloc(dlen + plen + 2U);
            if (!full) return -1;
            memcpy(full, ctx->inc_dirs[i], dlen);
            full[dlen] = '/';
            memcpy(full + dlen + 1U, path, plen + 1U);
            fp = fopen(full, "rb");
            free(full);
        }
    }
    if (!fp) return -1;

    if (fseek(fp, 0L, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    sz = ftell(fp);
    if (sz < 0L || (size_t)sz > M4_MAX_FILE_BYTES) {
        fclose(fp);
        return -1;
    }
    rewind(fp);

    buf = (char *)malloc((size_t)sz + 1U);
    if (!buf) {
        fclose(fp);
        return -1;
    }
    got = 0U;
    if (sz > 0L) {
        got = fread(buf, 1U, (size_t)sz, fp);
        if (got != (size_t)sz) {
            free(buf);
            fclose(fp);
            return -1;
        }
    }
    buf[got] = '\0';
    fclose(fp);
    *out_buf = buf;
    *out_len = got;
    return 0;
}

static int m4_parse_int_strict(const char *s, long *out_val) {
    char *endp = NULL;
    long v;
    if (!s) return -1;
    while (m4_is_space((unsigned char)*s)) s++;
    if (*s == '\0') return -1;
    v = strtol(s, &endp, 10);
    if (endp == s) return -1;
    while (m4_is_space((unsigned char)*endp)) endp++;
    if (*endp != '\0') return -1;
    *out_val = v;
    return 0;
}

/* Forward decl for recursive macro expansion during argument collection */
static int m4_expand_one_token(m4_ctx_t *ctx, const utility_token_t *tok, m4_buf_t *target_arg);

/* --- Built-In Implementations --- */

static void bi_define(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t nlen = 0U, blen = 0U;
    const char *name = m4_arg_cstr(args, 1U, &nlen);
    const char *body = m4_arg_cstr(args, 2U, &blen);
    (void)out;
    if (nlen > 0U) {
        if (m4_define_user(ctx, name, nlen, body, blen, 0) != 0) {
            ctx->faulted = 1;
        }
    }
}

static void bi_pushdef(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t nlen = 0U, blen = 0U;
    const char *name = m4_arg_cstr(args, 1U, &nlen);
    const char *body = m4_arg_cstr(args, 2U, &blen);
    (void)out;
    if (nlen > 0U) {
        if (m4_define_user(ctx, name, nlen, body, blen, 1) != 0) {
            ctx->faulted = 1;
        }
    }
}

static void bi_popdef(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t i;
    (void)out;
    for (i = 1U; i < args->count; i++) {
        size_t nlen = 0U;
        const char *name = m4_arg_cstr(args, i, &nlen);
        m4_popdef(ctx, name, nlen);
    }
}

static void bi_undefine(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t i;
    (void)out;
    for (i = 1U; i < args->count; i++) {
        size_t nlen = 0U;
        const char *name = m4_arg_cstr(args, i, &nlen);
        m4_undefine(ctx, name, nlen);
    }
}

static void bi_defn(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t i;
    for (i = 1U; i < args->count; i++) {
        size_t nlen = 0U;
        const char *name = m4_arg_cstr(args, i, &nlen);
        m4_sym_t *s = m4_sym_find(ctx, name, nlen);
        if (!s || !s->top) continue;
        if (s->top->is_builtin) {
            if (ctx->err_fp) {
                fprintf(ctx->err_fp, "m4: defn: builtin '%s' cannot be serialized to text\n", name);
            }
            continue;
        }
        /* Always wrap in CURRENT lquote / rquote */
        (void)m4_buf_append(out, ctx->lquote, ctx->lquote_len, M4_MAX_OUTPUT_BYTES);
        (void)m4_buf_append(out, s->top->body, s->top->body_len, M4_MAX_OUTPUT_BYTES);
        (void)m4_buf_append(out, ctx->rquote, ctx->rquote_len, M4_MAX_OUTPUT_BYTES);
    }
}

static void bi_ifdef(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t nlen = 0U;
    const char *name = m4_arg_cstr(args, 1U, &nlen);
    m4_sym_t *s = m4_sym_find(ctx, name, nlen);
    if (s && s->top) {
        size_t tlen = 0U;
        const char *tval = m4_arg_cstr(args, 2U, &tlen);
        (void)m4_buf_append(out, tval, tlen, M4_MAX_OUTPUT_BYTES);
    } else if (args->count > 3U) {
        size_t flen = 0U;
        const char *fval = m4_arg_cstr(args, 3U, &flen);
        (void)m4_buf_append(out, fval, flen, M4_MAX_OUTPUT_BYTES);
    }
}

static void bi_ifelse(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t i = 1U;
    (void)ctx;
    if (args->count < 3U) return;
    while (i + 2U < args->count) {
        size_t alen = 0U, blen = 0U;
        const char *a = m4_arg_cstr(args, i, &alen);
        const char *b = m4_arg_cstr(args, i + 1U, &blen);
        if (alen == blen && (alen == 0U || memcmp(a, b, alen) == 0)) {
            size_t rlen = 0U;
            const char *res = m4_arg_cstr(args, i + 2U, &rlen);
            (void)m4_buf_append(out, res, rlen, M4_MAX_OUTPUT_BYTES);
            return;
        }
        i += 3U;
    }
    if (i < args->count) {
        size_t dlen = 0U;
        const char *def = m4_arg_cstr(args, i, &dlen);
        (void)m4_buf_append(out, def, dlen, M4_MAX_OUTPUT_BYTES);
    }
}

static void bi_dnl(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    utility_token_t tok;
    (void)args;
    (void)out;
    while (m4_next_token(ctx, &tok) == 1) {
        if (tok.kind == UTILITY_TOK_NEWLINE) {
            break;
        }
    }
}

static void bi_changequote(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    (void)out;
    if (args->count <= 1U || (args->count == 2U && args->items[1].len == 0U)) {
        /* changequote or changequote() restores defaults ` and ' */
        ctx->lquote[0] = '`'; ctx->lquote[1] = '\0'; ctx->lquote_len = 1U;
        ctx->rquote[0] = '\''; ctx->rquote[1] = '\0'; ctx->rquote_len = 1U;
    } else {
        size_t llen = 0U, rlen = 0U;
        const char *lq = m4_arg_cstr(args, 1U, &llen);
        const char *rq = (args->count >= 3U) ? m4_arg_cstr(args, 2U, &rlen) : "'";
        if (args->count < 3U) rlen = 1U;

        if (llen == 0U) {
            /* changequote(,) (empty start quote) disables quoting */
            ctx->lquote[0] = '\0'; ctx->lquote_len = 0U;
            ctx->rquote[0] = '\0'; ctx->rquote_len = 0U;
        } else {
            if (llen >= M4_DELIM_MAX) llen = M4_DELIM_MAX - 1U;
            if (rlen >= M4_DELIM_MAX) rlen = M4_DELIM_MAX - 1U;
            if (rlen == 0U) {
                rq = "'";
                rlen = 1U;
            }
            memcpy(ctx->lquote, lq, llen);
            ctx->lquote[llen] = '\0';
            ctx->lquote_len = llen;
            memcpy(ctx->rquote, rq, rlen);
            ctx->rquote[rlen] = '\0';
            ctx->rquote_len = rlen;
        }
    }
    m4_sync_all_lexers(ctx);
}

static void bi_changecom(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    (void)out;
    if (args->count <= 1U) {
        /* POSIX m4: changecom() with 0 args DISABLES comments! */
        ctx->com_start[0] = '\0'; ctx->com_start_len = 0U;
        ctx->com_end[0] = '\0';   ctx->com_end_len = 0U;
    } else {
        size_t slen = 0U, elen = 0U;
        const char *cs = m4_arg_cstr(args, 1U, &slen);
        const char *ce = (args->count >= 3U) ? m4_arg_cstr(args, 2U, &elen) : "";
        if (slen == 0U) {
            ctx->com_start[0] = '\0'; ctx->com_start_len = 0U;
            ctx->com_end[0] = '\0';   ctx->com_end_len = 0U;
        } else {
            if (slen >= M4_DELIM_MAX) slen = M4_DELIM_MAX - 1U;
            if (elen >= M4_DELIM_MAX) elen = M4_DELIM_MAX - 1U;
            memcpy(ctx->com_start, cs, slen);
            ctx->com_start[slen] = '\0';
            ctx->com_start_len = slen;
            if (elen > 0U) {
                memcpy(ctx->com_end, ce, elen);
                ctx->com_end[elen] = '\0';
                ctx->com_end_len = elen;
            } else {
                /* Empty com_end in utility_lexer means line comment to '\n' */
                ctx->com_end[0] = '\0';
                ctx->com_end_len = 0U;
            }
        }
    }
    m4_sync_all_lexers(ctx);
}

static void bi_eval(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t elen = 0U;
    const char *expr_s = m4_arg_cstr(args, 1U, &elen);
    long radix = 10L;
    long minw = 0L;
    utility_expr_cfg_t ecfg;
    utility_expr_result_t eres;
    utility_diag_t ediag;
    utility_error_t rc;
    utility_i32_t v32;
    utility_u32_t mag;
    int neg = 0;
    char digits[64];
    size_t dlen = 0U;
    size_t i;
    static const char hex_tbl[] = "0123456789abcdefghijklmnopqrstuvwxyz";

    if (elen == 0U) return;

    if (args->count >= 3U) {
        size_t rlen = 0U;
        const char *rs = m4_arg_cstr(args, 2U, &rlen);
        if (rlen > 0U) {
            if (m4_parse_int_strict(rs, &radix) != 0 || radix < 2L || radix > 36L) {
                if (ctx->err_fp) {
                    fprintf(ctx->err_fp, "m4: eval: invalid radix '%s' (must be 2..36)\n", rs);
                }
                ctx->faulted = 1;
                return;
            }
        }
    }
    if (args->count >= 4U) {
        size_t wlen = 0U;
        const char *ws = m4_arg_cstr(args, 3U, &wlen);
        if (wlen > 0U) {
            if (m4_parse_int_strict(ws, &minw) != 0 || minw < 0L || minw > 64L) {
                if (ctx->err_fp) {
                    fprintf(ctx->err_fp, "m4: eval: invalid minwidth '%s'\n", ws);
                }
                ctx->faulted = 1;
                return;
            }
        }
    }

    ecfg = utility_expr_cfg_default();
    ecfg.mode = UTILITY_EXPR_WRAP32;
    ecfg.flags = UTILITY_EXPR_FLAG_ALLOW_SINGLE_EQ;
    rc = utility_expr_eval(utility_slice_from_cstr(expr_s), &ecfg, &eres, &ediag);
    if (rc != UTILITY_SUCCESS) {
        if (ctx->err_fp) {
            fprintf(ctx->err_fp, "m4: eval: error in '%s': %s\n",
                    expr_s, ediag.msg ? ediag.msg : "invalid expression");
        }
        ctx->faulted = 1;
        return;
    }

    v32 = (utility_i32_t)eres.i64;
    if (v32 < 0) {
        neg = 1;
        /* Avoid UB on INT32_MIN by negating in unsigned 32-bit */
        mag = (utility_u32_t)0U - (utility_u32_t)v32;
    } else {
        mag = (utility_u32_t)v32;
    }

    if (mag == 0U) {
        digits[dlen++] = '0';
    } else {
        while (mag > 0U && dlen < sizeof(digits)) {
            digits[dlen++] = hex_tbl[mag % (utility_u32_t)radix];
            mag /= (utility_u32_t)radix;
        }
    }

    /* Sign ALWAYS precedes zero-padding (e.g. eval(-5, 10, 4) -> -0005) */
    if (neg) {
        (void)m4_buf_append_ch(out, '-', M4_MAX_OUTPUT_BYTES);
    }
    if ((size_t)minw > dlen) {
        size_t pad = (size_t)minw - dlen;
        for (i = 0U; i < pad; i++) {
            (void)m4_buf_append_ch(out, '0', M4_MAX_OUTPUT_BYTES);
        }
    }
    for (i = dlen; i > 0U; i--) {
        (void)m4_buf_append_ch(out, digits[i - 1U], M4_MAX_OUTPUT_BYTES);
    }
}

static void bi_incr_decr(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out, long delta) {
    long v = 0L;
    char tmp[32];
    const char *s = m4_arg_cstr(args, 1U, NULL);
    (void)ctx;
    if (m4_parse_int_strict(s, &v) != 0) {
        v = 0L;
    }
    sprintf(tmp, "%ld", v + delta);
    (void)m4_buf_append_cstr(out, tmp, M4_MAX_OUTPUT_BYTES);
}

static void bi_incr(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    bi_incr_decr(ctx, args, out, 1L);
}

static void bi_decr(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    bi_incr_decr(ctx, args, out, -1L);
}

static void bi_len(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t slen = 0U;
    char tmp[32];
    (void)ctx;
    (void)m4_arg_cstr(args, 1U, &slen);
    sprintf(tmp, "%lu", (unsigned long)slen);
    (void)m4_buf_append_cstr(out, tmp, M4_MAX_OUTPUT_BYTES);
}

static void bi_index(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t hlen = 0U, nlen = 0U;
    const char *hay = m4_arg_cstr(args, 1U, &hlen);
    const char *ndl = m4_arg_cstr(args, 2U, &nlen);
    const char *found;
    char tmp[32];
    (void)ctx;
    if (nlen == 0U) {
        (void)m4_buf_append_ch(out, '0', M4_MAX_OUTPUT_BYTES);
        return;
    }
    found = strstr(hay, ndl);
    if (!found) {
        (void)m4_buf_append_cstr(out, "-1", M4_MAX_OUTPUT_BYTES);
    } else {
        sprintf(tmp, "%lu", (unsigned long)(found - hay));
        (void)m4_buf_append_cstr(out, tmp, M4_MAX_OUTPUT_BYTES);
    }
}

static void bi_substr(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t slen = 0U;
    const char *s = m4_arg_cstr(args, 1U, &slen);
    long start = 0L;
    long count = (long)slen;
    (void)ctx;
    if (args->count < 3U) return;
    if (m4_parse_int_strict(m4_arg_cstr(args, 2U, NULL), &start) != 0) return;
    if (args->count >= 4U) {
        if (m4_parse_int_strict(m4_arg_cstr(args, 3U, NULL), &count) != 0) return;
    }
    if (start < 0L) start = 0L;
    if ((size_t)start >= slen || count <= 0L) return;
    if ((size_t)count > slen - (size_t)start) {
        count = (long)(slen - (size_t)start);
    }
    (void)m4_buf_append(out, s + (size_t)start, (size_t)count, M4_MAX_OUTPUT_BYTES);
}

static void m4_expand_range_set(const char *src, size_t slen, m4_buf_t *dst) {
    size_t i = 0U;
    while (i < slen) {
        if (i + 2U < slen && src[i + 1U] == '-') {
            unsigned char a = (unsigned char)src[i];
            unsigned char b = (unsigned char)src[i + 2U];
            if (a <= b) {
                unsigned int c;
                for (c = (unsigned int)a; c <= (unsigned int)b; c++) {
                    (void)m4_buf_append_ch(dst, (char)c, 4096U);
                }
            } else {
                unsigned int c;
                for (c = (unsigned int)a; c >= (unsigned int)b; c--) {
                    (void)m4_buf_append_ch(dst, (char)c, 4096U);
                    if (c == 0U) break;
                }
            }
            i += 3U;
        } else {
            (void)m4_buf_append_ch(dst, src[i], 4096U);
            i++;
        }
    }
}

static void bi_translit(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t slen = 0U, flen = 0U, tlen = 0U;
    const char *s = m4_arg_cstr(args, 1U, &slen);
    const char *f = m4_arg_cstr(args, 2U, &flen);
    const char *t = m4_arg_cstr(args, 3U, &tlen);
    m4_buf_t fexp, texp;
    size_t i, j;
    (void)ctx;

    if (flen == 0U) {
        (void)m4_buf_append(out, s, slen, M4_MAX_OUTPUT_BYTES);
        return;
    }
    m4_buf_init(&fexp);
    m4_buf_init(&texp);
    m4_expand_range_set(f, flen, &fexp);
    m4_expand_range_set(t, tlen, &texp);

    for (i = 0U; i < slen; i++) {
        int matched = 0;
        for (j = 0U; j < fexp.len; j++) {
            if (fexp.data[j] == s[i]) {
                matched = 1;
                if (j < texp.len) {
                    (void)m4_buf_append_ch(out, texp.data[j], M4_MAX_OUTPUT_BYTES);
                }
                /* If j >= texp.len, character is deleted */
                break;
            }
        }
        if (!matched) {
            (void)m4_buf_append_ch(out, s[i], M4_MAX_OUTPUT_BYTES);
        }
    }
    m4_buf_free(&fexp);
    m4_buf_free(&texp);
}

static void bi_shift(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t i;
    for (i = 2U; i < args->count; i++) {
        size_t alen = 0U;
        const char *a = m4_arg_cstr(args, i, &alen);
        if (i > 2U) {
            (void)m4_buf_append_ch(out, ',', M4_MAX_OUTPUT_BYTES);
        }
        (void)m4_buf_append(out, ctx->lquote, ctx->lquote_len, M4_MAX_OUTPUT_BYTES);
        (void)m4_buf_append(out, a, alen, M4_MAX_OUTPUT_BYTES);
        (void)m4_buf_append(out, ctx->rquote, ctx->rquote_len, M4_MAX_OUTPUT_BYTES);
    }
}

static void bi_divert(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    long d = 0L;
    (void)out;
    if (args->count <= 1U) {
        ctx->cur_div = 0;
        return;
    }
    if (m4_parse_int_strict(m4_arg_cstr(args, 1U, NULL), &d) != 0) {
        d = 0L;
    }
    if (d < 0L) {
        ctx->cur_div = -1;
    } else if (d >= (long)M4_MAX_DIVS) {
        ctx->cur_div = -1;
    } else {
        ctx->cur_div = (int)d;
    }
}

static void m4_flush_one_diversion(m4_ctx_t *ctx, int div_idx) {
    m4_buf_t tmp;
    if (div_idx < 1 || div_idx >= (int)M4_MAX_DIVS) return;
    if (div_idx == ctx->cur_div) return; /* No-op on active diversion (prevents self-copy) */
    if (ctx->divs[div_idx].len == 0U) return;

    /* Move buffer out before emitting so it is cleared atomically */
    tmp = ctx->divs[div_idx];
    m4_buf_init(&ctx->divs[div_idx]);
    (void)m4_emit_raw(ctx, NULL, tmp.data, tmp.len);
    m4_buf_free(&tmp);
}

static void bi_undivert(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t i;
    (void)out;
    if (args->count <= 1U) {
        for (i = 1U; i < M4_MAX_DIVS; i++) {
            m4_flush_one_diversion(ctx, (int)i);
        }
        return;
    }
    for (i = 1U; i < args->count; i++) {
        size_t alen = 0U;
        const char *a = m4_arg_cstr(args, i, &alen);
        long num = 0L;
        if (alen == 0U) continue;
        if (m4_parse_int_strict(a, &num) == 0) {
            if (num >= 1L && num < (long)M4_MAX_DIVS) {
                m4_flush_one_diversion(ctx, (int)num);
            }
        } else {
            /* Verbatim file inclusion (no macro rescan) */
            char *fbuf = NULL;
            size_t flen = 0U;
            if (m4_read_file_bounded(ctx, a, &fbuf, &flen) == 0) {
                (void)m4_emit_raw(ctx, NULL, fbuf, flen);
                free(fbuf);
            } else if (ctx->err_fp) {
                fprintf(ctx->err_fp, "m4: undivert: cannot open '%s'\n", a);
            }
        }
    }
}

static void bi_divnum(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    char tmp[32];
    (void)args;
    sprintf(tmp, "%d", ctx->cur_div);
    (void)m4_buf_append_cstr(out, tmp, M4_MAX_OUTPUT_BYTES);
}

static void bi_include_common(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out, int silent) {
    const char *path = m4_arg_cstr(args, 1U, NULL);
    char *fbuf = NULL;
    size_t flen = 0U;
    (void)out;
    if (m4_read_file_bounded(ctx, path, &fbuf, &flen) == 0) {
        (void)m4_push_input_copy(ctx, fbuf, flen, 1);
        free(fbuf);
    } else if (!silent) {
        if (ctx->err_fp) {
            fprintf(ctx->err_fp, "m4: include: cannot open '%s'\n", path);
        }
        ctx->faulted = 1;
    }
}

static void bi_include(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    bi_include_common(ctx, args, out, 0);
}

static void bi_sinclude(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    bi_include_common(ctx, args, out, 1);
}

static void bi_m4wrap(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    m4_buf_t joined;
    size_t i;
    (void)out;
    if (ctx->wrap_count >= M4_MAX_WRAP_ITEMS) {
        if (ctx->err_fp) {
            fprintf(ctx->err_fp, "m4: m4wrap limit (%lu) exceeded\n",
                    (unsigned long)M4_MAX_WRAP_ITEMS);
        }
        ctx->faulted = 1;
        return;
    }
    m4_buf_init(&joined);
    for (i = 1U; i < args->count; i++) {
        size_t alen = 0U;
        const char *a = m4_arg_cstr(args, i, &alen);
        if (i > 1U) (void)m4_buf_append_ch(&joined, ' ', M4_MAX_OUTPUT_BYTES);
        (void)m4_buf_append(&joined, a, alen, M4_MAX_OUTPUT_BYTES);
    }
    if (joined.data) {
        ctx->wraps[ctx->wrap_count] = joined.data;
        ctx->wrap_lens[ctx->wrap_count] = joined.len;
        ctx->wrap_count++;
    }
}

static void bi_errprint(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t i;
    (void)out;
    if (!ctx->err_fp) return;
    for (i = 1U; i < args->count; i++) {
        size_t alen = 0U;
        const char *a = m4_arg_cstr(args, i, &alen);
        if (i > 1U) fputc(' ', ctx->err_fp);
        if (alen > 0U) fwrite(a, 1U, alen, ctx->err_fp);
    }
}

static void bi_m4exit(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    long code = 0L;
    (void)out;
    if (args->count >= 2U) {
        (void)m4_parse_int_strict(m4_arg_cstr(args, 1U, NULL), &code);
    }
    ctx->exited = 1;
    ctx->exit_code = (int)code;
}

static void bi_dumpdef(m4_ctx_t *ctx, const m4_arglist_t *args, m4_buf_t *out) {
    size_t i;
    (void)out;
    if (!ctx->err_fp) return;
    for (i = 1U; i < args->count; i++) {
        size_t nlen = 0U;
        const char *name = m4_arg_cstr(args, i, &nlen);
        m4_sym_t *s = m4_sym_find(ctx, name, nlen);
        if (s && s->top) {
            if (s->top->is_builtin) {
                fprintf(ctx->err_fp, "%s:\t<%s>\n", s->name, s->name);
            } else {
                fprintf(ctx->err_fp, "%s:\t%s%s%s\n",
                        s->name, ctx->lquote, s->top->body, ctx->rquote);
            }
        }
    }
}

/* --- User Macro Body Substitution ($0, $1..$9 single-digit, $#, $*, $@) --- */
static void m4_expand_user_body(m4_ctx_t *ctx, const m4_def_t *def,
                                const m4_arglist_t *args, m4_buf_t *out) {
    size_t i = 0U;
    size_t blen = def->body_len;
    const char *body = def->body;

    while (i < blen) {
        if (body[i] == '$' && i + 1U < blen) {
            unsigned char nx = (unsigned char)body[i + 1U];
            if (m4_is_digit(nx)) {
                /* POSIX m4: single-digit $0..$9 ONLY ($10 == $1 + "0") */
                size_t idx = (size_t)(nx - (unsigned char)'0');
                size_t alen = 0U;
                const char *a = m4_arg_cstr(args, idx, &alen);
                (void)m4_buf_append(out, a, alen, M4_MAX_OUTPUT_BYTES);
                i += 2U;
                continue;
            }
            if (nx == (unsigned char)'#') {
                char tmp[32];
                size_t nargs = (args->count > 0U) ? (args->count - 1U) : 0U;
                sprintf(tmp, "%lu", (unsigned long)nargs);
                (void)m4_buf_append_cstr(out, tmp, M4_MAX_OUTPUT_BYTES);
                i += 2U;
                continue;
            }
            if (nx == (unsigned char)'*') {
                size_t k;
                for (k = 1U; k < args->count; k++) {
                    size_t alen = 0U;
                    const char *a = m4_arg_cstr(args, k, &alen);
                    if (k > 1U) (void)m4_buf_append_ch(out, ',', M4_MAX_OUTPUT_BYTES);
                    (void)m4_buf_append(out, a, alen, M4_MAX_OUTPUT_BYTES);
                }
                i += 2U;
                continue;
            }
            if (nx == (unsigned char)'@') {
                size_t k;
                for (k = 1U; k < args->count; k++) {
                    size_t alen = 0U;
                    const char *a = m4_arg_cstr(args, k, &alen);
                    if (k > 1U) (void)m4_buf_append_ch(out, ',', M4_MAX_OUTPUT_BYTES);
                    (void)m4_buf_append(out, ctx->lquote, ctx->lquote_len, M4_MAX_OUTPUT_BYTES);
                    (void)m4_buf_append(out, a, alen, M4_MAX_OUTPUT_BYTES);
                    (void)m4_buf_append(out, ctx->rquote, ctx->rquote_len, M4_MAX_OUTPUT_BYTES);
                }
                i += 2U;
                continue;
            }
        }
        (void)m4_buf_append_ch(out, body[i], M4_MAX_OUTPUT_BYTES);
        i++;
    }
}

/* --- Recursive Argument Collection (Unquoted Macros Expand & Split Args!) --- */
static int m4_collect_args(m4_ctx_t *ctx, m4_arglist_t *args) {
    m4_buf_t cur;
    size_t paren_depth = 1U;
    int skip_leading_ws = 1;
    utility_token_t tok;

    m4_buf_init(&cur);
    while (!ctx->exited && !ctx->faulted) {
        int rc = m4_next_token(ctx, &tok);
        if (rc < 0) {
            m4_buf_free(&cur);
            return -1;
        }
        if (rc == 0) {
            if (ctx->err_fp) {
                fprintf(ctx->err_fp, "m4: unexpected EOF while collecting macro arguments\n");
            }
            ctx->faulted = 1;
            m4_buf_free(&cur);
            return -1;
        }

        if (skip_leading_ws &&
            (tok.kind == UTILITY_TOK_WHITESPACE || tok.kind == UTILITY_TOK_NEWLINE)) {
            continue;
        }

        if (paren_depth == 1U && tok.kind == UTILITY_TOK_RPAREN) {
            if (m4_arglist_push(args, cur.data ? cur.data : "", cur.len) != 0) {
                ctx->faulted = 1;
                m4_buf_free(&cur);
                return -1;
            }
            m4_buf_free(&cur);
            return 0;
        }

        if (paren_depth == 1U && tok.kind == UTILITY_TOK_PUNCT &&
            tok.lexeme.len == 1U && tok.lexeme.data[0] == ',') {
            if (m4_arglist_push(args, cur.data ? cur.data : "", cur.len) != 0) {
                ctx->faulted = 1;
                m4_buf_free(&cur);
                return -1;
            }
            cur.len = 0U;
            if (cur.data) cur.data[0] = '\0';
            skip_leading_ws = 1;
            continue;
        }

        skip_leading_ws = 0;

        if (tok.kind == UTILITY_TOK_LPAREN) {
            paren_depth++;
            (void)m4_buf_append(&cur, tok.lexeme.data, tok.lexeme.len, M4_MAX_OUTPUT_BYTES);
            continue;
        }
        if (tok.kind == UTILITY_TOK_RPAREN) {
            paren_depth--;
            (void)m4_buf_append(&cur, tok.lexeme.data, tok.lexeme.len, M4_MAX_OUTPUT_BYTES);
            continue;
        }

        /* Expand nested unquoted macros; their pushed-back output is rescanned
           directly by this loop so expanded commas/parens act as real delimiters! */
        if (m4_expand_one_token(ctx, &tok, &cur) != 0) {
            m4_buf_free(&cur);
            return -1;
        }
    }

    m4_buf_free(&cur);
    return ctx->faulted ? -1 : 0;
}

static int m4_expand_one_token(m4_ctx_t *ctx, const utility_token_t *tok, m4_buf_t *target_arg) {
    if (tok->kind == UTILITY_TOK_QUOTED) {
        /* Strip one level of quotes; do NOT macro-expand payload */
        return m4_emit_raw(ctx, target_arg, tok->payload.data, tok->payload.len);
    }

    if (tok->kind == UTILITY_TOK_IDENT) {
        m4_sym_t *sym = m4_sym_find(ctx, tok->lexeme.data, tok->lexeme.len);
        if (sym && sym->top) {
            m4_def_t *def = sym->top;
            utility_token_t nxt;
            int has_lparen = 0;
            int is_bi = 0;
            m4_builtin_fn bi_fn = NULL;
            m4_def_t snap_def;
            char *saved_body = NULL;
            m4_arglist_t args;
            m4_buf_t expansion;
            char *saved_name;
            size_t saved_nlen;

            if (m4_peek_token(ctx, &nxt) == 1 && nxt.kind == UTILITY_TOK_LPAREN) {
                has_lparen = 1;
            }
            if (def->is_builtin && def->needs_paren && !has_lparen) {
                /* Paren-required built-ins pass through literally without '('
                   (use sym->name since m4_peek_token may have popped the token's frame!) */
                return m4_emit_raw(ctx, target_arg, sym->name, sym->name_len);
            }

            if (ctx->call_depth >= M4_MAX_CALL_DEPTH) {
                if (ctx->err_fp) {
                    fprintf(ctx->err_fp, "m4: maximum macro call depth (%lu) exceeded\n",
                            (unsigned long)M4_MAX_CALL_DEPTH);
                }
                ctx->faulted = 1;
                return -1;
            }
            if (++ctx->expansion_count > M4_MAX_EXPANSIONS) {
                if (ctx->err_fp) {
                    fprintf(ctx->err_fp, "m4: maximum macro expansion budget (%lu) exceeded\n",
                            (unsigned long)M4_MAX_EXPANSIONS);
                }
                ctx->faulted = 1;
                return -1;
            }

            is_bi = def->is_builtin;
            bi_fn = def->fn;
            memset(&snap_def, 0, sizeof(snap_def));
            if (!is_bi) {
                saved_body = (char *)malloc(def->body_len + 1U);
                if (!saved_body) {
                    ctx->faulted = 1;
                    return -1;
                }
                if (def->body_len > 0U) {
                    memcpy(saved_body, def->body, def->body_len);
                }
                saved_body[def->body_len] = '\0';
                snap_def.body = saved_body;
                snap_def.body_len = def->body_len;
            }

            /* Copy macro name from sym->name (safe even if m4_peek_token popped frame) */
            saved_nlen = sym->name_len;
            saved_name = (char *)malloc(saved_nlen + 1U);
            if (!saved_name) {
                if (saved_body) free(saved_body);
                ctx->faulted = 1;
                return -1;
            }
            memcpy(saved_name, sym->name, saved_nlen);
            saved_name[saved_nlen] = '\0';

            m4_arglist_init(&args);
            if (m4_arglist_push(&args, saved_name, saved_nlen) != 0) {
                free(saved_name);
                if (saved_body) free(saved_body);
                m4_arglist_free(&args);
                ctx->faulted = 1;
                return -1;
            }
            free(saved_name);

            ctx->call_depth++;
            if (has_lparen) {
                utility_token_t lp;
                (void)m4_next_token(ctx, &lp);
                if (m4_collect_args(ctx, &args) != 0) {
                    ctx->call_depth--;
                    if (saved_body) free(saved_body);
                    m4_arglist_free(&args);
                    return -1;
                }
            }

            m4_buf_init(&expansion);
            if (is_bi) {
                bi_fn(ctx, &args, &expansion);
            } else {
                m4_expand_user_body(ctx, &snap_def, &args, &expansion);
            }
            ctx->call_depth--;
            if (saved_body) free(saved_body);
            m4_arglist_free(&args);

            /* Push finished expansion onto its OWN independent input frame! */
            if (!ctx->exited && !ctx->faulted && expansion.len > 0U) {
                if (m4_push_input_copy(ctx, expansion.data, expansion.len, 0) != 0) {
                    m4_buf_free(&expansion);
                    return -1;
                }
            }
            m4_buf_free(&expansion);
            return ctx->faulted ? -1 : 0;
        }
    }

    return m4_emit_raw(ctx, target_arg, tok->lexeme.data, tok->lexeme.len);
}

/* --- Engine Lifecycle --- */
static void m4_ctx_init(m4_ctx_t *ctx, FILE *out_fp, m4_buf_t *out_mem, FILE *err_fp) {
    size_t i;
    memset(ctx, 0, sizeof(*ctx));
    ctx->lquote[0] = '`';  ctx->lquote[1] = '\0';  ctx->lquote_len = 1U;
    ctx->rquote[0] = '\''; ctx->rquote[1] = '\0';  ctx->rquote_len = 1U;
    ctx->com_start[0] = '#'; ctx->com_start[1] = '\0'; ctx->com_start_len = 1U;
    ctx->com_end[0] = '\0'; ctx->com_end_len = 0U;
    ctx->cur_div = 0;
    ctx->out_fp = out_fp;
    ctx->out_mem = out_mem;
    ctx->err_fp = err_fp;
    for (i = 0U; i < M4_MAX_DIVS; i++) {
        m4_buf_init(&ctx->divs[i]);
    }

    /* Register POSIX core built-ins (needs_paren: 1 = requires '(', 0 = zero-arg OK) */
    (void)m4_define_builtin(ctx, "define",      1, bi_define);
    (void)m4_define_builtin(ctx, "undefine",    1, bi_undefine);
    (void)m4_define_builtin(ctx, "defn",        1, bi_defn);
    (void)m4_define_builtin(ctx, "pushdef",     1, bi_pushdef);
    (void)m4_define_builtin(ctx, "popdef",      1, bi_popdef);
    (void)m4_define_builtin(ctx, "ifdef",       1, bi_ifdef);
    (void)m4_define_builtin(ctx, "ifelse",      1, bi_ifelse);
    (void)m4_define_builtin(ctx, "eval",        1, bi_eval);
    (void)m4_define_builtin(ctx, "incr",        1, bi_incr);
    (void)m4_define_builtin(ctx, "decr",        1, bi_decr);
    (void)m4_define_builtin(ctx, "len",         1, bi_len);
    (void)m4_define_builtin(ctx, "index",       1, bi_index);
    (void)m4_define_builtin(ctx, "substr",      1, bi_substr);
    (void)m4_define_builtin(ctx, "translit",    1, bi_translit);
    (void)m4_define_builtin(ctx, "include",     1, bi_include);
    (void)m4_define_builtin(ctx, "sinclude",    1, bi_sinclude);
    (void)m4_define_builtin(ctx, "shift",       1, bi_shift);
    (void)m4_define_builtin(ctx, "m4wrap",      1, bi_m4wrap);
    (void)m4_define_builtin(ctx, "errprint",    1, bi_errprint);

    (void)m4_define_builtin(ctx, "dnl",         0, bi_dnl);
    (void)m4_define_builtin(ctx, "divert",      0, bi_divert);
    (void)m4_define_builtin(ctx, "undivert",    0, bi_undivert);
    (void)m4_define_builtin(ctx, "divnum",      0, bi_divnum);
    (void)m4_define_builtin(ctx, "changequote", 0, bi_changequote);
    (void)m4_define_builtin(ctx, "changecom",   0, bi_changecom);
    (void)m4_define_builtin(ctx, "m4exit",      0, bi_m4exit);
    (void)m4_define_builtin(ctx, "dumpdef",     0, bi_dumpdef);
}

static void m4_ctx_destroy(m4_ctx_t *ctx) {
    size_t i;
    while (ctx->frame_depth > 0U) {
        m4_pop_frame(ctx);
    }
    for (i = 0U; i < M4_SYMTAB_BUCKETS; i++) {
        m4_sym_t *s = ctx->buckets[i];
        while (s) {
            m4_sym_t *nx = s->next;
            m4_def_t *d = s->top;
            while (d) {
                m4_def_t *dp = d->prev;
                m4_def_free_one(d);
                d = dp;
            }
            free(s->name);
            free(s);
            s = nx;
        }
        ctx->buckets[i] = NULL;
    }
    for (i = 0U; i < M4_MAX_DIVS; i++) {
        m4_buf_free(&ctx->divs[i]);
    }
    for (i = 0U; i < ctx->wrap_count; i++) {
        free(ctx->wraps[i]);
    }
    ctx->wrap_count = 0U;
}

static void m4_run_loop(m4_ctx_t *ctx) {
    utility_token_t tok;
    while (!ctx->exited && !ctx->faulted) {
        int rc = m4_next_token(ctx, &tok);
        if (rc <= 0) break;
        if (m4_expand_one_token(ctx, &tok, NULL) != 0) break;
    }
}

static void m4_finish_eof(m4_ctx_t *ctx) {
    size_t i;
    size_t wrap_iters = 0U;

    /* 1. Rescan m4wrap() strings BEFORE final EOF diversion flush (LIFO, bomb-capped) */
    while (!ctx->exited && !ctx->faulted && ctx->wrap_count > 0U) {
        char *wdata;
        size_t wlen;
        if (++wrap_iters > M4_MAX_WRAP_ITEMS) {
            if (ctx->err_fp) {
                fprintf(ctx->err_fp, "m4: recursive m4wrap limit exceeded\n");
            }
            ctx->faulted = 1;
            break;
        }
        ctx->wrap_count--;
        wdata = ctx->wraps[ctx->wrap_count];
        wlen = ctx->wrap_lens[ctx->wrap_count];
        ctx->wraps[ctx->wrap_count] = NULL;
        ctx->wrap_lens[ctx->wrap_count] = 0U;
        if (m4_push_input_copy(ctx, wdata, wlen, 0) == 0) {
            m4_run_loop(ctx);
        }
        free(wdata);
    }

    /* 2. Implicit EOF flush of diversions 1..9 into diversion 0 */
    if (!ctx->exited && !ctx->faulted) {
        ctx->cur_div = 0;
        for (i = 1U; i < M4_MAX_DIVS; i++) {
            m4_flush_one_diversion(ctx, (int)i);
        }
    }
}

int omni_m4_eval_string(
    const char *input,
    size_t input_len,
    char **out_buf,
    size_t *out_len,
    FILE *err_stream
) {
    m4_ctx_t *ctx;
    m4_buf_t out_mem;
    int rc;

    if (!out_buf) return -1;
    *out_buf = NULL;
    if (out_len) *out_len = 0U;

    ctx = (m4_ctx_t *)malloc(sizeof(m4_ctx_t));
    if (!ctx) return -1;

    m4_buf_init(&out_mem);
    m4_ctx_init(ctx, NULL, &out_mem, err_stream);

    if (input && input_len > 0U) {
        if (m4_push_input_copy(ctx, input, input_len, 1) == 0) {
            m4_run_loop(ctx);
        }
    }
    m4_finish_eof(ctx);

    rc = ctx->faulted ? 1 : (ctx->exited ? ctx->exit_code : 0);
    m4_ctx_destroy(ctx);
    free(ctx);

    if (!out_mem.data) {
        out_mem.data = (char *)malloc(1U);
        if (out_mem.data) out_mem.data[0] = '\0';
        out_mem.len = 0U;
    }
    *out_buf = out_mem.data;
    if (out_len) *out_len = out_mem.len;
    return rc;
}

static int m4_read_stdin_all(char **out_buf, size_t *out_len) {
    m4_buf_t b;
    char chunk[4096];
    size_t got;
    m4_buf_init(&b);
    while ((got = fread(chunk, 1U, sizeof(chunk), stdin)) > 0U) {
        if (m4_buf_append(&b, chunk, got, M4_MAX_FILE_BYTES) != 0) {
            m4_buf_free(&b);
            return -1;
        }
    }
    if (!b.data) {
        b.data = (char *)malloc(1U);
        if (!b.data) return -1;
        b.data[0] = '\0';
    }
    *out_buf = b.data;
    *out_len = b.len;
    return 0;
}

static void m4_print_usage(void) {
    printf("Usage: m4 [-D name[=val]] [-U name] [-I dir] [file...]\n\n");
    printf("Clean-room POSIX m4 macro processor built on Layer 0 arch-utils.\n");
    printf("Options:\n");
    printf("  -D name[=val]   Pre-define macro name to val (default empty)\n");
    printf("  -U name         Undefine macro name before processing\n");
    printf("  -I dir          Append directory to include/sinclude search path\n");
    printf("  -h, --help      Display this help message\n");
}

int omni_m4_main(int argc, char **argv) {
    m4_ctx_t *ctx;
    int i;
    int saw_file = 0;
    int rc;

    ctx = (m4_ctx_t *)malloc(sizeof(m4_ctx_t));
    if (!ctx) return 1;
    m4_ctx_init(ctx, stdout, NULL, stderr);

    for (i = 1; i < argc && !ctx->exited && !ctx->faulted; i++) {
        const char *a = argv[i];
        if (!a) continue;
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            m4_print_usage();
            m4_ctx_destroy(ctx);
            free(ctx);
            return 0;
        } else if (strncmp(a, "-D", 2U) == 0) {
            const char *spec = (a[2] != '\0') ? (a + 2) : ((i + 1 < argc) ? argv[++i] : NULL);
            if (spec) {
                const char *eq = strchr(spec, '=');
                if (eq) {
                    (void)m4_define_user(ctx, spec, (size_t)(eq - spec),
                                         eq + 1, strlen(eq + 1), 0);
                } else {
                    (void)m4_define_user(ctx, spec, strlen(spec), "", 0U, 0);
                }
            }
        } else if (strncmp(a, "-U", 2U) == 0) {
            const char *name = (a[2] != '\0') ? (a + 2) : ((i + 1 < argc) ? argv[++i] : NULL);
            if (name) {
                m4_undefine(ctx, name, strlen(name));
            }
        } else if (strncmp(a, "-I", 2U) == 0) {
            const char *dir = (a[2] != '\0') ? (a + 2) : ((i + 1 < argc) ? argv[++i] : NULL);
            if (dir && ctx->inc_dir_count < M4_MAX_INC_DIRS) {
                ctx->inc_dirs[ctx->inc_dir_count++] = dir;
            }
        } else if (strcmp(a, "-") == 0) {
            char *sbuf = NULL;
            size_t slen = 0U;
            saw_file = 1;
            if (m4_read_stdin_all(&sbuf, &slen) == 0) {
                if (m4_push_input_copy(ctx, sbuf, slen, 1) == 0) {
                    m4_run_loop(ctx);
                }
                free(sbuf);
            } else {
                ctx->faulted = 1;
            }
        } else {
            char *fbuf = NULL;
            size_t flen = 0U;
            saw_file = 1;
            if (m4_read_file_bounded(ctx, a, &fbuf, &flen) == 0) {
                if (m4_push_input_copy(ctx, fbuf, flen, 1) == 0) {
                    m4_run_loop(ctx);
                }
                free(fbuf);
            } else {
                fprintf(stderr, "m4: cannot open '%s'\n", a);
                ctx->faulted = 1;
            }
        }
    }

    if (!saw_file && !ctx->exited && !ctx->faulted) {
        char *sbuf = NULL;
        size_t slen = 0U;
        if (m4_read_stdin_all(&sbuf, &slen) == 0) {
            if (m4_push_input_copy(ctx, sbuf, slen, 1) == 0) {
                m4_run_loop(ctx);
            }
            free(sbuf);
        } else {
            ctx->faulted = 1;
        }
    }

    m4_finish_eof(ctx);
    rc = ctx->faulted ? 1 : (ctx->exited ? ctx->exit_code : 0);
    m4_ctx_destroy(ctx);
    free(ctx);
    return rc;
}
