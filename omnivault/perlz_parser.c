/******************************************************************************
- Filename:    perlz_parser.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Clean one-way compiler pipeline for perlz (Phase 1 + Phase 2):
               - Strict my $s / @a / %h lexicals (value-owned)
               - Index-driven foreach my $x (@a) (UAF-safe on push/pop)
               - Pre-compiled Layer 0 Pike VM regexes (=~, !~, m//, m||, s///, s|||)
                 with bare /pat/ strictly gated after =~ and !~ (zero '/' ambiguity)
               - Compile-time "$var" and "$1" interpolation desugaring
               Pure ANSI C89, zero <ctype.h>, zero //, zero %zu/%lld.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_internal.h"
#include "perlz_core_builtins.h"
#include "perlz_lexer.h"

#define PZ_MAX_LOCALS_PER_SCOPE 256U
#define PZ_MAX_LOOPS             32U
#define PZ_MAX_LOOP_PATCHES     128U
#define PZ_MAX_PARSE_DEPTH       64U
#define PZ_MAX_OURS             256U
#define PZ_MAX_ALIASES          256U
#define PZ_MAX_EXPORTS          256U
#define PZ_MAX_LOADED_MODS       64U
#define PZ_MAX_IMPORT_DEPTH      16U
#define PZ_MAX_MREGS            512U

static int pz_p_is_space(unsigned char c) {
    return (c == (unsigned char)' '  || c == (unsigned char)'\t' ||
            c == (unsigned char)'\n' || c == (unsigned char)'\r') ? 1 : 0;
}

static int pz_p_is_digit(unsigned char c) {
    return (c >= (unsigned char)'0' && c <= (unsigned char)'9') ? 1 : 0;
}

static int pz_p_is_ident_start(unsigned char c) {
    return ((c >= (unsigned char)'a' && c <= (unsigned char)'z') ||
            (c >= (unsigned char)'A' && c <= (unsigned char)'Z') ||
            c == (unsigned char)'_') ? 1 : 0;
}

static int pz_p_is_ident_cont(unsigned char c) {
    return (pz_p_is_ident_start(c) || pz_p_is_digit(c)) ? 1 : 0;
}

static int pz_sl_eq(utility_slice_t s, const char *lit) {
    size_t n = strlen(lit);
    if (s.len != n) return 0;
    return (n == 0U || memcmp(s.data, lit, n) == 0) ? 1 : 0;
}

typedef struct {
    char          sigil; /* '$', '@', '%' */
    char         *name;
    size_t        name_len;
    utility_u32_t slot;
} pz_local_t;

typedef struct {
    char          label[64];
    utility_u32_t continue_pc;
    utility_u32_t redo_pc;
    utility_u32_t break_pcs[PZ_MAX_LOOP_PATCHES];
    utility_u32_t break_count;
    utility_u32_t next_pcs[PZ_MAX_LOOP_PATCHES];
    utility_u32_t next_count;
    int           patch_next;
} pz_loop_t;

typedef struct {
    char          pkg[128];
    char          name[64];
    utility_u32_t slot;
} pz_our_t;

typedef struct {
    char          dst_pkg[128];
    char          local_name[64];
    int           kind;   /* 0=sub_idx, 1=sys_op, 2=const_idx */
    utility_u32_t target;
} pz_alias_t;

typedef struct {
    char          pkg[128];
    char          name[64];
    int           is_default; /* 1=@EXPORT, 0=@EXPORT_OK */
} pz_export_t;

typedef struct {
    utility_u32_t class_id;
    utility_u32_t method_sym_id;
    utility_u32_t sub_idx;
} pz_method_reg_t;

typedef struct {
    utility_lexer_t  lex;
    utility_token_t  cur;
    int              has_cur;

    perlz_prog_t    *prog;
    perlz_cfg_t      cfg;

    char             cur_pkg[128];

    pz_local_t       locals[PZ_MAX_LOCALS_PER_SCOPE];
    utility_u32_t    local_count;

    pz_our_t         ours[PZ_MAX_OURS];
    utility_u32_t    our_count;

    pz_alias_t       aliases[PZ_MAX_ALIASES];
    utility_u32_t    alias_count;

    pz_export_t      exports[PZ_MAX_EXPORTS];
    utility_u32_t    export_count;

    char             loaded_mods[PZ_MAX_LOADED_MODS][128];
    utility_u32_t    loaded_mod_count;

    char             loading_stack[PZ_MAX_IMPORT_DEPTH][128];
    utility_u32_t    loading_depth;

    pz_method_reg_t  mregs[PZ_MAX_MREGS];
    utility_u32_t    mreg_count;

    pz_loop_t        loops[PZ_MAX_LOOPS];
    utility_u32_t    loop_depth;
    char             pending_label[64];

    utility_u32_t    anon_sub_seq;
    utility_u32_t    block_local_our_cnt[64];
    utility_u32_t    block_depth;

    int              in_sub;
    pz_local_t       file_locals[PZ_MAX_LOCALS_PER_SCOPE];
    utility_u32_t    file_local_count;
    utility_u32_t    parse_depth;

    int              had_err;
    utility_i32_t    err_abi_override;
    utility_u32_t    err_line;
    utility_u32_t    err_col;
    const char      *err_msg;
    char             err_msg_buf[192];
} pz_compiler_t;

static void pz_error_at(pz_compiler_t *c, utility_u32_t line, utility_u32_t col, const char *msg) {
    if (c->had_err) return;
    c->had_err = 1;
    c->err_line = line;
    c->err_col = col;
    if (msg != NULL) {
        size_t n = strlen(msg);
        if (n >= sizeof(c->err_msg_buf)) n = sizeof(c->err_msg_buf) - 1U;
        memcpy(c->err_msg_buf, msg, n);
        c->err_msg_buf[n] = '\0';
        c->err_msg = c->err_msg_buf;
    } else {
        c->err_msg = "compile error";
    }
}

static void pz_error(pz_compiler_t *c, const char *msg) {
    pz_error_at(c, (utility_u32_t)c->cur.line, (utility_u32_t)c->cur.col, msg);
}

static void pz_advance(pz_compiler_t *c) {
    utility_diag_t diag;
    if (c->had_err) return;
    for (;;) {
        if (utility_lexer_next(&c->lex, &c->cur, &diag) != UTILITY_SUCCESS) {
            c->had_err = 1;
            c->err_line = (utility_u32_t)diag.line;
            c->err_col = (utility_u32_t)diag.col;
            c->err_msg = diag.msg ? diag.msg : "lexer error";
            c->cur.kind = UTILITY_TOK_EOF;
            return;
        }
        if (c->cur.kind == UTILITY_TOK_NEWLINE ||
            c->cur.kind == UTILITY_TOK_WHITESPACE ||
            c->cur.kind == UTILITY_TOK_COMMENT) {
            continue;
        }
        c->has_cur = 1;
        return;
    }
}

static int pz_is_punct(const pz_compiler_t *c, const char *s) {
    return ((c->cur.kind == UTILITY_TOK_PUNCT || c->cur.kind == UTILITY_TOK_OP) &&
            pz_sl_eq(c->cur.lexeme, s)) ? 1 : 0;
}

static int pz_is_kw(const pz_compiler_t *c, const char *kw) {
    return (c->cur.kind == UTILITY_TOK_IDENT && pz_sl_eq(c->cur.lexeme, kw)) ? 1 : 0;
}

static int pz_match_punct(pz_compiler_t *c, const char *s) {
    if (pz_is_punct(c, s)) { pz_advance(c); return 1; }
    return 0;
}

static void pz_expect_kind(pz_compiler_t *c, utility_token_kind_t k, const char *msg) {
    if (c->cur.kind != k) { pz_error(c, msg); return; }
    pz_advance(c);
}

static void pz_expect_punct(pz_compiler_t *c, const char *s, const char *msg) {
    if (!pz_is_punct(c, s)) { pz_error(c, msg); return; }
    pz_advance(c);
}

/* --- Bytecode, Constant Pool, and Immutable Regex Table --- */
static utility_u32_t pz_emit(pz_compiler_t *c, utility_u32_t word) {
    perlz_prog_t *p = c->prog;
    if (p->code_len >= p->code_cap) {
        utility_u32_t ncap = (p->code_cap == 0U) ? 256U : (p->code_cap * 2U);
        utility_u32_t *nc = (utility_u32_t *)realloc(p->code, (size_t)ncap * sizeof(utility_u32_t));
        if (!nc) { pz_error(c, "out of memory emitting bytecode"); return 0U; }
        p->code = nc;
        p->code_cap = ncap;
    }
    p->code[p->code_len] = word;
    return p->code_len++;
}

static void pz_patch_jump(pz_compiler_t *c, utility_u32_t at_pc, utility_u32_t target_pc) {
    perlz_op_t op = PERLZ_DEC_OP(c->prog->code[at_pc]);
    c->prog->code[at_pc] = PERLZ_ENC_OP(op, target_pc);
}

static utility_u32_t pz_add_const_int(pz_compiler_t *c, utility_i64_t val) {
    perlz_prog_t *p = c->prog;
    if (p->const_len >= p->const_cap) {
        utility_u32_t ncap = (p->const_cap == 0U) ? 64U : (p->const_cap * 2U);
        perlz_const_t *nc = (perlz_const_t *)realloc(p->consts, (size_t)ncap * sizeof(perlz_const_t));
        if (!nc) { pz_error(c, "out of memory"); return 0U; }
        p->consts = nc;
        p->const_cap = ncap;
    }
    memset(&p->consts[p->const_len], 0, sizeof(perlz_const_t));
    p->consts[p->const_len].kind = (utility_u32_t)PERLZ_VAL_INT;
    p->consts[p->const_len].i = val;
    return p->const_len++;
}

static utility_u32_t pz_add_const_float(pz_compiler_t *c, double val) {
    perlz_prog_t *p = c->prog;
    if (p->const_len >= p->const_cap) {
        utility_u32_t ncap = (p->const_cap == 0U) ? 64U : (p->const_cap * 2U);
        perlz_const_t *nc = (perlz_const_t *)realloc(p->consts, (size_t)ncap * sizeof(perlz_const_t));
        if (!nc) { pz_error(c, "out of memory"); return 0U; }
        p->consts = nc;
        p->const_cap = ncap;
    }
    memset(&p->consts[p->const_len], 0, sizeof(perlz_const_t));
    p->consts[p->const_len].kind = (utility_u32_t)PERLZ_VAL_FLOAT;
    p->consts[p->const_len].f = val;
    return p->const_len++;
}

static utility_u32_t pz_add_const_str(pz_compiler_t *c, const char *s, size_t len) {
    perlz_prog_t *p = c->prog;
    char *copy;
    if (p->const_len >= p->const_cap) {
        utility_u32_t ncap = (p->const_cap == 0U) ? 64U : (p->const_cap * 2U);
        perlz_const_t *nc = (perlz_const_t *)realloc(p->consts, (size_t)ncap * sizeof(perlz_const_t));
        if (!nc) { pz_error(c, "out of memory"); return 0U; }
        p->consts = nc;
        p->const_cap = ncap;
    }
    copy = (char *)malloc(len + 1U);
    if (!copy) { pz_error(c, "out of memory"); return 0U; }
    if (len > 0U && s) memcpy(copy, s, len);
    copy[len] = '\0';
    memset(&p->consts[p->const_len], 0, sizeof(perlz_const_t));
    p->consts[p->const_len].kind = (utility_u32_t)PERLZ_VAL_STR;
    p->consts[p->const_len].str = copy;
    p->consts[p->const_len].str_len = len;
    return p->const_len++;
}

/* Pre-compile literal regex into immutable prog->regexes[] (Phase 3 lock-free!) */
static utility_u32_t pz_add_compiled_regex(
    pz_compiler_t *c,
    const char *pat, size_t pat_len,
    const char *repl, size_t repl_len,
    utility_u32_t re_flags,
    int is_subst,
    int is_global
) {
    perlz_prog_t *p = c->prog;
    perlz_regex_entry_t *ent;
    utility_slice_t psl;
    utility_diag_t diag;
    utility_error_t rc;

    if (p->regex_len >= p->regex_cap) {
        utility_u32_t ncap = (p->regex_cap == 0U) ? 16U : (p->regex_cap * 2U);
        perlz_regex_entry_t *nr = (perlz_regex_entry_t *)realloc(
            p->regexes, (size_t)ncap * sizeof(perlz_regex_entry_t));
        if (!nr) { pz_error(c, "out of memory compiling regex"); return 0U; }
        p->regexes = nr;
        p->regex_cap = ncap;
    }
    ent = &p->regexes[p->regex_len];
    memset(ent, 0, sizeof(*ent));
    if (is_subst == 2) {
        /* tr/from/to/ transliteration table with a-z range expansion */
        unsigned char flist[256], tlist[256];
        size_t flen = 0U, tlen = 0U, k;
        for (k = 0U; k < pat_len && flen < 256U; k++) {
            if (k + 2U < pat_len && pat[k + 1U] == '-') {
                unsigned char a = (unsigned char)pat[k];
                unsigned char b = (unsigned char)pat[k + 2U];
                unsigned int ch;
                if (a <= b) {
                    for (ch = a; ch <= b && flen < 256U; ch++) flist[flen++] = (unsigned char)ch;
                }
                k += 2U;
            } else {
                flist[flen++] = (unsigned char)pat[k];
            }
        }
        for (k = 0U; k < repl_len && tlen < 256U; k++) {
            if (k + 2U < repl_len && repl[k + 1U] == '-') {
                unsigned char a = (unsigned char)repl[k];
                unsigned char b = (unsigned char)repl[k + 2U];
                unsigned int ch;
                if (a <= b) {
                    for (ch = a; ch <= b && tlen < 256U; ch++) tlist[tlen++] = (unsigned char)ch;
                }
                k += 2U;
            } else {
                tlist[tlen++] = (unsigned char)repl[k];
            }
        }
        for (k = 0U; k < flen; k++) {
            unsigned char dst_ch = (tlen > 0U) ? tlist[(k < tlen) ? k : (tlen - 1U)] : flist[k];
            ent->tr_map[flist[k]] = dst_ch;
            ent->tr_has[flist[k]] = 1U;
        }
        ent->is_subst = 2U;
        return p->regex_len++;
    }
    psl.data = pat;
    psl.len = pat_len;
    rc = utility_regex_compile(&ent->re, psl, re_flags, &p->regex_arena, &diag);
    if (rc != UTILITY_SUCCESS) {
        pz_error(c, diag.msg ? diag.msg : "invalid regex pattern");
        return 0U;
    }
    ent->is_subst = is_subst ? 1U : 0U;
    ent->is_global = is_global ? 1U : 0U;
    if (is_subst) {
        ent->repl = (char *)malloc(repl_len + 1U);
        if (!ent->repl) { pz_error(c, "out of memory"); return 0U; }
        if (repl_len > 0U && repl) memcpy(ent->repl, repl, repl_len);
        ent->repl[repl_len] = '\0';
        ent->repl_len = repl_len;
    }
    return p->regex_len++;
}

static int pz_is_two_char_op(const pz_compiler_t *c, char a, char b) {
    if (c->cur.lexeme.len == 2U && c->cur.lexeme.data[0] == a && c->cur.lexeme.data[1] == b) {
        return 1;
    }
    if (c->cur.lexeme.len == 1U && c->cur.lexeme.data[0] == a &&
        c->cur.offset + 1U < c->lex.input.len &&
        c->lex.input.data[c->cur.offset + 1U] == b) {
        return 1;
    }
    return 0;
}

/*
 * Strict one-way regex literal scanner invoked ONLY right after `=~` or `!~`.
 * Starts at `start_pos` (immediately after `=~` or `!~`) so utility_lexer
 * never tries to tokenize the regex body.
 * Supports:
 *   /pat/flags, m/pat/flags, m|pat|flags, m{pat}flags
 *   s/pat/repl/flags, s|pat|repl|flags, s{pat}{repl}flags
 */
static int pz_scan_regex_after_op(
    pz_compiler_t *c,
    size_t start_pos,
    int *out_is_subst,
    utility_u32_t *out_regex_idx
) {
    perlz_ql_result_t ql;
    const char *qerr = NULL;
    int is_subst = 0;
    utility_u32_t ridx;

    if (perlz_lex_quotelike(&c->lex, start_pos, 1, &ql, &qerr) != 0) {
        pz_error(c, qerr ? qerr : "invalid regex literal after =~ / !~");
        return -1;
    }
    if (ql.kind != PERLZ_QL_MATCH && ql.kind != PERLZ_QL_SUBST && ql.kind != PERLZ_QL_TR) {
        perlz_ql_result_free(&ql);
        pz_error(c, "expected /pat/, m{}, s///, or tr/// after =~ / !~");
        return -1;
    }
    is_subst = (ql.kind == PERLZ_QL_SUBST) ? 1 : ((ql.kind == PERLZ_QL_TR) ? 2 : 0);

    pz_advance(c);

    ridx = pz_add_compiled_regex(c,
                                 ql.part1.data ? ql.part1.data : "", ql.part1.len,
                                 ql.part2.data ? ql.part2.data : "", ql.part2.len,
                                 ql.re_flags, is_subst, ql.is_global);
    perlz_ql_result_free(&ql);
    if (c->had_err) return -1;

    *out_is_subst = is_subst;
    *out_regex_idx = ridx;
    return 0;
}

/* --- Local Variable & Subroutine Tables --- */
static int pz_find_local(const pz_compiler_t *c, char sigil, const char *name, size_t len, utility_u32_t *out_slot) {
    utility_u32_t i;
    for (i = c->local_count; i > 0U; i--) {
        const pz_local_t *lv = &c->locals[i - 1U];
        if (lv->sigil == sigil && lv->name_len == len &&
            (len == 0U || memcmp(lv->name, name, len) == 0)) {
            if (out_slot) *out_slot = lv->slot;
            return 1;
        }
    }
    return 0;
}

static utility_u32_t pz_declare_local(pz_compiler_t *c, char sigil, const char *name, size_t len) {
    char *copy;
    utility_u32_t slot;
    if (c->local_count >= PZ_MAX_LOCALS_PER_SCOPE) {
        pz_error(c, "too many local variables in scope");
        return 0U;
    }
    copy = (char *)malloc(len + 1U);
    if (!copy) { pz_error(c, "out of memory"); return 0U; }
    if (len > 0U) memcpy(copy, name, len);
    copy[len] = '\0';
    slot = c->local_count;
    c->locals[slot].sigil = sigil;
    c->locals[slot].name = copy;
    c->locals[slot].name_len = len;
    c->locals[slot].slot = slot;
    c->local_count++;
    return slot;
}

static void pz_clear_locals(pz_compiler_t *c) {
    utility_u32_t i;
    for (i = 0U; i < c->local_count; i++) {
        free(c->locals[i].name);
        c->locals[i].name = NULL;
    }
    c->local_count = 0U;
}

static int pz_find_sub(const pz_compiler_t *c, const char *name, size_t len, utility_u32_t *out_idx) {
    utility_u32_t i;
    for (i = 0U; i < c->prog->sub_len; i++) {
        if (c->prog->subs[i].name_len == len &&
            (len == 0U || memcmp(c->prog->subs[i].name, name, len) == 0)) {
            if (out_idx) *out_idx = i;
            return 1;
        }
    }
    return 0;
}

static utility_u32_t pz_add_sub(pz_compiler_t *c, const char *name, size_t len,
                                utility_u32_t entry_pc, utility_u32_t param_count) {
    perlz_prog_t *p = c->prog;
    char *copy;
    if (p->sub_len >= p->sub_cap) {
        utility_u32_t ncap = (p->sub_cap == 0U) ? 16U : (p->sub_cap * 2U);
        perlz_sub_t *ns = (perlz_sub_t *)realloc(p->subs, (size_t)ncap * sizeof(perlz_sub_t));
        if (!ns) { pz_error(c, "out of memory"); return 0U; }
        p->subs = ns;
        p->sub_cap = ncap;
    }
    copy = (char *)malloc(len + 1U);
    if (!copy) { pz_error(c, "out of memory"); return 0U; }
    if (len > 0U) memcpy(copy, name, len);
    copy[len] = '\0';
    memset(&p->subs[p->sub_len], 0, sizeof(perlz_sub_t));
    p->subs[p->sub_len].name = copy;
    p->subs[p->sub_len].name_len = len;
    p->subs[p->sub_len].entry_pc = entry_pc;
    p->subs[p->sub_len].param_count = param_count;
    p->subs[p->sub_len].local_count = param_count;
    return p->sub_len++;
}

/* --- Compile-Time Double-Quoted String Interpolation Desugaring ($var & $0..$15) --- */
static utility_u32_t pz_intern_host_slot(pz_compiler_t *c, const char *name, size_t len) {
    perlz_prog_t *p = c->prog;
    utility_u32_t i;
    char *copy;
    for (i = 0U; i < p->host_len; i++) {
        if (p->hosts[i].name_len == len &&
            (len == 0U || memcmp(p->hosts[i].name, name, len) == 0)) {
            return i;
        }
    }
    if (p->host_len >= p->host_cap) {
        utility_u32_t ncap = (p->host_cap == 0U) ? 8U : (p->host_cap * 2U);
        perlz_host_entry_t *nh = (perlz_host_entry_t *)realloc(
            p->hosts, (size_t)ncap * sizeof(perlz_host_entry_t));
        if (!nh) { pz_error(c, "out of memory"); return 0U; }
        p->hosts = nh;
        p->host_cap = ncap;
    }
    copy = (char *)malloc(len + 1U);
    if (!copy) { pz_error(c, "out of memory"); return 0U; }
    if (len > 0U) memcpy(copy, name, len);
    copy[len] = '\0';
    p->hosts[p->host_len].name = copy;
    p->hosts[p->host_len].name_len = len;
    p->hosts[p->host_len].fn = NULL;
    p->hosts[p->host_len].userdata = NULL;
    return p->host_len++;
}

static int pz_find_our(const pz_compiler_t *c, const char *pkg, const char *name, size_t len, utility_u32_t *out_slot);

static void pz_emit_interpolated_string(pz_compiler_t *c, utility_slice_t raw) {
    perlz_strbuf_t lit;
    size_t i = 0U;
    int parts = 0;

    perlz_strbuf_init(&lit);
    while (i < raw.len && !c->had_err) {
        if (raw.data[i] == '\\' && i + 1U < raw.len) {
            char ch = raw.data[i + 1U];
            char mapped = ch;
            if (ch == 'n') mapped = '\n';
            else if (ch == 't') mapped = '\t';
            else if (ch == 'r') mapped = '\r';
            else if (ch == '0') mapped = '\0';
            else if (ch == '\\') mapped = '\\';
            else if (ch == '"') mapped = '"';
            else if (ch == '$') mapped = '$';
            (void)perlz_strbuf_append(&lit, &mapped, 1U, 1024U * 1024U);
            i += 2U;
            continue;
        }
        if (raw.data[i] == '$' && i + 1U < raw.len &&
            pz_p_is_digit((unsigned char)raw.data[i + 1U])) {
            unsigned int grp = (unsigned int)(raw.data[i + 1U] - '0');
            size_t next_i = i + 2U;
            if (next_i < raw.len && pz_p_is_digit((unsigned char)raw.data[next_i]) &&
                (grp * 10U + (unsigned int)(raw.data[next_i] - '0')) < UTILITY_REGEX_MAX_GROUPS) {
                grp = grp * 10U + (unsigned int)(raw.data[next_i] - '0');
                next_i++;
            }
            if (lit.len > 0U) {
                utility_u32_t ci = pz_add_const_str(c, lit.data, lit.len);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
                if (parts > 0) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STR_CAT, 0U));
                parts++;
                lit.len = 0U;
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_CAPTURE, (utility_u32_t)grp));
            if (parts > 0) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STR_CAT, 0U));
            parts++;
            i = next_i;
            continue;
        }
        if (raw.data[i] == '$' && i + 1U < raw.len &&
            (pz_p_is_ident_start((unsigned char)raw.data[i + 1U]) || raw.data[i + 1U] == '{')) {
            int braced = (raw.data[i + 1U] == '{') ? 1 : 0;
            size_t vstart = i + (braced ? 2U : 1U);
            size_t vend = vstart;
            utility_u32_t slot = 0U;
            int is_our = 0;
            while (vend < raw.len && pz_p_is_ident_cont((unsigned char)raw.data[vend])) vend++;
            if (braced) {
                if (vend >= raw.len || raw.data[vend] != '}' || vend == vstart) {
                    perlz_strbuf_free(&lit);
                    pz_error(c, "invalid ${var} in interpolated string");
                    return;
                }
            }
            if (lit.len > 0U) {
                utility_u32_t ci = pz_add_const_str(c, lit.data, lit.len);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
                if (parts > 0) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STR_CAT, 0U));
                parts++;
                lit.len = 0U;
            }
            if (!pz_find_local(c, '$', raw.data + vstart, vend - vstart, &slot)) {
                int found_file = 0;
                if (c->in_sub) {
                    utility_u32_t fi;
                    for (fi = 0U; fi < c->file_local_count; fi++) {
                        if (c->file_locals[fi].sigil == '$' &&
                            c->file_locals[fi].name_len == (vend - vstart) &&
                            memcmp(c->file_locals[fi].name, raw.data + vstart, vend - vstart) == 0) {
                            slot = c->file_locals[fi].slot | 0x400000U;
                            found_file = 1;
                            break;
                        }
                    }
                }
                if (!found_file) {
                    if (pz_find_our(c, c->cur_pkg, raw.data + vstart, vend - vstart, &slot)) {
                        is_our = 1;
                    } else {
                        char eb[160];
                        size_t vn = vend - vstart;
                        perlz_strbuf_free(&lit);
                        (void)snprintf(eb, sizeof(eb),
                                       "undeclared variable '$%.*s' in interpolated string (strict mode)",
                                       (int)(vn < 60U ? vn : 60U), raw.data + vstart);
                        pz_error(c, eb);
                        return;
                    }
                }
            }
            (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
            i = braced ? (vend + 1U) : vend;
            /* Secondary pass: desugar postfix $u->{key} / $a->[0] chains inside "..." */
            while (!braced && i + 2U < raw.len && raw.data[i] == '-' && raw.data[i + 1U] == '>') {
                if (raw.data[i + 2U] == '{') {
                    size_t ks = i + 3U;
                    size_t ke = ks;
                    utility_u32_t kci;
                    if (ke < raw.len && (raw.data[ke] == '\'' || raw.data[ke] == '"')) {
                        char q = raw.data[ke++];
                        ks = ke;
                        while (ke < raw.len && raw.data[ke] != q) ke++;
                        if (ke + 1U < raw.len && raw.data[ke] == q && raw.data[ke + 1U] == '}') {
                            kci = pz_add_const_str(c, raw.data + ks, ke - ks);
                            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, kci));
                            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_GET_TOP, 0U));
                            i = ke + 2U;
                            continue;
                        }
                        break;
                    }
                    while (ke < raw.len && raw.data[ke] != '}') ke++;
                    if (ke < raw.len && raw.data[ke] == '}' && ke > ks) {
                        kci = pz_add_const_str(c, raw.data + ks, ke - ks);
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, kci));
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_GET_TOP, 0U));
                        i = ke + 1U;
                        continue;
                    }
                    break;
                } else if (raw.data[i + 2U] == '[') {
                    size_t ns = i + 3U;
                    size_t ne = ns;
                    while (ne < raw.len && pz_p_is_digit((unsigned char)raw.data[ne])) ne++;
                    if (ne < raw.len && raw.data[ne] == ']' && ne > ns) {
                        long idx_v = strtol(raw.data + ns, NULL, 10);
                        utility_u32_t ici = pz_add_const_int(c, (utility_i64_t)idx_v);
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, ici));
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET_TOP, 0U));
                        i = ne + 1U;
                        continue;
                    }
                    break;
                } else {
                    break;
                }
            }
            if (parts > 0) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STR_CAT, 0U));
            parts++;
            continue;
        }
        (void)perlz_strbuf_append(&lit, raw.data + i, 1U, 1024U * 1024U);
        i++;
    }

    if (lit.len > 0U || parts == 0) {
        utility_u32_t ci = pz_add_const_str(c, lit.data ? lit.data : "", lit.len);
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
        if (parts > 0) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STR_CAT, 0U));
    }
    perlz_strbuf_free(&lit);
}

static void pz_parse_expr(pz_compiler_t *c, int min_prec);
static void pz_parse_stmt(pz_compiler_t *c);
static void pz_parse_block(pz_compiler_t *c);

/* --- Phase 4c: Class, Method, `our`, Alias, & .pm Static Linker Helpers --- */
static utility_u32_t pz_intern_class(pz_compiler_t *c, const char *name, size_t len) {
    perlz_prog_t *p = c->prog;
    utility_u32_t i;
    char *copy;
    if (p->class_len == 0U) {
        /* Slot 0 is reserved for unblessed plain hashes */
        p->classes = (perlz_class_t *)calloc(8U, sizeof(perlz_class_t));
        if (!p->classes) { pz_error(c, "out of memory"); return 0U; }
        p->class_cap = 8U;
        p->class_len = 1U;
    }
    for (i = 1U; i < p->class_len; i++) {
        if (p->classes[i].name_len == len && memcmp(p->classes[i].name, name, len) == 0) {
            return i;
        }
    }
    if (p->class_len >= p->class_cap) {
        utility_u32_t ncap = p->class_cap * 2U;
        perlz_class_t *nc = (perlz_class_t *)realloc(p->classes, (size_t)ncap * sizeof(perlz_class_t));
        if (!nc) { pz_error(c, "out of memory"); return 0U; }
        p->classes = nc;
        p->class_cap = ncap;
    }
    copy = (char *)malloc(len + 1U);
    if (!copy) { pz_error(c, "out of memory"); return 0U; }
    memcpy(copy, name, len);
    copy[len] = '\0';
    p->classes[p->class_len].name = copy;
    p->classes[p->class_len].name_len = len;
    p->classes[p->class_len].parent_class_id = 0U;
    return p->class_len++;
}

static utility_u32_t pz_intern_method_name(pz_compiler_t *c, const char *name, size_t len) {
    perlz_prog_t *p = c->prog;
    utility_u32_t i;
    char *copy;
    for (i = 0U; i < p->method_len; i++) {
        if (p->method_name_lens[i] == len && memcmp(p->method_names[i], name, len) == 0) {
            return i;
        }
    }
    if (p->method_len >= p->method_cap) {
        utility_u32_t ncap = (p->method_cap == 0U) ? 16U : (p->method_cap * 2U);
        char **nn = (char **)realloc(p->method_names, (size_t)ncap * sizeof(char *));
        size_t *nl = (size_t *)realloc(p->method_name_lens, (size_t)ncap * sizeof(size_t));
        if (!nn || !nl) {
            if (nn) p->method_names = nn;
            if (nl) p->method_name_lens = nl;
            pz_error(c, "out of memory");
            return 0U;
        }
        p->method_names = nn;
        p->method_name_lens = nl;
        p->method_cap = ncap;
    }
    copy = (char *)malloc(len + 1U);
    if (!copy) { pz_error(c, "out of memory"); return 0U; }
    memcpy(copy, name, len);
    copy[len] = '\0';
    p->method_names[p->method_len] = copy;
    p->method_name_lens[p->method_len] = len;
    return p->method_len++;
}

static void pz_register_method(pz_compiler_t *c, const char *pkg, const char *mname, size_t mlen,
                               utility_u32_t sub_idx) {
    utility_u32_t cid, msym;
    if (c->mreg_count >= PZ_MAX_MREGS) { pz_error(c, "too many methods"); return; }
    cid = pz_intern_class(c, pkg, strlen(pkg));
    msym = pz_intern_method_name(c, mname, mlen);
    c->mregs[c->mreg_count].class_id = cid;
    c->mregs[c->mreg_count].method_sym_id = msym;
    c->mregs[c->mreg_count].sub_idx = sub_idx;
    c->mreg_count++;
}

static void pz_build_vtable(pz_compiler_t *c) {
    perlz_prog_t *p = c->prog;
    utility_u32_t total, i, cid, m;
    if (p->class_len == 0U || p->method_len == 0U) return;
    total = p->class_len * p->method_len;
    p->vtable = (utility_u32_t *)malloc((size_t)total * sizeof(utility_u32_t));
    if (!p->vtable) { pz_error(c, "out of memory building vtable"); return; }
    for (i = 0U; i < total; i++) p->vtable[i] = PERLZ_NO_METHOD;
    for (i = 0U; i < c->mreg_count; i++) {
        utility_u32_t idx = c->mregs[i].class_id * p->method_len + c->mregs[i].method_sym_id;
        p->vtable[idx] = c->mregs[i].sub_idx;
    }
    /* Flatten single-level @ISA / `use parent` inheritance into O(1) vtable */
    for (cid = 1U; cid < p->class_len; cid++) {
        utility_u32_t par = p->classes[cid].parent_class_id;
        if (par != 0U && par < p->class_len && par != cid) {
            for (m = 0U; m < p->method_len; m++) {
                if (p->vtable[cid * p->method_len + m] == PERLZ_NO_METHOD) {
                    p->vtable[cid * p->method_len + m] = p->vtable[par * p->method_len + m];
                }
            }
        }
    }
}

static int pz_find_our(const pz_compiler_t *c, const char *pkg, const char *name, size_t len,
                       utility_u32_t *out_slot) {
    utility_u32_t i;
    for (i = 0U; i < c->our_count; i++) {
        if (strcmp(c->ours[i].pkg, pkg) == 0 &&
            strlen(c->ours[i].name) == len &&
            memcmp(c->ours[i].name, name, len) == 0) {
            if (out_slot) *out_slot = c->ours[i].slot;
            return 1;
        }
    }
    return 0;
}

static utility_u32_t pz_declare_our(pz_compiler_t *c, const char *pkg, const char *name, size_t len) {
    utility_u32_t slot = 0U;
    if (pz_find_our(c, pkg, name, len, &slot)) return slot;
    if (c->our_count >= PZ_MAX_OURS || len >= 64U) {
        pz_error(c, "too many `our` package variables");
        return 0U;
    }
    slot = c->prog->our_count++;
    (void)snprintf(c->ours[c->our_count].pkg, sizeof(c->ours[c->our_count].pkg), "%s", pkg);
    memcpy(c->ours[c->our_count].name, name, len);
    c->ours[c->our_count].name[len] = '\0';
    c->ours[c->our_count].slot = slot;
    c->our_count++;
    return slot;
}

static void pz_add_alias(pz_compiler_t *c, const char *dst_pkg, const char *lname,
                         int kind, utility_u32_t target) {
    utility_u32_t i;
    for (i = 0U; i < c->alias_count; i++) {
        if (strcmp(c->aliases[i].dst_pkg, dst_pkg) == 0 &&
            strcmp(c->aliases[i].local_name, lname) == 0) {
            c->aliases[i].kind = kind;
            c->aliases[i].target = target;
            return;
        }
    }
    if (c->alias_count >= PZ_MAX_ALIASES) { pz_error(c, "too many imported aliases"); return; }
    (void)snprintf(c->aliases[c->alias_count].dst_pkg, sizeof(c->aliases[c->alias_count].dst_pkg), "%s", dst_pkg);
    (void)snprintf(c->aliases[c->alias_count].local_name, sizeof(c->aliases[c->alias_count].local_name), "%s", lname);
    c->aliases[c->alias_count].kind = kind;
    c->aliases[c->alias_count].target = target;
    c->alias_count++;
}

static int pz_find_alias(const pz_compiler_t *c, const char *pkg, const char *name, size_t len,
                         int *out_kind, utility_u32_t *out_target) {
    utility_u32_t i;
    for (i = 0U; i < c->alias_count; i++) {
        if (strcmp(c->aliases[i].dst_pkg, pkg) == 0 &&
            strlen(c->aliases[i].local_name) == len &&
            memcmp(c->aliases[i].local_name, name, len) == 0) {
            if (out_kind) *out_kind = c->aliases[i].kind;
            if (out_target) *out_target = c->aliases[i].target;
            return 1;
        }
    }
    return 0;
}

static void pz_add_export(pz_compiler_t *c, const char *pkg, const char *name, int is_default) {
    if (c->export_count >= PZ_MAX_EXPORTS) return;
    (void)snprintf(c->exports[c->export_count].pkg, sizeof(c->exports[c->export_count].pkg), "%s", pkg);
    (void)snprintf(c->exports[c->export_count].name, sizeof(c->exports[c->export_count].name), "%s", name);
    c->exports[c->export_count].is_default = is_default;
    c->export_count++;
}

/* Parse qualified package/sub identifier: Foo::Bar::baz */
static int pz_parse_qual_ident(pz_compiler_t *c, char *out_buf, size_t out_cap) {
    size_t pos = 0U;
    if (c->cur.kind != UTILITY_TOK_IDENT) return 0;
    if (c->cur.lexeme.len + 1U >= out_cap) { pz_error(c, "identifier too long"); return 0; }
    memcpy(out_buf, c->cur.lexeme.data, c->cur.lexeme.len);
    pos = c->cur.lexeme.len;
    out_buf[pos] = '\0';
    pz_advance(c);
    while (!c->had_err && pz_is_two_char_op(c, ':', ':')) {
        if (c->cur.lexeme.len == 2U) pz_advance(c);
        else { pz_advance(c); pz_advance(c); }
        if (c->cur.kind != UTILITY_TOK_IDENT) {
            pz_error(c, "expected identifier after '::'");
            return 0;
        }
        if (pos + 2U + c->cur.lexeme.len + 1U >= out_cap) {
            pz_error(c, "qualified name too long");
            return 0;
        }
        out_buf[pos++] = ':';
        out_buf[pos++] = ':';
        memcpy(out_buf + pos, c->cur.lexeme.data, c->cur.lexeme.len);
        pos += c->cur.lexeme.len;
        out_buf[pos] = '\0';
        pz_advance(c);
    }
    return 1;
}

/* Parse qw(a b c) into array of C strings */
static int pz_parse_qw_list(pz_compiler_t *c, char out_words[32][64], utility_u32_t *out_cnt) {
    const char *src = c->lex.input.data;
    size_t slen = c->lex.input.len;
    size_t pos;
    char open_d, close_d;
    *out_cnt = 0U;
    if (!pz_is_kw(c, "qw")) return 0;
    pos = c->cur.offset + 2U;
    while (pos < slen && pz_p_is_space((unsigned char)src[pos])) pos++;
    if (pos >= slen) { pz_error(c, "unterminated qw(...)"); return 0; }
    open_d = src[pos++];
    if (open_d == '(') close_d = ')';
    else if (open_d == '[') close_d = ']';
    else if (open_d == '{') close_d = '}';
    else close_d = open_d;

    while (pos < slen && src[pos] != close_d) {
        size_t ws, wlen;
        while (pos < slen && src[pos] != close_d && pz_p_is_space((unsigned char)src[pos])) pos++;
        if (pos >= slen || src[pos] == close_d) break;
        ws = pos;
        while (pos < slen && src[pos] != close_d && !pz_p_is_space((unsigned char)src[pos])) pos++;
        wlen = pos - ws;
        if (*out_cnt < 32U && wlen > 0U && wlen < 64U) {
            memcpy(out_words[*out_cnt], src + ws, wlen);
            out_words[*out_cnt][wlen] = '\0';
            (*out_cnt)++;
        }
    }
    if (pos >= slen || src[pos] != close_d) { pz_error(c, "unterminated qw(...)"); return 0; }
    pos++;
    c->lex.pos = pos;
    c->lex.has_peek = 0;
    pz_advance(c);
    return 1;
}

/* Built-in Layer 0 virtual core modules (checked BEFORE touching disk!) */
static int pz_try_virtual_module(pz_compiler_t *c, const char *mod,
                                 char req_words[32][64], utility_u32_t req_cnt) {
    typedef struct { const char *mod; const char *sym; perlz_op_t op; } vmod_t;
    static const vmod_t vmods[] = {
        { "Digest::SHA",            "sha256_hex",      PERLZ_OP_SYS_SHA256   },
        { "IO::Compress::Gzip",     "gzip",            PERLZ_OP_SYS_GZIP_ENC },
        { "IO::Uncompress::Gunzip", "gunzip",          PERLZ_OP_SYS_GZIP_DEC },
        { "IO::Uncompress::UnXz",   "unxz",            PERLZ_OP_SYS_XZ_DEC   },
        { "Compress::Zstd",         "zstd_compress",   PERLZ_OP_SYS_ZSTD_ENC },
        { "Compress::Zstd",         "zstd_decompress", PERLZ_OP_SYS_ZSTD_DEC },
        { "Text::Diff",             "diff",            PERLZ_OP_SYS_DIFF     },
        { "HTTP::Tiny",             "http_get",        PERLZ_OP_SYS_HTTP_GET }
    };
    size_t i;
    int matched_mod = 0;
    for (i = 0U; i < sizeof(vmods) / sizeof(vmods[0]); i++) {
        if (strcmp(vmods[i].mod, mod) == 0) {
            int want = (req_cnt == 0U);
            utility_u32_t r;
            matched_mod = 1;
            for (r = 0U; r < req_cnt; r++) {
                if (strcmp(req_words[r], vmods[i].sym) == 0) { want = 1; break; }
            }
            if (want) {
                pz_add_alias(c, c->cur_pkg, vmods[i].sym, 1, (utility_u32_t)vmods[i].op);
            }
        }
    }
    return matched_mod;
}

/* Compile-time .pm static loader (bounded include dirs, cycle-guarded, ALLOW_IO gated) */
static void pz_load_pm_module(pz_compiler_t *c, const char *mod_name,
                              char req_words[32][64], utility_u32_t req_cnt) {
    utility_u32_t i;
    char rel_path[256];
    size_t rp = 0U;
    size_t mlen = strlen(mod_name);
    char full_path[512];
    FILE *fp = NULL;
    char *buf = NULL;
    long fsz;
    size_t got;
    int already_loaded = 0;

    /* Cycle detection (A -> B -> A) */
    for (i = 0U; i < c->loading_depth; i++) {
        if (strcmp(c->loading_stack[i], mod_name) == 0) {
            pz_error(c, "cyclic module import detected");
            return;
        }
    }
    if (c->loading_depth >= PZ_MAX_IMPORT_DEPTH) {
        pz_error(c, "maximum module import depth exceeded");
        return;
    }

    for (i = 0U; i < c->loaded_mod_count; i++) {
        if (strcmp(c->loaded_mods[i], mod_name) == 0) {
            already_loaded = 1;
            break;
        }
    }

    if (!already_loaded) {
        if ((c->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
            c->err_abi_override = PERLZ_ERR_PERM;
            pz_error(c, "module .pm loading requires PERLZ_CFG_FLAG_ALLOW_IO");
            return;
        }
        /* Validate strict [A-Za-z_][A-Za-z0-9_]* segments joined by '::' -> Foo/Bar.pm */
        {
            int seg_start = 1;
            if (mlen == 0U) { pz_error(c, "empty module name"); return; }
            for (i = 0U; i < (utility_u32_t)mlen; i++) {
                unsigned char ch = (unsigned char)mod_name[i];
                if (ch == (unsigned char)':' && i + 1U < (utility_u32_t)mlen &&
                    mod_name[i + 1U] == ':') {
                    if (seg_start || i + 2U >= (utility_u32_t)mlen) {
                        pz_error(c, "invalid empty segment in module name");
                        return;
                    }
                    if (rp + 1U >= sizeof(rel_path) - 4U) { pz_error(c, "module path too long"); return; }
                    rel_path[rp++] = '/';
                    i++;
                    seg_start = 1;
                } else if (seg_start ? pz_p_is_ident_start(ch) : pz_p_is_ident_cont(ch)) {
                    if (rp + 1U >= sizeof(rel_path) - 4U) { pz_error(c, "module path too long"); return; }
                    rel_path[rp++] = (char)ch;
                    seg_start = 0;
                } else {
                    pz_error(c, "invalid character in module name");
                    return;
                }
            }
            if (seg_start) { pz_error(c, "invalid trailing separator in module name"); return; }
        }
        rel_path[rp++] = '.'; rel_path[rp++] = 'p'; rel_path[rp++] = 'm'; rel_path[rp] = '\0';

        /* Search ONLY explicit bounded inc_dirs (up to 16); NEVER implicitly search '.' */
        if (c->cfg.inc_dirs && c->cfg.inc_dir_count > 0U) {
            utility_u32_t dcnt = (c->cfg.inc_dir_count > 16U) ? 16U : c->cfg.inc_dir_count;
            for (i = 0U; i < dcnt; i++) {
                if (!c->cfg.inc_dirs[i] || c->cfg.inc_dirs[i][0] == '\0') continue;
                (void)snprintf(full_path, sizeof(full_path), "%s/%s", c->cfg.inc_dirs[i], rel_path);
                fp = fopen(full_path, "rb");
                if (fp) break;
            }
        }
        if (!fp) {
            pz_error(c, "cannot locate .pm module in include paths");
            return;
        }
        if (fseek(fp, 0L, SEEK_END) != 0) { fclose(fp); pz_error(c, "cannot read .pm"); return; }
        fsz = ftell(fp);
        if (fsz < 0L || (size_t)fsz > (size_t)(1024U * 1024U)) {
            fclose(fp); pz_error(c, ".pm file too large"); return;
        }
        rewind(fp);
        buf = (char *)malloc((size_t)fsz + 1U);
        if (!buf) { fclose(fp); pz_error(c, "out of memory reading .pm"); return; }
        got = (fsz > 0L) ? fread(buf, 1U, (size_t)fsz, fp) : 0U;
        buf[got] = '\0';
        fclose(fp);

        /* Save caller lexer, pkg, and locals; compile .pm into synthesized __mod_init_N sub */
        {
            utility_lexer_t saved_lex = c->lex;
            utility_token_t saved_cur = c->cur;
            char saved_pkg[128];
            pz_local_t saved_locals[PZ_MAX_LOCALS_PER_SCOPE];
            utility_u32_t saved_lcnt = c->local_count;
            int saved_in_sub = c->in_sub;
            utility_lexer_cfg_t lcfg;
            utility_slice_t sl;
            utility_u32_t j_skip, init_sub_idx;
            char init_name[64];

            (void)snprintf(saved_pkg, sizeof(saved_pkg), "%s", c->cur_pkg);
            if (saved_lcnt > 0U) memcpy(saved_locals, c->locals, (size_t)saved_lcnt * sizeof(pz_local_t));
            c->local_count = 0U;
            c->in_sub = 0;
            (void)snprintf(c->cur_pkg, sizeof(c->cur_pkg), "%s", mod_name);
            (void)pz_intern_class(c, mod_name, strlen(mod_name));

            (void)snprintf(c->loading_stack[c->loading_depth], 128U, "%s", mod_name);
            c->loading_depth++;

            j_skip = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, 0U));
            (void)snprintf(init_name, sizeof(init_name), "__mod_init_%lu",
                           (unsigned long)c->prog->mod_init_count);
            init_sub_idx = pz_add_sub(c, init_name, strlen(init_name), c->prog->code_len, 0U);

            lcfg = utility_lexer_cfg_default();
            lcfg.comment_start = utility_slice_from_cstr("#");
            lcfg.comment_end = utility_slice_empty();
            lcfg.flags = UTILITY_LEX_FLAG_HASH_COMMENTS |
                         UTILITY_LEX_FLAG_C_STRINGS |
                         UTILITY_LEX_FLAG_NUMBERS |
                         UTILITY_LEX_FLAG_C_OPS;
            sl.data = buf;
            sl.len = got;
            if (utility_lexer_init(&c->lex, sl, &lcfg, NULL) == UTILITY_SUCCESS) {
                pz_advance(c);
                while (!c->had_err && c->cur.kind != UTILITY_TOK_EOF) {
                    pz_parse_stmt(c);
                }
            } else {
                pz_error(c, "failed to lex .pm module");
            }
            if (!c->had_err) {
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_RET, 0U));
                c->prog->subs[init_sub_idx].local_count = c->local_count;
                if (c->prog->mod_init_count < PERLZ_MAX_MOD_INITS) {
                    c->prog->mod_init_subs[c->prog->mod_init_count++] = init_sub_idx;
                }
            }
            pz_patch_jump(c, j_skip, c->prog->code_len);

            pz_clear_locals(c);
            c->loading_depth--;
            c->local_count = saved_lcnt;
            if (saved_lcnt > 0U) memcpy(c->locals, saved_locals, (size_t)saved_lcnt * sizeof(pz_local_t));
            c->in_sub = saved_in_sub;
            (void)snprintf(c->cur_pkg, sizeof(c->cur_pkg), "%s", saved_pkg);
            c->lex = saved_lex;
            c->cur = saved_cur;
            free(buf);
            if (c->had_err) return;

            if (c->loaded_mod_count < PZ_MAX_LOADED_MODS) {
                (void)snprintf(c->loaded_mods[c->loaded_mod_count++], 128U, "%s", mod_name);
            }
        }
    }

    /* Static compile-time Exporter binding into caller's package */
    for (i = 0U; i < c->export_count; i++) {
        if (strcmp(c->exports[i].pkg, mod_name) != 0) continue;
        {
            int want = 0;
            if (req_cnt == 0U) {
                want = c->exports[i].is_default;
            } else {
                utility_u32_t r;
                for (r = 0U; r < req_cnt; r++) {
                    if (strcmp(req_words[r], c->exports[i].name) == 0) { want = 1; break; }
                }
            }
            if (want) {
                char fq[200];
                utility_u32_t sidx = 0U;
                (void)snprintf(fq, sizeof(fq), "%s::%s", mod_name, c->exports[i].name);
                if (pz_find_sub(c, fq, strlen(fq), &sidx)) {
                    pz_add_alias(c, c->cur_pkg, c->exports[i].name, 0, sidx);
                }
            }
        }
    }
}

/* Parse hash key inside `{ ... }`: auto-quotes bareword `{key}` when immediately followed by `}` */
static void pz_parse_hash_key_expr(pz_compiler_t *c) {
    if (c->cur.kind == UTILITY_TOK_IDENT) {
        utility_token_t next_tok;
        utility_diag_t diag;
        if (utility_lexer_peek(&c->lex, &next_tok, &diag) == UTILITY_SUCCESS &&
            next_tok.kind == UTILITY_TOK_RBRACE) {
            utility_u32_t ci = pz_add_const_str(c, c->cur.lexeme.data, c->cur.lexeme.len);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
            pz_advance(c);
            return;
        }
    }
    pz_parse_expr(c, 0);
}

/* Postfix `->method(...)`, `->SUPER::method(...)`, `->{key}`, `->[idx]`, `->(args)` chain */
static void pz_parse_arrow_chain(pz_compiler_t *c) {
    while (!c->had_err && pz_is_two_char_op(c, '-', '>')) {
        if (c->cur.lexeme.len == 2U) pz_advance(c);
        else { pz_advance(c); pz_advance(c); }

        if (c->cur.kind == UTILITY_TOK_LBRACE) {
            pz_advance(c);
            pz_parse_hash_key_expr(c);
            pz_expect_kind(c, UTILITY_TOK_RBRACE, "expected '}' after ->{key}");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_GET_TOP, 0U));
            /* Support chained Perl shorthand $h->{a}{b} and $h->{a}[0] */
            while (!c->had_err && (c->cur.kind == UTILITY_TOK_LBRACE || c->cur.kind == UTILITY_TOK_LBRACKET)) {
                if (c->cur.kind == UTILITY_TOK_LBRACE) {
                    pz_advance(c);
                    pz_parse_hash_key_expr(c);
                    pz_expect_kind(c, UTILITY_TOK_RBRACE, "expected '}' after chained {key}");
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_GET_TOP, 0U));
                } else {
                    pz_advance(c);
                    pz_parse_expr(c, 0);
                    pz_expect_kind(c, UTILITY_TOK_RBRACKET, "expected ']' after chained [idx]");
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET_TOP, 0U));
                }
            }
        } else if (c->cur.kind == UTILITY_TOK_LBRACKET) {
            pz_advance(c);
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RBRACKET, "expected ']' after ->[idx]");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET_TOP, 0U));
            while (!c->had_err && (c->cur.kind == UTILITY_TOK_LBRACE || c->cur.kind == UTILITY_TOK_LBRACKET)) {
                if (c->cur.kind == UTILITY_TOK_LBRACE) {
                    pz_advance(c);
                    pz_parse_hash_key_expr(c);
                    pz_expect_kind(c, UTILITY_TOK_RBRACE, "expected '}' after chained {key}");
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_GET_TOP, 0U));
                } else {
                    pz_advance(c);
                    pz_parse_expr(c, 0);
                    pz_expect_kind(c, UTILITY_TOK_RBRACKET, "expected ']' after chained [idx]");
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET_TOP, 0U));
                }
            }
        } else if (c->cur.kind == UTILITY_TOK_LPAREN) {
            utility_u32_t argc = 0U;
            pz_advance(c);
            if (c->cur.kind != UTILITY_TOK_RPAREN) {
                for (;;) {
                    pz_parse_expr(c, 0);
                    argc++;
                    if (!pz_match_punct(c, ",")) break;
                }
            }
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after ->(...) closure args");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CALL_CLOSURE, argc));
        } else if (c->cur.kind == UTILITY_TOK_IDENT) {
            int is_super = 0;
            utility_slice_t mname = c->cur.lexeme;
            utility_u32_t msym;
            utility_u32_t argc = 1U;
            pz_advance(c);
            if (pz_sl_eq(mname, "SUPER") && pz_is_two_char_op(c, ':', ':')) {
                is_super = 1;
                if (c->cur.lexeme.len == 2U) pz_advance(c);
                else { pz_advance(c); pz_advance(c); }
                if (c->cur.kind != UTILITY_TOK_IDENT) {
                    pz_error(c, "expected method name after SUPER::");
                    return;
                }
                mname = c->cur.lexeme;
                pz_advance(c);
            }
            msym = pz_intern_method_name(c, mname.data, mname.len);
            if (c->cur.kind == UTILITY_TOK_LPAREN) {
                pz_advance(c);
                if (c->cur.kind != UTILITY_TOK_RPAREN) {
                    for (;;) {
                        pz_parse_expr(c, 0);
                        argc++;
                        if (!pz_match_punct(c, ",")) break;
                    }
                }
                pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after method args");
            }
            if (is_super) {
                utility_u32_t cur_cid = pz_intern_class(c, c->cur_pkg, strlen(c->cur_pkg));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_SUPER_CALL, msym));
                (void)pz_emit(c, argc);
                (void)pz_emit(c, cur_cid);
            } else {
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CALL_METHOD, msym));
                (void)pz_emit(c, argc);
            }
        } else {
            pz_error(c, "expected method name, '{key}', '[idx]', or '(args)' after '->'");
            return;
        }
    }
}

static int pz_parse_sigil_var(pz_compiler_t *c, char sigil, utility_slice_t *out_name) {
    char sbuf[2];
    sbuf[0] = sigil; sbuf[1] = '\0';
    if (!pz_is_punct(c, sbuf)) return 0;
    pz_advance(c);
    if (c->cur.kind != UTILITY_TOK_IDENT) {
        pz_error(c, "expected variable name after sigil");
        return 0;
    }
    *out_name = c->cur.lexeme;
    pz_advance(c);
    return 1;
}

static int pz_lookup_builtin(utility_slice_t name, perlz_builtin_id_t *out_id) {
    if (pz_sl_eq(name, "substr"))    { *out_id = PZ_BI_SUBSTR;    return 1; }
    if (pz_sl_eq(name, "index"))     { *out_id = PZ_BI_INDEX;     return 1; }
    if (pz_sl_eq(name, "rindex"))    { *out_id = PZ_BI_RINDEX;    return 1; }
    if (pz_sl_eq(name, "lc"))        { *out_id = PZ_BI_LC;        return 1; }
    if (pz_sl_eq(name, "uc"))        { *out_id = PZ_BI_UC;        return 1; }
    if (pz_sl_eq(name, "lcfirst"))   { *out_id = PZ_BI_LCFIRST;   return 1; }
    if (pz_sl_eq(name, "ucfirst"))   { *out_id = PZ_BI_UCFIRST;   return 1; }
    if (pz_sl_eq(name, "chop"))      { *out_id = PZ_BI_CHOP_VAL;  return 1; }
    if (pz_sl_eq(name, "chr"))       { *out_id = PZ_BI_CHR;       return 1; }
    if (pz_sl_eq(name, "ord"))       { *out_id = PZ_BI_ORD;       return 1; }
    if (pz_sl_eq(name, "hex"))       { *out_id = PZ_BI_HEX;       return 1; }
    if (pz_sl_eq(name, "oct"))       { *out_id = PZ_BI_OCT;       return 1; }
    if (pz_sl_eq(name, "int"))       { *out_id = PZ_BI_INT;       return 1; }
    if (pz_sl_eq(name, "abs"))       { *out_id = PZ_BI_ABS;       return 1; }
    if (pz_sl_eq(name, "sprintf"))   { *out_id = PZ_BI_SPRINTF;   return 1; }
    if (pz_sl_eq(name, "pack"))      { *out_id = PZ_BI_PACK;      return 1; }
    if (pz_sl_eq(name, "unpack"))    { *out_id = PZ_BI_UNPACK;    return 1; }
    if (pz_sl_eq(name, "quotemeta")) { *out_id = PZ_BI_QUOTEMETA; return 1; }
    if (pz_sl_eq(name, "reverse"))   { *out_id = PZ_BI_REVERSE;   return 1; }
    if (pz_sl_eq(name, "ref"))       { *out_id = PZ_BI_REF;       return 1; }
    if (pz_sl_eq(name, "caller"))    { *out_id = PZ_BI_CALLER;    return 1; }
    if (pz_sl_eq(name, "warn"))      { *out_id = PZ_BI_WARN;      return 1; }
    if (pz_sl_eq(name, "binmode"))   { *out_id = PZ_BI_BINMODE;   return 1; }
    if (pz_sl_eq(name, "read"))      { *out_id = PZ_BI_READ;      return 1; }
    if (pz_sl_eq(name, "seek"))      { *out_id = PZ_BI_SEEK;      return 1; }
    if (pz_sl_eq(name, "tell"))      { *out_id = PZ_BI_TELL;      return 1; }
    if (pz_sl_eq(name, "eof"))       { *out_id = PZ_BI_EOF;       return 1; }
    if (pz_sl_eq(name, "opendir"))   { *out_id = PZ_BI_OPENDIR;   return 1; }
    if (pz_sl_eq(name, "readdir"))   { *out_id = PZ_BI_READDIR;   return 1; }
    if (pz_sl_eq(name, "closedir"))  { *out_id = PZ_BI_CLOSEDIR;  return 1; }
    if (pz_sl_eq(name, "stat"))      { *out_id = PZ_BI_STAT;      return 1; }
    if (pz_sl_eq(name, "lstat"))     { *out_id = PZ_BI_LSTAT;     return 1; }
    if (pz_sl_eq(name, "mkdir"))     { *out_id = PZ_BI_MKDIR;     return 1; }
    if (pz_sl_eq(name, "rmdir"))     { *out_id = PZ_BI_RMDIR;     return 1; }
    if (pz_sl_eq(name, "unlink"))    { *out_id = PZ_BI_UNLINK;    return 1; }
    if (pz_sl_eq(name, "rename"))    { *out_id = PZ_BI_RENAME;    return 1; }
    if (pz_sl_eq(name, "chdir"))     { *out_id = PZ_BI_CHDIR;     return 1; }
    if (pz_sl_eq(name, "getcwd"))    { *out_id = PZ_BI_GETCWD;    return 1; }
    if (pz_sl_eq(name, "splice"))    { *out_id = PZ_BI_SPLICE_VAL;return 1; }
    return 0;
}

static int pz_is_three_char_op(const pz_compiler_t *c, char a, char b, char d);
static void pz_consume_chars(pz_compiler_t *c, size_t nbytes);
static void pz_parse_atom(pz_compiler_t *c);

static void pz_parse_primary(pz_compiler_t *c) {
    if (c->had_err) return;
    if (++c->parse_depth > PZ_MAX_PARSE_DEPTH) {
        pz_error(c, "maximum expression nesting depth exceeded");
        return;
    }

    if (pz_is_two_char_op(c, '+', '+') || pz_is_two_char_op(c, '-', '-')) {
        int is_inc = pz_is_two_char_op(c, '+', '+');
        utility_slice_t vname;
        utility_u32_t slot = 0U;
        int is_our = 0;
        utility_u32_t c1 = pz_add_const_int(c, 1);
        pz_consume_chars(c, 2U);
        if (!pz_parse_sigil_var(c, '$', &vname)) {
            pz_error(c, "expected $scalar after ++/--");
            c->parse_depth--; return;
        }
        if (!pz_find_local(c, '$', vname.data, vname.len, &slot)) {
            int found_file = 0;
            if (c->in_sub) {
                utility_u32_t fi;
                for (fi = 0U; fi < c->file_local_count; fi++) {
                    if (c->file_locals[fi].sigil == '$' &&
                        c->file_locals[fi].name_len == vname.len &&
                        memcmp(c->file_locals[fi].name, vname.data, vname.len) == 0) {
                        slot = c->file_locals[fi].slot | 0x400000U;
                        found_file = 1;
                        break;
                    }
                }
            }
            if (!found_file) {
                if (pz_find_our(c, c->cur_pkg, vname.data, vname.len, &slot)) {
                    is_our = 1;
                } else {
                    pz_error(c, "use of undeclared variable in ++/-- (strict mode)");
                    c->parse_depth--; return;
                }
            }
        }
        (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c1));
        (void)pz_emit(c, PERLZ_ENC_OP(is_inc ? PERLZ_OP_ADD : PERLZ_OP_SUB, 0U));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_DUP, 0U));
        (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
        c->parse_depth--;
        return;
    }

    if (pz_match_punct(c, "+")) {
        pz_parse_primary(c);
        c->parse_depth--;
        return;
    }

    if (pz_is_punct(c, "-")) {
        size_t dash_off = c->cur.offset;
        pz_advance(c);
        if (c->cur.kind == UTILITY_TOK_IDENT && c->cur.lexeme.len == 1U &&
            c->cur.offset == dash_off + 1U) {
            char ch = c->cur.lexeme.data[0];
            perlz_builtin_id_t ft = PZ_BI_NONE;
            if (ch == 'e') ft = PZ_BI_FT_EXISTS;
            else if (ch == 'f') ft = PZ_BI_FT_FILE;
            else if (ch == 'd') ft = PZ_BI_FT_DIR;
            else if (ch == 'r') ft = PZ_BI_FT_READABLE;
            else if (ch == 'w') ft = PZ_BI_FT_WRITABLE;
            else if (ch == 'x') ft = PZ_BI_FT_EXEC;
            else if (ch == 's') ft = PZ_BI_FT_SIZE;
            else if (ch == 'z') ft = PZ_BI_FT_ZERO;
            else if (ch == 'l') ft = PZ_BI_FT_SYMLINK;
            if (ft != PZ_BI_NONE) {
                pz_advance(c);
                pz_parse_primary(c);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_BUILTIN, (((utility_u32_t)ft << 8) | 1U)));
                c->parse_depth--;
                return;
            }
        }
        pz_parse_primary(c);
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_NEG, 0U));
        c->parse_depth--;
        return;
    }
    if (pz_match_punct(c, "~")) {
        pz_parse_primary(c);
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_BIT_NOT, 0U));
        c->parse_depth--;
        return;
    }
    if (pz_match_punct(c, "!") || pz_is_kw(c, "not")) {
        if (pz_is_kw(c, "not")) pz_advance(c);
        pz_parse_primary(c);
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_NOT, 0U));
        c->parse_depth--;
        return;
    }

    pz_parse_atom(c);
    if (!c->had_err && pz_is_two_char_op(c, '*', '*') && !pz_is_three_char_op(c, '*', '*', '=')) {
        pz_consume_chars(c, 2U);
        pz_parse_primary(c);
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POW, 0U));
    }
    c->parse_depth--;
}

static void pz_parse_atom(pz_compiler_t *c) {
    if (c->had_err) return;
    if (++c->parse_depth > PZ_MAX_PARSE_DEPTH) {
        pz_error(c, "maximum expression nesting depth exceeded");
        return;
    }
    /* Hard fail-closed on symbolic references &{$name} */
    if (pz_is_punct(c, "&")) {
        pz_error(c, "symbolic references (&{...}) are unsupported in perlz");
        c->parse_depth--;
        return;
    }
    /* Anonymous array literal: [ e1, e2, ... ] */
    if (c->cur.kind == UTILITY_TOK_LBRACKET) {
        utility_u32_t cnt = 0U;
        pz_advance(c);
        if (c->cur.kind != UTILITY_TOK_RBRACKET) {
            if (pz_is_kw(c, "qw")) {
                char words[32][64];
                utility_u32_t wcnt = 0U, k;
                if (!pz_parse_qw_list(c, words, &wcnt)) { c->parse_depth--; return; }
                for (k = 0U; k < wcnt; k++) {
                    utility_u32_t ci = pz_add_const_str(c, words[k], strlen(words[k]));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
                }
                cnt = wcnt;
            } else {
                for (;;) {
                    pz_parse_expr(c, 0);
                    cnt++;
                    if (!pz_match_punct(c, ",")) break;
                    if (c->cur.kind == UTILITY_TOK_RBRACKET) break;
                }
            }
        }
        pz_expect_kind(c, UTILITY_TOK_RBRACKET, "expected ']' after anonymous array literal");
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_NEW, cnt));
        pz_parse_arrow_chain(c);
        c->parse_depth--;
        return;
    }
    /* Anonymous hash literal: { 'k' => 1, 'v' => 2 } */
    if (c->cur.kind == UTILITY_TOK_LBRACE) {
        utility_u32_t pairs = 0U;
        pz_advance(c);
        if (c->cur.kind != UTILITY_TOK_RBRACE) {
            for (;;) {
                pz_parse_expr(c, 0);
                if (pz_is_two_char_op(c, '=', '>')) {
                    if (c->cur.lexeme.len == 2U) pz_advance(c);
                    else { pz_advance(c); pz_advance(c); }
                } else if (!pz_match_punct(c, ",")) {
                    pz_error(c, "expected '=>' or ',' in anonymous hash literal");
                    c->parse_depth--;
                    return;
                }
                pz_parse_expr(c, 0);
                pairs++;
                if (!pz_match_punct(c, ",")) break;
                if (c->cur.kind == UTILITY_TOK_RBRACE) break;
            }
        }
        pz_expect_kind(c, UTILITY_TOK_RBRACE, "expected '}' after anonymous hash literal");
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_NEW, pairs));
        pz_parse_arrow_chain(c);
        c->parse_depth--;
        return;
    }
    if (c->cur.kind == UTILITY_TOK_LPAREN) {
        pz_advance(c);
        if (c->cur.kind == UTILITY_TOK_RPAREN) {
            pz_advance(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_NEW, 0U));
            c->parse_depth--;
            return;
        }
        pz_parse_expr(c, 0);
        if (pz_match_punct(c, ",")) {
            utility_u32_t lcnt = 1U;
            while (!c->had_err && c->cur.kind != UTILITY_TOK_RPAREN && c->cur.kind != UTILITY_TOK_EOF) {
                pz_parse_expr(c, 0);
                lcnt++;
                if (!pz_match_punct(c, ",")) break;
            }
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_NEW, lcnt));
            c->parse_depth--;
            return;
        }
        pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
        pz_parse_arrow_chain(c);
        c->parse_depth--;
        return;
    }
    /* Backslash reference: \@arr, \%hash, \$scalar */
    if (pz_is_punct(c, "\\")) {
        pz_advance(c);
        if (pz_is_punct(c, "@")) {
            utility_slice_t aname;
            utility_u32_t slot = 0U;
            if (!pz_parse_sigil_var(c, '@', &aname) ||
                !pz_find_local(c, '@', aname.data, aname.len, &slot)) {
                pz_error(c, "undeclared @array in \\@array reference");
                c->parse_depth--; return;
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, slot));
            c->parse_depth--; return;
        }
        if (pz_is_punct(c, "%")) {
            utility_slice_t hname;
            utility_u32_t slot = 0U;
            if (!pz_parse_sigil_var(c, '%', &hname) ||
                !pz_find_local(c, '%', hname.data, hname.len, &slot)) {
                pz_error(c, "undeclared %hash in \\%hash reference");
                c->parse_depth--; return;
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, slot));
            c->parse_depth--; return;
        }
        pz_parse_atom(c);
        c->parse_depth--; return;
    }
    /* Diamond filehandle read: <$fh> -> array of lines */
    if (pz_is_punct(c, "<")) {
        utility_slice_t fhname;
        utility_u32_t fh_slot = 0U;
        utility_u32_t arr_slot, ln_slot, loop_pc, j_done;
        char tbuf[32];
        pz_advance(c);
        if (!pz_parse_sigil_var(c, '$', &fhname) ||
            !pz_find_local(c, '$', fhname.data, fhname.len, &fh_slot)) {
            pz_error(c, "expected declared $fh inside <$fh>");
            c->parse_depth--; return;
        }
        pz_expect_punct(c, ">", "expected '>' after <$fh");
        (void)snprintf(tbuf, sizeof(tbuf), "__rl_arr_%lu", (unsigned long)c->prog->code_len);
        arr_slot = pz_declare_local(c, '@', tbuf, strlen(tbuf));
        (void)snprintf(tbuf, sizeof(tbuf), "__rl_ln_%lu", (unsigned long)c->prog->code_len);
        ln_slot  = pz_declare_local(c, '$', tbuf, strlen(tbuf));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_NEW, 0U));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, arr_slot));
        loop_pc = c->prog->code_len;
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, fh_slot));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_FILE_READLINE, 0U));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, ln_slot));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, ln_slot));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_IS_DEFINED, 0U));
        j_done = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, ln_slot));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_PUSH, arr_slot));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, loop_pc));
        pz_patch_jump(c, j_done, c->prog->code_len);
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, arr_slot));
        c->parse_depth--; return;
    }
    if (c->cur.kind == UTILITY_TOK_NUMBER) {
        char tmp[64];
        size_t n = c->cur.lexeme.len, k;
        int is_fl = 0;
        if (n >= sizeof(tmp)) { pz_error(c, "numeric literal too long"); c->parse_depth--; return; }
        memcpy(tmp, c->cur.lexeme.data, n);
        tmp[n] = '\0';
        for (k = 0U; k < n; k++) {
            if (tmp[k] == '.' || tmp[k] == 'e' || tmp[k] == 'E') is_fl = 1;
        }
        if (is_fl) {
            utility_u32_t ci = pz_add_const_float(c, strtod(tmp, NULL));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_FLOAT, ci));
        } else {
            utility_u32_t ci = pz_add_const_int(c, (utility_i64_t)strtol(tmp, NULL, 0));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, ci));
        }
        pz_advance(c);
        c->parse_depth--;
        return;
    }
    if (c->cur.kind == UTILITY_TOK_STRING) {
        utility_slice_t pl = c->cur.payload;
        pz_advance(c);
        pz_emit_interpolated_string(c, pl);
        c->parse_depth--;
        return;
    }
    if (c->cur.kind == UTILITY_TOK_CHAR) {
        utility_u32_t ci = pz_add_const_str(c, c->cur.payload.data, c->cur.payload.len);
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
        pz_advance(c);
        c->parse_depth--;
        return;
    }
    /* @arr, @$ref, @INC, @ARGV, @arr[i1,i2], @hash{k1,k2} */
    if (pz_is_punct(c, "@")) {
        utility_slice_t vname;
        utility_u32_t slot = 0U;
        pz_advance(c);
        if (pz_is_punct(c, "$")) {
            pz_advance(c);
            if (c->cur.kind != UTILITY_TOK_IDENT) {
                pz_error(c, "expected scalar arrayref name after @$");
                c->parse_depth--; return;
            }
            vname = c->cur.lexeme;
            pz_advance(c);
            if (!pz_find_local(c, '$', vname.data, vname.len, &slot)) {
                if (pz_find_our(c, c->cur_pkg, vname.data, vname.len, &slot)) {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_OUR, slot));
                    pz_parse_arrow_chain(c);
                    c->parse_depth--; return;
                }
                pz_error(c, "use of undeclared $arrayref in @$ref");
                c->parse_depth--; return;
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, slot));
            pz_parse_arrow_chain(c);
            c->parse_depth--; return;
        }
        if (c->cur.kind != UTILITY_TOK_IDENT) {
            pz_error(c, "expected variable name after '@'");
            c->parse_depth--; return;
        }
        vname = c->cur.lexeme;
        pz_advance(c);
        if (pz_sl_eq(vname, "INC")) {
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_INC, 0U));
            pz_parse_arrow_chain(c);
            c->parse_depth--; return;
        }
        if (pz_sl_eq(vname, "ARGV")) {
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_ARGV, 0U));
            pz_parse_arrow_chain(c);
            c->parse_depth--; return;
        }
        if (c->cur.kind == UTILITY_TOK_LBRACKET) {
            utility_u32_t scnt = 0U;
            if (!pz_find_local(c, '@', vname.data, vname.len, &slot)) {
                pz_error(c, "undeclared @array in array slice");
                c->parse_depth--; return;
            }
            pz_advance(c);
            if (c->cur.kind != UTILITY_TOK_RBRACKET) {
                for (;;) {
                    pz_parse_expr(c, 0);
                    scnt++;
                    if (!pz_match_punct(c, ",")) break;
                }
            }
            pz_expect_kind(c, UTILITY_TOK_RBRACKET, "expected ']' in array slice");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_SLICE, slot));
            (void)pz_emit(c, scnt);
            c->parse_depth--; return;
        }
        if (c->cur.kind == UTILITY_TOK_LBRACE) {
            utility_u32_t scnt = 0U;
            if (!pz_find_local(c, '%', vname.data, vname.len, &slot)) {
                pz_error(c, "undeclared %hash in hash slice");
                c->parse_depth--; return;
            }
            pz_advance(c);
            if (c->cur.kind != UTILITY_TOK_RBRACE) {
                for (;;) {
                    pz_parse_expr(c, 0);
                    scnt++;
                    if (!pz_match_punct(c, ",")) break;
                }
            }
            pz_expect_kind(c, UTILITY_TOK_RBRACE, "expected '}' in hash slice");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_SLICE, slot));
            (void)pz_emit(c, scnt);
            c->parse_depth--; return;
        }
        if (!pz_find_local(c, '@', vname.data, vname.len, &slot)) {
            pz_error(c, "use of undeclared @array");
            c->parse_depth--;
            return;
        }
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, slot));
        pz_parse_arrow_chain(c);
        c->parse_depth--;
        return;
    }
    /* $@, $#, $!, $?, $^O, $/, $0..$15 regex captures, $ENV{k}, $ARGV[i], $a[idx], $h{key}, or $scalar */
    if (pz_is_punct(c, "$")) {
        utility_u32_t sigil_line = (utility_u32_t)c->cur.line;
        utility_u32_t sigil_col  = (utility_u32_t)c->cur.col;
        /* $#arr -> last index of @arr (ARR_LEN - 1); intercept BEFORE lexer eats # comment */
        if (c->cur.offset + 1U < c->lex.input.len &&
            c->lex.input.data[c->cur.offset + 1U] == '#') {
            size_t p = c->cur.offset + 2U;
            size_t s0 = p;
            utility_u32_t slot = 0U;
            utility_u32_t c1;
            while (p < c->lex.input.len && pz_p_is_ident_cont((unsigned char)c->lex.input.data[p])) p++;
            if (p == s0 || !pz_find_local(c, '@', c->lex.input.data + s0, p - s0, &slot)) {
                pz_error_at(c, sigil_line, sigil_col, "undeclared @array in $#arr");
                c->parse_depth--; return;
            }
            c->lex.pos = p;
            c->lex.col += (p - c->cur.offset);
            c->lex.has_peek = 0;
            pz_advance(c);
            c1 = pz_add_const_int(c, 1);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_LEN, slot));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c1));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_SUB, 0U));
            c->parse_depth--; return;
        }
        pz_advance(c);
        if (pz_is_punct(c, "@")) {
            pz_advance(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_EVAL_ERR, 0U));
            c->parse_depth--;
            return;
        }
        /* $#arr -> last index of @arr (len - 1) */
        if (c->cur.offset > 0U && c->lex.input.data[c->cur.offset - 1U] == '$' &&
            c->cur.offset < c->lex.input.len && c->lex.input.data[c->cur.offset] == '#') {
            /* handled if lexer didn't swallow # as comment */
        }
        if (pz_is_punct(c, "!")) {
            utility_u32_t ci = pz_add_const_str(c, "", 0U);
            pz_advance(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
            c->parse_depth--; return;
        }
        if (pz_is_punct(c, "?") || pz_is_punct(c, ".")) {
            utility_u32_t ci = pz_add_const_int(c, 0);
            pz_advance(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, ci));
            c->parse_depth--; return;
        }
        if (pz_is_punct(c, "/")) {
            utility_u32_t ci = pz_add_const_str(c, "\n", 1U);
            pz_advance(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
            c->parse_depth--; return;
        }
        if (pz_is_punct(c, "^")) {
            pz_advance(c);
            if (c->cur.kind == UTILITY_TOK_IDENT && pz_sl_eq(c->cur.lexeme, "O")) {
                utility_u32_t ci = pz_add_const_str(c, "linux", 5U);
                pz_advance(c);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
                c->parse_depth--; return;
            }
            if (c->cur.kind == UTILITY_TOK_IDENT) pz_advance(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
            c->parse_depth--; return;
        }
        if (c->cur.kind == UTILITY_TOK_NUMBER) {
            long g = strtol(c->cur.lexeme.data, NULL, 10);
            if (g < 0L || g >= (long)UTILITY_REGEX_MAX_GROUPS) {
                pz_error_at(c, sigil_line, sigil_col, "regex capture group out of range ($0..$15)");
                c->parse_depth--;
                return;
            }
            pz_advance(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_CAPTURE, (utility_u32_t)g));
            c->parse_depth--;
            return;
        }
        if (c->cur.kind != UTILITY_TOK_IDENT) {
            pz_error_at(c, sigil_line, sigil_col, "expected variable name or capture index after '$'");
            c->parse_depth--;
            return;
        }
        {
            utility_slice_t vname = c->cur.lexeme;
            utility_u32_t slot = 0U;
            pz_advance(c);
            if (c->cur.kind == UTILITY_TOK_LBRACKET) {
                if (pz_sl_eq(vname, "ARGV") || pz_sl_eq(vname, "INC")) {
                    (void)pz_emit(c, PERLZ_ENC_OP(pz_sl_eq(vname, "ARGV") ? PERLZ_OP_LOAD_ARGV : PERLZ_OP_LOAD_INC, 0U));
                    pz_advance(c);
                    pz_parse_expr(c, 0);
                    pz_expect_kind(c, UTILITY_TOK_RBRACKET, "expected ']'");
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET_TOP, 0U));
                    pz_parse_arrow_chain(c);
                    c->parse_depth--; return;
                }
                if (!pz_find_local(c, '@', vname.data, vname.len, &slot)) {
                    char eb[128];
                    (void)snprintf(eb, sizeof(eb), "undeclared @%.*s in subscript",
                                   (int)(vname.len < 60U ? vname.len : 60U), vname.data);
                    pz_error_at(c, sigil_line, sigil_col, eb);
                    c->parse_depth--;
                    return;
                }
                pz_advance(c);
                pz_parse_expr(c, 0);
                pz_expect_kind(c, UTILITY_TOK_RBRACKET, "expected ']'");
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET, slot));
                pz_parse_arrow_chain(c);
                c->parse_depth--;
                return;
            }
            if (c->cur.kind == UTILITY_TOK_LBRACE) {
                if (pz_sl_eq(vname, "ENV")) {
                    pz_advance(c);
                    pz_parse_expr(c, 0);
                    pz_expect_kind(c, UTILITY_TOK_RBRACE, "expected '}'");
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_BUILTIN, (((utility_u32_t)PZ_BI_ENV_GET << 8) | 1U)));
                    c->parse_depth--; return;
                }
                if (!pz_find_local(c, '%', vname.data, vname.len, &slot)) {
                    char eb[128];
                    (void)snprintf(eb, sizeof(eb), "undeclared %%%.*s in subscript",
                                   (int)(vname.len < 60U ? vname.len : 60U), vname.data);
                    pz_error_at(c, sigil_line, sigil_col, eb);
                    c->parse_depth--;
                    return;
                }
                pz_advance(c);
                pz_parse_hash_key_expr(c);
                pz_expect_kind(c, UTILITY_TOK_RBRACE, "expected '}'");
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_GET, slot));
                pz_parse_arrow_chain(c);
                c->parse_depth--;
                return;
            }
            if (!pz_find_local(c, '$', vname.data, vname.len, &slot)) {
                utility_u32_t oslot = 0U;
                if (c->in_sub) {
                    utility_u32_t fi;
                    for (fi = 0U; fi < c->file_local_count; fi++) {
                        if (c->file_locals[fi].sigil == '$' &&
                            c->file_locals[fi].name_len == vname.len &&
                            memcmp(c->file_locals[fi].name, vname.data, vname.len) == 0) {
                            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, c->file_locals[fi].slot | 0x400000U));
                            pz_parse_arrow_chain(c);
                            c->parse_depth--;
                            return;
                        }
                    }
                }
                if (pz_find_our(c, c->cur_pkg, vname.data, vname.len, &oslot)) {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_OUR, oslot));
                    pz_parse_arrow_chain(c);
                    c->parse_depth--;
                    return;
                }
                if (pz_sl_eq(vname, "_")) {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
                    c->parse_depth--;
                    return;
                }
                {
                    char eb[160];
                    (void)snprintf(eb, sizeof(eb),
                                   "use of undeclared lexical variable '$%.*s' (strict mode)",
                                   (int)(vname.len < 60U ? vname.len : 60U), vname.data);
                    pz_error_at(c, sigil_line, sigil_col, eb);
                }
                c->parse_depth--;
                return;
            }
            /* Check for $var =~ s/// (in-place substitution expression) */
            if (pz_is_two_char_op(c, '=', '~')) {
                int is_subst = 0;
                utility_u32_t ridx = 0U;
                size_t after_op = c->cur.offset + 2U;
                if (pz_scan_regex_after_op(c, after_op, &is_subst, &ridx) != 0) {
                    c->parse_depth--;
                    return;
                }
                if (is_subst) {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_REGEX_SUBST, slot));
                    (void)pz_emit(c, ridx);
                } else {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, slot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_REGEX_MATCH, ridx));
                }
                c->parse_depth--;
                return;
            }
            if (pz_is_two_char_op(c, '!', '~')) {
                int is_subst = 0;
                utility_u32_t ridx = 0U;
                size_t after_op = c->cur.offset + 2U;
                if (pz_scan_regex_after_op(c, after_op, &is_subst, &ridx) != 0) {
                    c->parse_depth--;
                    return;
                }
                if (is_subst) {
                    pz_error(c, "cannot use s/// with !~");
                    c->parse_depth--;
                    return;
                }
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, slot));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_REGEX_MATCH, ridx));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_NOT, 0U));
                c->parse_depth--;
                return;
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, slot));
            if (pz_is_two_char_op(c, '+', '+') || pz_is_two_char_op(c, '-', '-')) {
                int is_inc = pz_is_two_char_op(c, '+', '+');
                utility_u32_t c1 = pz_add_const_int(c, 1);
                pz_consume_chars(c, 2U);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_DUP, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c1));
                (void)pz_emit(c, PERLZ_ENC_OP(is_inc ? PERLZ_OP_ADD : PERLZ_OP_SUB, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, slot));
                c->parse_depth--;
                return;
            }
            pz_parse_arrow_chain(c);
            c->parse_depth--;
            return;
        }
    }

    if (c->cur.kind == UTILITY_TOK_IDENT) {
        utility_slice_t name = c->cur.lexeme;
        if (pz_sl_eq(name, "undef")) {
            pz_advance(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "true")) {
            pz_advance(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_BOOL, 1U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "false")) {
            pz_advance(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_BOOL, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "length")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after length");
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after length");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STR_LEN, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "scalar")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after scalar");
            if (pz_is_punct(c, "@")) {
                utility_slice_t aname;
                utility_u32_t slot = 0U;
                if (!pz_parse_sigil_var(c, '@', &aname)) { c->parse_depth--; return; }
                if (pz_sl_eq(aname, "INC") || pz_sl_eq(aname, "ARGV")) {
                    pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
                    (void)pz_emit(c, PERLZ_ENC_OP(pz_sl_eq(aname, "INC") ? PERLZ_OP_LOAD_INC : PERLZ_OP_LOAD_ARGV, 0U));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_BUILTIN, (((utility_u32_t)PZ_BI_SCALAR << 8) | 1U)));
                } else if (!pz_find_local(c, '@', aname.data, aname.len, &slot)) {
                    pz_error(c, "scalar() expects declared @array");
                    c->parse_depth--; return;
                } else {
                    pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_LEN, slot));
                }
            } else {
                pz_parse_expr(c, 0);
                pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_BUILTIN, (((utility_u32_t)PZ_BI_SCALAR << 8) | 1U)));
            }
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "pop") || pz_sl_eq(name, "shift")) {
            int is_shift = pz_sl_eq(name, "shift");
            utility_slice_t aname;
            utility_u32_t slot = 0U;
            pz_advance(c);
            if (c->cur.kind == UTILITY_TOK_LPAREN) {
                pz_advance(c);
                if (c->cur.kind == UTILITY_TOK_RPAREN) {
                    pz_advance(c);
                    if (!pz_find_local(c, '@', "_", 1U, &slot)) {
                        pz_error(c, "pop/shift without array requires @_");
                        c->parse_depth--; return;
                    }
                } else {
                    if (!pz_parse_sigil_var(c, '@', &aname) || !pz_find_local(c, '@', aname.data, aname.len, &slot)) {
                        pz_error(c, "pop/shift expects declared @array");
                        c->parse_depth--; return;
                    }
                    pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
                }
            } else if (pz_is_punct(c, "@")) {
                if (!pz_parse_sigil_var(c, '@', &aname) || !pz_find_local(c, '@', aname.data, aname.len, &slot)) {
                    pz_error(c, "pop/shift expects declared @array");
                    c->parse_depth--; return;
                }
            } else {
                if (!pz_find_local(c, '@', "_", 1U, &slot)) {
                    pz_error(c, "bare pop/shift requires @_");
                    c->parse_depth--; return;
                }
            }
            (void)pz_emit(c, PERLZ_ENC_OP(is_shift ? PERLZ_OP_ARR_SHIFT : PERLZ_OP_ARR_POP, slot));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "qw")) {
            char words[32][64];
            utility_u32_t wcnt = 0U, k;
            if (!pz_parse_qw_list(c, words, &wcnt)) { c->parse_depth--; return; }
            for (k = 0U; k < wcnt; k++) {
                utility_u32_t ci = pz_add_const_str(c, words[k], strlen(words[k]));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_NEW, wcnt));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "wantarray")) {
            pz_advance(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_BOOL, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "map") || pz_sl_eq(name, "grep")) {
            int is_map = pz_sl_eq(name, "map");
            utility_u32_t src_slot, dst_slot, idx_slot, it_slot;
            utility_u32_t c0 = pz_add_const_int(c, 0);
            utility_u32_t c1 = pz_add_const_int(c, 1);
            utility_u32_t loop_pc, j_done, j_skip = 0U;
            size_t body_pos, body_line, body_col;
            size_t saved_lcnt = c->local_count;
            char tbuf[32];
            pz_advance(c);
            if (c->cur.kind != UTILITY_TOK_LBRACE) {
                pz_error(c, "expected '{' after map/grep");
                c->parse_depth--; return;
            }
            /* Record body start, skip over { ... } to parse list expr first */
            body_pos  = c->cur.offset;
            body_line = c->cur.line;
            body_col  = c->cur.col;
            {
                int bdepth = 1;
                pz_advance(c);
                while (!c->had_err && bdepth > 0 && c->cur.kind != UTILITY_TOK_EOF) {
                    if (c->cur.kind == UTILITY_TOK_LBRACE) bdepth++;
                    else if (c->cur.kind == UTILITY_TOK_RBRACE) bdepth--;
                    pz_advance(c);
                }
            }
            /* Parse source list expression into src_slot */
            pz_parse_expr(c, 0);
            {
                size_t after_list_pos  = c->cur.offset;
                size_t after_list_line = c->cur.line;
                size_t after_list_col  = c->cur.col;
                (void)snprintf(tbuf, sizeof(tbuf), "__mg_src_%lu", (unsigned long)c->prog->code_len);
                src_slot = pz_declare_local(c, '@', tbuf, strlen(tbuf));
                (void)snprintf(tbuf, sizeof(tbuf), "__mg_dst_%lu", (unsigned long)c->prog->code_len);
                dst_slot = pz_declare_local(c, '@', tbuf, strlen(tbuf));
                (void)snprintf(tbuf, sizeof(tbuf), "__mg_idx_%lu", (unsigned long)c->prog->code_len);
                idx_slot = pz_declare_local(c, '$', tbuf, strlen(tbuf));
                it_slot  = pz_declare_local(c, '$', "_", 1U);

                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, src_slot));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_NEW, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, dst_slot));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c0));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, idx_slot));

                loop_pc = c->prog->code_len;
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_slot));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_LEN, src_slot));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LT_NUM, 0U));
                j_done = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));

                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_slot));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET, src_slot));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, it_slot));

                /* Rewind lexer to body `{ ... }` and compile the expression */
                c->lex.pos = body_pos;
                c->lex.line = body_line;
                c->lex.col = body_col;
                c->lex.has_peek = 0;
                pz_advance(c);
                pz_expect_kind(c, UTILITY_TOK_LBRACE, "expected '{'");
                pz_parse_expr(c, 0);
                (void)pz_match_punct(c, ";");
                pz_expect_kind(c, UTILITY_TOK_RBRACE, "expected '}'");

                if (is_map) {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_PUSH, dst_slot));
                } else {
                    j_skip = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, it_slot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_PUSH, dst_slot));
                    pz_patch_jump(c, j_skip, c->prog->code_len);
                }

                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_slot));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c1));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ADD, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, idx_slot));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, loop_pc));
                pz_patch_jump(c, j_done, c->prog->code_len);

                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, dst_slot));

                /* Restore lexer position right after list expr */
                c->lex.pos = after_list_pos;
                c->lex.line = after_list_line;
                c->lex.col = after_list_col;
                c->lex.has_peek = 0;
                pz_advance(c);
                (void)saved_lcnt;
            }
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "splice")) {
            utility_slice_t aname;
            utility_u32_t aslot = 0U, rcnt = 0U;
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after splice");
            if (!pz_parse_sigil_var(c, '@', &aname) ||
                !pz_find_local(c, '@', aname.data, aname.len, &aslot)) {
                pz_error(c, "splice() expects declared @array");
                c->parse_depth--; return;
            }
            pz_expect_punct(c, ",", "expected ',' after @array in splice");
            pz_parse_expr(c, 0); /* offset */
            if (pz_match_punct(c, ",")) {
                pz_parse_expr(c, 0); /* length */
                while (pz_match_punct(c, ",")) {
                    pz_parse_expr(c, 0);
                    rcnt++;
                }
            } else {
                utility_u32_t cbig = pz_add_const_int(c, 65536);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, cbig));
            }
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after splice");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_SPLICE, aslot));
            (void)pz_emit(c, rcnt);
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "sort")) {
            utility_u32_t sort_mode = 0U;
            int has_paren = 0;
            pz_advance(c);
            if (c->cur.kind == UTILITY_TOK_LBRACE) {
                int bdepth = 1;
                int saw_num_cmp = 0;
                int saw_str_cmp = 0;
                int saw_b_first = 0;
                int saw_first_var = 0;
                pz_advance(c);
                while (!c->had_err && bdepth > 0 && c->cur.kind != UTILITY_TOK_EOF) {
                    if (c->cur.kind == UTILITY_TOK_LBRACE) bdepth++;
                    else if (c->cur.kind == UTILITY_TOK_RBRACE) bdepth--;
                    else if (pz_is_three_char_op(c, '<', '=', '>')) {
                        saw_num_cmp = 1;
                        pz_consume_chars(c, 3U);
                        continue;
                    } else if (pz_is_kw(c, "cmp")) {
                        saw_str_cmp = 1;
                    } else if (!saw_first_var && c->cur.kind == UTILITY_TOK_IDENT &&
                               (pz_sl_eq(c->cur.lexeme, "a") || pz_sl_eq(c->cur.lexeme, "b"))) {
                        saw_first_var = 1;
                        if (pz_sl_eq(c->cur.lexeme, "b")) saw_b_first = 1;
                    }
                    pz_advance(c);
                }
                if (saw_num_cmp) sort_mode = saw_b_first ? 2U : 1U;
                else if (saw_str_cmp && saw_b_first) sort_mode = 3U;
            }
            if (c->cur.kind == UTILITY_TOK_LPAREN) {
                has_paren = 1;
                pz_advance(c);
            }
            pz_parse_expr(c, 0);
            if (has_paren) {
                pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_SORT, sort_mode));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "join")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after join");
            pz_parse_expr(c, 0);
            pz_expect_punct(c, ",", "expected ',' in join(sep, @arr)");
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STR_JOIN, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "split")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after split");
            if (pz_is_punct(c, "/")) {
                size_t p = c->cur.offset + 1U;
                size_t s0 = p;
                utility_u32_t ci;
                while (p < c->lex.input.len && c->lex.input.data[p] != '/') {
                    if (c->lex.input.data[p] == '\\' && p + 1U < c->lex.input.len) p++;
                    p++;
                }
                ci = pz_add_const_str(c, c->lex.input.data + s0, p - s0);
                if (p < c->lex.input.len) p++;
                c->lex.pos = p;
                c->lex.has_peek = 0;
                pz_advance(c);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
            } else {
                pz_parse_expr(c, 0);
            }
            pz_expect_punct(c, ",", "expected ',' in split(sep, str)");
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STR_SPLIT, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "q") || pz_sl_eq(name, "qq")) {
            size_t q_start = c->cur.offset;
            size_t look = q_start + name.len;
            while (look < c->lex.input.len &&
                   (c->lex.input.data[look] == ' ' || c->lex.input.data[look] == '\t')) {
                look++;
            }
            if (look < c->lex.input.len &&
                !pz_p_is_ident_cont((unsigned char)c->lex.input.data[look]) &&
                c->lex.input.data[look] != '=' && c->lex.input.data[look] != ';' &&
                c->lex.input.data[look] != ',') {
                perlz_ql_result_t ql;
                const char *qerr = NULL;
                if (perlz_lex_quotelike(&c->lex, q_start, 0, &ql, &qerr) != 0) {
                    pz_error(c, qerr ? qerr : "invalid q/qq literal");
                    c->parse_depth--; return;
                }
                pz_advance(c);
                if (ql.kind == PERLZ_QL_Q) {
                    utility_u32_t ci = pz_add_const_str(c, ql.part1.data ? ql.part1.data : "", ql.part1.len);
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
                } else {
                    utility_slice_t qs;
                    qs.data = ql.part1.data ? ql.part1.data : "";
                    qs.len  = ql.part1.len;
                    pz_emit_interpolated_string(c, qs);
                }
                perlz_ql_result_free(&ql);
                c->parse_depth--; return;
            }
        }
        if (pz_sl_eq(name, "keys") || pz_sl_eq(name, "values")) {
            int is_keys = pz_sl_eq(name, "keys");
            int has_paren = 0;
            utility_slice_t hname;
            utility_u32_t slot = 0U;
            pz_advance(c);
            if (c->cur.kind == UTILITY_TOK_LPAREN) {
                has_paren = 1;
                pz_advance(c);
            }
            if (pz_is_punct(c, "%")) {
                pz_advance(c);
                if (pz_is_punct(c, "$")) {
                    pz_advance(c);
                    if (c->cur.kind == UTILITY_TOK_IDENT &&
                        pz_find_local(c, '$', c->cur.lexeme.data, c->cur.lexeme.len, &slot)) {
                        pz_advance(c);
                    } else if (c->cur.kind == UTILITY_TOK_IDENT &&
                               pz_find_our(c, c->cur_pkg, c->cur.lexeme.data, c->cur.lexeme.len, &slot)) {
                        slot |= 0x800000U;
                        pz_advance(c);
                    } else {
                        pz_error(c, "keys/values %$ref expects declared $hashref");
                        c->parse_depth--; return;
                    }
                } else if (c->cur.kind == UTILITY_TOK_IDENT &&
                           pz_find_local(c, '%', c->cur.lexeme.data, c->cur.lexeme.len, &slot)) {
                    pz_advance(c);
                } else {
                    pz_error(c, "keys/values expects declared %hash or %$hashref");
                    c->parse_depth--; return;
                }
            } else if (pz_parse_sigil_var(c, '$', &hname)) {
                if (pz_find_local(c, '$', hname.data, hname.len, &slot)) {
                    /* keys($hashref) local */
                } else if (pz_find_our(c, c->cur_pkg, hname.data, hname.len, &slot)) {
                    slot |= 0x800000U;
                } else {
                    pz_error(c, "keys/values expects declared %hash, %$hashref, or $hashref");
                    c->parse_depth--; return;
                }
            } else {
                pz_error(c, "keys/values expects declared %hash, %$hashref, or $hashref");
                c->parse_depth--; return;
            }
            if (has_paren) {
                pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            }
            (void)pz_emit(c, PERLZ_ENC_OP(is_keys ? PERLZ_OP_HASH_KEYS : PERLZ_OP_HASH_VALUES, slot));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "exists") || pz_sl_eq(name, "delete")) {
            int is_ex = pz_sl_eq(name, "exists");
            int has_paren;
            utility_slice_t hname;
            utility_u32_t slot = 0U;
            pz_advance(c);
            has_paren = (c->cur.kind == UTILITY_TOK_LPAREN);
            if (has_paren) pz_advance(c);
            if (!pz_parse_sigil_var(c, '$', &hname) || !pz_find_local(c, '%', hname.data, hname.len, &slot)) {
                pz_error(c, "exists/delete expects $hash{key}");
                c->parse_depth--; return;
            }
            pz_expect_kind(c, UTILITY_TOK_LBRACE, "expected '{' in $hash{key}");
            pz_parse_hash_key_expr(c);
            pz_expect_kind(c, UTILITY_TOK_RBRACE, "expected '}'");
            if (has_paren) pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(is_ex ? PERLZ_OP_HASH_EXISTS : PERLZ_OP_HASH_DELETE, slot));
            c->parse_depth--; return;
        }
        /* Phase 3 built-ins: defined() / defined $expr, chan(), chan_send(), chan_recv() */
        if (pz_sl_eq(name, "defined")) {
            pz_advance(c);
            if (c->cur.kind == UTILITY_TOK_LPAREN) {
                pz_advance(c);
                pz_parse_expr(c, 0);
                pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            } else {
                pz_parse_primary(c);
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_IS_DEFINED, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "chan")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after chan");
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CHAN_NEW, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "chan_send")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after chan_send");
            pz_parse_expr(c, 0);
            pz_expect_punct(c, ",", "expected ',' in chan_send(ch, val)");
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CHAN_SEND, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "chan_recv")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after chan_recv");
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CHAN_RECV, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "die")) {
            pz_advance(c);
            pz_parse_expr(c, 0);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_DIE, 0U));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
            c->parse_depth--; return;
        }
        /* Phase 4a built-ins: open, close, readline, file_write, chomp */
        if (pz_sl_eq(name, "open")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after open");
            if (pz_is_kw(c, "my")) {
                utility_slice_t fhname;
                utility_u32_t fh_slot;
                pz_advance(c);
                if (!pz_parse_sigil_var(c, '$', &fhname)) { c->parse_depth--; return; }
                fh_slot = pz_declare_local(c, '$', fhname.data, fhname.len);
                pz_expect_punct(c, ",", "expected ',' after open(my $fh");
                pz_parse_expr(c, 0);
                pz_expect_punct(c, ",", "expected ',' in open(my $fh, mode, path)");
                pz_parse_expr(c, 0);
                pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_FILE_OPEN, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_DUP, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, fh_slot));
                c->parse_depth--; return;
            }
            pz_parse_expr(c, 0);
            pz_expect_punct(c, ",", "expected ',' in open(mode, path)");
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_FILE_OPEN, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "close")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after close");
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_FILE_CLOSE, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "readline")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after readline");
            if (c->cur.kind == UTILITY_TOK_RPAREN) {
                pz_advance(c);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_FILE_READLINE, 1U));
            } else {
                pz_parse_expr(c, 0);
                pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_FILE_READLINE, 0U));
            }
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "file_write")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after file_write");
            pz_parse_expr(c, 0);
            pz_expect_punct(c, ",", "expected ',' in file_write(fh, data)");
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_FILE_WRITE, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "chomp")) {
            utility_u32_t slot = 0U;
            pz_advance(c);
            if (c->cur.kind == UTILITY_TOK_LPAREN) {
                pz_advance(c);
                if (c->cur.kind == UTILITY_TOK_RPAREN) {
                    pz_advance(c);
                    if (!pz_find_local(c, '$', "_", 1U, &slot)) {
                        pz_error(c, "chomp() without arg requires lexical $_");
                        c->parse_depth--; return;
                    }
                } else if (pz_is_punct(c, "@")) {
                    utility_slice_t aname;
                    utility_u32_t aslot = 0U, idx_slot, tmp_slot, c0, c1, loop_pc, j_done;
                    char tbuf[32];
                    if (!pz_parse_sigil_var(c, '@', &aname) ||
                        !pz_find_local(c, '@', aname.data, aname.len, &aslot)) {
                        pz_error(c, "chomp(@arr) expects declared @array");
                        c->parse_depth--; return;
                    }
                    pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
                    (void)snprintf(tbuf, sizeof(tbuf), "__ch_idx_%lu", (unsigned long)c->prog->code_len);
                    idx_slot = pz_declare_local(c, '$', tbuf, strlen(tbuf));
                    (void)snprintf(tbuf, sizeof(tbuf), "__ch_tmp_%lu", (unsigned long)c->prog->code_len);
                    tmp_slot = pz_declare_local(c, '$', tbuf, strlen(tbuf));
                    c0 = pz_add_const_int(c, 0);
                    c1 = pz_add_const_int(c, 1);
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c0));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, idx_slot));
                    loop_pc = c->prog->code_len;
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_slot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_LEN, aslot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LT_NUM, 0U));
                    j_done = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_slot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET, aslot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, tmp_slot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CHOMP, tmp_slot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_slot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, tmp_slot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_SET, aslot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_slot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c1));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ADD, 0U));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, idx_slot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, loop_pc));
                    pz_patch_jump(c, j_done, c->prog->code_len);
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c0));
                    c->parse_depth--; return;
                } else {
                    utility_slice_t vname;
                    if (!pz_parse_sigil_var(c, '$', &vname) ||
                        !pz_find_local(c, '$', vname.data, vname.len, &slot)) {
                        pz_error(c, "chomp() expects declared $scalar");
                        c->parse_depth--; return;
                    }
                    pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
                }
            } else {
                if (!pz_find_local(c, '$', "_", 1U, &slot)) {
                    pz_error(c, "chomp without arg requires lexical $_");
                    c->parse_depth--; return;
                }
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CHOMP, slot));
            c->parse_depth--; return;
        }
        /* Phase 4b Layer 0 intrinsics: sha256, gzip/xz/zstd, diff_unified, http_get */
        if (pz_sl_eq(name, "sha256") || pz_sl_eq(name, "gzip_enc") ||
            pz_sl_eq(name, "gzip_dec") || pz_sl_eq(name, "xz_enc") ||
            pz_sl_eq(name, "xz_dec") || pz_sl_eq(name, "zstd_enc") ||
            pz_sl_eq(name, "zstd_dec") || pz_sl_eq(name, "http_get")) {
            perlz_op_t sop = PERLZ_OP_SYS_SHA256;
            if (pz_sl_eq(name, "gzip_enc")) sop = PERLZ_OP_SYS_GZIP_ENC;
            else if (pz_sl_eq(name, "gzip_dec")) sop = PERLZ_OP_SYS_GZIP_DEC;
            else if (pz_sl_eq(name, "xz_enc")) sop = PERLZ_OP_SYS_XZ_ENC;
            else if (pz_sl_eq(name, "xz_dec")) sop = PERLZ_OP_SYS_XZ_DEC;
            else if (pz_sl_eq(name, "zstd_enc")) sop = PERLZ_OP_SYS_ZSTD_ENC;
            else if (pz_sl_eq(name, "zstd_dec")) sop = PERLZ_OP_SYS_ZSTD_DEC;
            else if (pz_sl_eq(name, "http_get")) sop = PERLZ_OP_SYS_HTTP_GET;
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after Layer 0 intrinsic");
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(sop, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "diff_unified")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after diff_unified");
            pz_parse_expr(c, 0);
            pz_expect_punct(c, ",", "expected ',' in diff_unified(old, new)");
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_SYS_DIFF, 0U));
            c->parse_depth--; return;
        }
        /* Standalone m/.../ or s/.../.../ (no LHS =~) targets lexical $_ cleanly */
        if ((pz_sl_eq(name, "m") || pz_sl_eq(name, "s")) &&
            c->cur.offset + 1U < c->lex.input.len) {
            char next_ch = c->lex.input.data[c->cur.offset + 1U];
            if (next_ch == '/' || next_ch == '|' || next_ch == '{' ||
                next_ch == '[' || next_ch == '#' || next_ch == '!' || next_ch == '~') {
                int is_subst = 0;
                utility_u32_t ridx = 0U, slot = 0U;
                size_t start_pos = c->cur.offset;
                if (!pz_find_local(c, '$', "_", 1U, &slot)) {
                    pz_error(c, "standalone m// or s/// requires lexical $_ (e.g. -n/-p or my $_)");
                    c->parse_depth--; return;
                }
                if (pz_scan_regex_after_op(c, start_pos, &is_subst, &ridx) != 0) {
                    c->parse_depth--; return;
                }
                if (is_subst) {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_REGEX_SUBST, slot));
                    (void)pz_emit(c, ridx);
                } else {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, slot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_REGEX_MATCH, ridx));
                }
                c->parse_depth--; return;
            }
        }
        /* Anonymous sub / lexical closure: sub ($x) { ... } */
        if (pz_sl_eq(name, "sub")) {
            utility_u32_t j_skip, sub_idx, pcnt = 0U, cap_cnt = 0U, k, total_s = 0U, skip_s = 0U;
            utility_u32_t cap_outer_slots[32];
            pz_local_t saved_locals[PZ_MAX_LOCALS_PER_SCOPE];
            utility_u32_t saved_lcnt;
            int saved_in_sub;
            char aname[64];

            pz_advance(c);
            j_skip = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, 0U));
            saved_lcnt = c->local_count;
            if (saved_lcnt > 0U) {
                memcpy(saved_locals, c->locals, (size_t)saved_lcnt * sizeof(pz_local_t));
            }
            c->local_count = 0U;
            saved_in_sub = c->in_sub;
            c->in_sub = 1;

            for (k = 0U; k < saved_lcnt; k++) {
                if (saved_locals[k].sigil == '$' && saved_locals[k].name != NULL) total_s++;
            }
            if (total_s > 32U) skip_s = total_s - 32U;
            for (k = 0U; k < saved_lcnt && cap_cnt < 32U; k++) {
                if (saved_locals[k].sigil == '$' && saved_locals[k].name != NULL) {
                    if (skip_s > 0U) { skip_s--; continue; }
                    (void)pz_declare_local(c, '$', saved_locals[k].name, saved_locals[k].name_len);
                    cap_outer_slots[cap_cnt++] = saved_locals[k].slot;
                }
            }
            if (c->cur.kind == UTILITY_TOK_LPAREN) {
                pz_advance(c);
                if (c->cur.kind != UTILITY_TOK_RPAREN) {
                    for (;;) {
                        utility_slice_t pname;
                        if (!pz_parse_sigil_var(c, '$', &pname)) break;
                        (void)pz_declare_local(c, '$', pname.data, pname.len);
                        pcnt++;
                        if (!pz_match_punct(c, ",")) break;
                    }
                }
                pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after anonymous sub params");
            }
            (void)snprintf(aname, sizeof(aname), "__anon_sub_%lu", (unsigned long)(c->anon_sub_seq++));
            sub_idx = pz_add_sub(c, aname, strlen(aname), c->prog->code_len, cap_cnt + pcnt);
            if (pcnt == 0U && sub_idx < c->prog->sub_len) {
                utility_u32_t aslot = pz_declare_local(c, '@', "_", 1U);
                c->prog->subs[sub_idx].has_args_arr = 1;
                c->prog->subs[sub_idx].args_arr_slot = aslot;
            }
            pz_parse_block(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_RET, 0U));
            c->prog->subs[sub_idx].local_count = c->local_count;

            pz_clear_locals(c);
            c->local_count = saved_lcnt;
            if (saved_lcnt > 0U) {
                memcpy(c->locals, saved_locals, (size_t)saved_lcnt * sizeof(pz_local_t));
            }
            c->in_sub = saved_in_sub;
            pz_patch_jump(c, j_skip, c->prog->code_len);

            for (k = 0U; k < cap_cnt; k++) {
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, cap_outer_slots[k]));
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_MAKE_CLOSURE, sub_idx));
            (void)pz_emit(c, cap_cnt);
            pz_parse_arrow_chain(c);
            c->parse_depth--; return;
        }
        /* Stage-1 eval { ... } (zero-longjmp) & gated string eval (ALLOW_IO only) */
        if (pz_sl_eq(name, "eval")) {
            pz_advance(c);
            if (c->cur.kind == UTILITY_TOK_LBRACE) {
                utility_u32_t j_try, c_one;
                j_try = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_TRY_BEGIN, 0U));
                pz_parse_block(c);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_TRY_END, 0U));
                c_one = pz_add_const_int(c, 1);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c_one));
                pz_patch_jump(c, j_try, c->prog->code_len);
                c->parse_depth--; return;
            }
            if ((c->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
                pz_error(c, "string eval is unsupported in perlz (static compilation only)");
                c->parse_depth--; return;
            }
            if (c->cur.kind == UTILITY_TOK_LPAREN) {
                pz_advance(c);
                pz_parse_expr(c, 0);
                pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after eval");
            } else {
                pz_parse_primary(c);
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_EVAL_STR, 0U));
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "tie")) {
            pz_error(c, "tie() is unsupported in perlz");
            c->parse_depth--; return;
        }
        if (pz_sl_eq(name, "bless")) {
            pz_advance(c);
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after bless");
            pz_parse_expr(c, 0);
            pz_expect_punct(c, ",", "expected ',' in bless(hash, class)");
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_BLESS, 0U));
            pz_parse_arrow_chain(c);
            c->parse_depth--; return;
        }
        /* Stage-1 built-in function library (substr, sprintf, pack/unpack, POSIX fs, etc.) */
        {
            perlz_builtin_id_t bid = PZ_BI_NONE;
            if (pz_lookup_builtin(name, &bid)) {
                utility_u32_t argc = 0U;
                pz_advance(c);
                if (c->cur.kind == UTILITY_TOK_LPAREN) {
                    pz_advance(c);
                    if (c->cur.kind != UTILITY_TOK_RPAREN) {
                        for (;;) {
                            pz_parse_expr(c, 0);
                            argc++;
                            if (!pz_match_punct(c, ",")) break;
                        }
                    }
                    pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after builtin args");
                } else if (bid != PZ_BI_GETCWD && bid != PZ_BI_CALLER) {
                    pz_parse_expr(c, 0);
                    argc = 1U;
                }
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_BUILTIN,
                                              (((utility_u32_t)bid << 8) | (argc & 0xFFU))));
                pz_parse_arrow_chain(c);
                c->parse_depth--; return;
            }
        }
        /* Qualified call (Foo::Bar::fn), Class->method(), imported alias, sub, or Tier 3 host fn */
        {
            char qname[200];
            size_t qlen;
            utility_u32_t sub_idx = 0U, argc = 0U;
            int akind = 0;
            utility_u32_t atarget = 0U;

            if (!pz_parse_qual_ident(c, qname, sizeof(qname))) { c->parse_depth--; return; }
            qlen = strlen(qname);

            /* Static class method call: ClassName->new(args...) */
            if (pz_is_two_char_op(c, '-', '>')) {
                char fq[256];
                utility_u32_t ci;
                if (c->cur.lexeme.len == 2U) pz_advance(c);
                else { pz_advance(c); pz_advance(c); }
                if (c->cur.kind != UTILITY_TOK_IDENT) {
                    pz_error(c, "expected method name after Class->");
                    c->parse_depth--; return;
                }
                (void)snprintf(fq, sizeof(fq), "%s::%.*s",
                               qname, (int)c->cur.lexeme.len, c->cur.lexeme.data);
                pz_advance(c);
                if (!pz_find_sub(c, fq, strlen(fq), &sub_idx)) {
                    /* Check single-level parent class */
                    utility_u32_t cid = pz_intern_class(c, qname, qlen);
                    utility_u32_t par = (cid > 0U && cid < c->prog->class_len)
                                            ? c->prog->classes[cid].parent_class_id : 0U;
                    int found_par = 0;
                    if (par > 0U && par < c->prog->class_len) {
                        const char *m = strrchr(fq, ':');
                        char pfq[256];
                        (void)snprintf(pfq, sizeof(pfq), "%s::%s",
                                       c->prog->classes[par].name, m ? (m + 1) : "");
                        found_par = pz_find_sub(c, pfq, strlen(pfq), &sub_idx);
                    }
                    if (!found_par) {
                        pz_error(c, "undefined class method");
                        c->parse_depth--; return;
                    }
                }
                ci = pz_add_const_str(c, qname, qlen);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
                argc = 1U;
                if (c->cur.kind == UTILITY_TOK_LPAREN) {
                    pz_advance(c);
                    if (c->cur.kind != UTILITY_TOK_RPAREN) {
                        for (;;) {
                            pz_parse_expr(c, 0);
                            argc++;
                            if (!pz_match_punct(c, ",")) break;
                        }
                    }
                    pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
                }
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CALL, sub_idx));
                (void)pz_emit(c, argc);
                pz_parse_arrow_chain(c);
                c->parse_depth--; return;
            }

            /* Check compile-time `use constant` alias (zero parens!) */
            if (pz_find_alias(c, c->cur_pkg, qname, qlen, &akind, &atarget) && akind == 2) {
                if (c->cur.kind == UTILITY_TOK_LPAREN) {
                    pz_advance(c);
                    pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
                }
                {
                    perlz_val_tag_t ck = (perlz_val_tag_t)c->prog->consts[atarget].kind;
                    if (ck == PERLZ_VAL_INT) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, atarget));
                    else if (ck == PERLZ_VAL_FLOAT) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_FLOAT, atarget));
                    else (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, atarget));
                }
                c->parse_depth--; return;
            }

            /* Perl fat-comma auto-quoting: `bareword => value` */
            if (pz_is_two_char_op(c, '=', '>')) {
                utility_u32_t ci = pz_add_const_str(c, qname, qlen);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
                c->parse_depth--; return;
            }

            if (c->cur.kind != UTILITY_TOK_LPAREN) {
                pz_error(c, "unexpected bare identifier");
                c->parse_depth--; return;
            }
            pz_advance(c);
            if (c->cur.kind != UTILITY_TOK_RPAREN) {
                for (;;) {
                    pz_parse_expr(c, 0);
                    argc++;
                    if (!pz_match_punct(c, ",")) break;
                }
            }
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");

            /* 1. Imported alias (sub or Layer 0 virtual intrinsic) */
            if (pz_find_alias(c, c->cur_pkg, qname, qlen, &akind, &atarget)) {
                if (akind == 0) {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CALL, atarget));
                    (void)pz_emit(c, argc);
                } else if (akind == 1) {
                    (void)pz_emit(c, PERLZ_ENC_OP((perlz_op_t)atarget, 0U));
                }
                pz_parse_arrow_chain(c);
                c->parse_depth--; return;
            }
            /* 2. Exact qualified sub OR cur_pkg::qname */
            if (pz_find_sub(c, qname, qlen, &sub_idx)) {
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CALL, sub_idx));
                (void)pz_emit(c, argc);
                pz_parse_arrow_chain(c);
                c->parse_depth--; return;
            }
            {
                char fq[256];
                (void)snprintf(fq, sizeof(fq), "%s::%s", c->cur_pkg, qname);
                if (pz_find_sub(c, fq, strlen(fq), &sub_idx)) {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CALL, sub_idx));
                    (void)pz_emit(c, argc);
                    pz_parse_arrow_chain(c);
                    c->parse_depth--; return;
                }
            }
            /* 3. Tier 3 registered host function */
            {
                utility_u32_t hidx = pz_intern_host_slot(c, qname, qlen);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CALL_HOST, hidx));
                (void)pz_emit(c, argc);
            }
            pz_parse_arrow_chain(c);
            c->parse_depth--; return;
        }
    }

    pz_error(c, "unexpected token in expression");
    c->parse_depth--;
}

static int pz_is_three_char_op(const pz_compiler_t *c, char a, char b, char d) {
    if (c->cur.offset + 3U > c->lex.input.len) return 0;
    return c->lex.input.data[c->cur.offset] == a &&
           c->lex.input.data[c->cur.offset + 1U] == b &&
           c->lex.input.data[c->cur.offset + 2U] == d;
}

static void pz_consume_chars(pz_compiler_t *c, size_t nbytes) {
    size_t target = c->cur.offset + nbytes;
    while (!c->had_err && c->cur.kind != UTILITY_TOK_EOF && c->cur.offset < target) {
        pz_advance(c);
    }
}

static int pz_binop_prec(const pz_compiler_t *c, perlz_op_t *out_op, int *out_logic, size_t *out_consume) {
    *out_logic = 0;
    *out_consume = 0U;
    if (pz_is_kw(c, "or"))  { *out_logic = 1; return 0; }
    if (pz_is_kw(c, "and")) { *out_logic = 2; return 0; }
    if (pz_is_punct(c, "?")) { *out_logic = 6; return 1; }
    if (pz_is_two_char_op(c, '.', '.')) { *out_op = PERLZ_OP_RANGE; *out_consume = 2U; return 2; }
    if (pz_is_punct(c, "||")) { *out_logic = 1; return 2; }
    if (pz_is_two_char_op(c, '/', '/')) { *out_logic = 5; *out_consume = 2U; return 2; }
    if (pz_is_punct(c, "&&")) { *out_logic = 2; return 3; }
    if (pz_is_punct(c, "|"))  { *out_op = PERLZ_OP_BIT_OR;  return 4; }
    if (pz_is_punct(c, "^"))  { *out_op = PERLZ_OP_BIT_XOR; return 4; }
    if (pz_is_punct(c, "&"))  { *out_op = PERLZ_OP_BIT_AND; return 5; }
    if (pz_is_three_char_op(c, '<', '=', '>')) { *out_op = PERLZ_OP_CMP_NUM; *out_consume = 3U; return 6; }
    if (pz_is_punct(c, "==")) { *out_op = PERLZ_OP_EQ_NUM;  return 6; }
    if (pz_is_punct(c, "!=")) { *out_op = PERLZ_OP_NE_NUM;  return 6; }
    if (pz_is_punct(c, "<=")) { *out_op = PERLZ_OP_LE_NUM;  return 6; }
    if (pz_is_punct(c, ">=")) { *out_op = PERLZ_OP_GE_NUM;  return 6; }
    if (pz_is_two_char_op(c, '<', '<')) { *out_op = PERLZ_OP_SHL; *out_consume = 2U; return 7; }
    if (pz_is_two_char_op(c, '>', '>')) { *out_op = PERLZ_OP_SHR; *out_consume = 2U; return 7; }
    if (pz_is_punct(c, "<"))  { *out_op = PERLZ_OP_LT_NUM;  return 6; }
    if (pz_is_punct(c, ">"))  { *out_op = PERLZ_OP_GT_NUM;  return 6; }
    if (pz_is_kw(c, "eq"))    { *out_op = PERLZ_OP_EQ_STR;  return 6; }
    if (pz_is_kw(c, "ne"))    { *out_op = PERLZ_OP_NE_STR;  return 6; }
    if (pz_is_kw(c, "lt"))    { *out_op = PERLZ_OP_LT_STR;  return 6; }
    if (pz_is_kw(c, "gt"))    { *out_op = PERLZ_OP_GT_STR;  return 6; }
    if (pz_is_kw(c, "le"))    { *out_op = PERLZ_OP_LE_STR;  return 6; }
    if (pz_is_kw(c, "ge"))    { *out_op = PERLZ_OP_GE_STR;  return 6; }
    if (pz_is_kw(c, "cmp"))   { *out_op = PERLZ_OP_CMP_STR; return 6; }
    if (pz_is_punct(c, "+"))  { *out_op = PERLZ_OP_ADD;     return 8; }
    if (pz_is_punct(c, "-"))  { *out_op = PERLZ_OP_SUB;     return 8; }
    if (pz_is_punct(c, "."))  { *out_op = PERLZ_OP_STR_CAT; return 8; }
    if (pz_is_punct(c, "*"))  { *out_op = PERLZ_OP_MUL;     return 9; }
    if (pz_is_punct(c, "/"))  { *out_op = PERLZ_OP_DIV;     return 9; }
    if (pz_is_punct(c, "%"))  { *out_op = PERLZ_OP_MOD;     return 9; }
    if (pz_is_kw(c, "x"))     { *out_op = PERLZ_OP_STR_REP; return 9; }
    if (pz_is_two_char_op(c, '=', '~')) { *out_logic = 3; return 10; }
    if (pz_is_two_char_op(c, '!', '~')) { *out_logic = 4; return 10; }
    return -1;
}

static void pz_parse_expr(pz_compiler_t *c, int min_prec) {
    pz_parse_primary(c);
    while (!c->had_err) {
        perlz_op_t op = PERLZ_OP_HALT;
        int logic = 0;
        size_t cbytes = 0U;
        int prec = pz_binop_prec(c, &op, &logic, &cbytes);
        if (prec < min_prec) break;

        if (logic == 3 || logic == 4) {
            int is_subst = 0;
            utility_u32_t ridx = 0U;
            size_t after_op = c->cur.offset + 2U;
            if (pz_scan_regex_after_op(c, after_op, &is_subst, &ridx) != 0) return;
            if (is_subst) { pz_error(c, "s/// requires a scalar lvalue on the left of =~"); return; }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_REGEX_MATCH, ridx));
            if (logic == 4) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_NOT, 0U));
            continue;
        }
        if (cbytes > 0U) pz_consume_chars(c, cbytes);
        else pz_advance(c);

        if (logic == 1) {
            utility_u32_t j_end;
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_DUP, 0U));
            j_end = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_TRUE, 0U));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
            pz_parse_expr(c, prec + 1);
            pz_patch_jump(c, j_end, c->prog->code_len);
        } else if (logic == 2) {
            utility_u32_t j_end;
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_DUP, 0U));
            j_end = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
            pz_parse_expr(c, prec + 1);
            pz_patch_jump(c, j_end, c->prog->code_len);
        } else if (logic == 5) {
            utility_u32_t j_end;
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_DUP, 0U));
            j_end = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_DEFINED, 0U));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
            pz_parse_expr(c, prec + 1);
            pz_patch_jump(c, j_end, c->prog->code_len);
        } else if (logic == 6) {
            utility_u32_t j_false, j_end;
            j_false = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
            pz_parse_expr(c, 0);
            pz_expect_punct(c, ":", "expected ':' in ternary '?:' expression");
            j_end = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, 0U));
            pz_patch_jump(c, j_false, c->prog->code_len);
            pz_parse_expr(c, prec);
            pz_patch_jump(c, j_end, c->prog->code_len);
        } else {
            pz_parse_expr(c, prec + 1);
            (void)pz_emit(c, PERLZ_ENC_OP(op, 0U));
        }
    }
}

/* --- Statement Parser --- */
static void pz_parse_block(pz_compiler_t *c) {
    utility_u32_t saved_d = c->block_depth;
    utility_u32_t k, lcnt = 0U;
    if (c->block_depth < 64U) {
        c->block_local_our_cnt[c->block_depth] = 0U;
        c->block_depth++;
    }
    pz_expect_kind(c, UTILITY_TOK_LBRACE, "expected '{'");
    while (!c->had_err && c->cur.kind != UTILITY_TOK_RBRACE && c->cur.kind != UTILITY_TOK_EOF) {
        pz_parse_stmt(c);
    }
    pz_expect_kind(c, UTILITY_TOK_RBRACE, "expected '}'");
    if (c->block_depth > saved_d) {
        lcnt = c->block_local_our_cnt[saved_d];
        c->block_depth = saved_d;
    }
    for (k = 0U; k < lcnt; k++) {
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOCAL_OUR_POP, 0U));
    }
}

static void pz_parse_if_chain(pz_compiler_t *c, int invert_cond) {
    utility_u32_t j_false, j_end;
    pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after if/unless");
    pz_parse_expr(c, 0);
    pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
    if (invert_cond) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_NOT, 0U));
    j_false = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
    pz_parse_block(c);

    if (pz_is_kw(c, "elsif")) {
        j_end = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, 0U));
        pz_patch_jump(c, j_false, c->prog->code_len);
        pz_advance(c);
        pz_parse_if_chain(c, 0);
        pz_patch_jump(c, j_end, c->prog->code_len);
    } else if (pz_is_kw(c, "else")) {
        j_end = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, 0U));
        pz_patch_jump(c, j_false, c->prog->code_len);
        pz_advance(c);
        pz_parse_block(c);
        pz_patch_jump(c, j_end, c->prog->code_len);
    } else {
        pz_patch_jump(c, j_false, c->prog->code_len);
    }
}

static pz_loop_t *pz_find_loop(pz_compiler_t *c, const char *label) {
    utility_u32_t k;
    if (c->loop_depth == 0U) return NULL;
    if (!label || label[0] == '\0') return &c->loops[c->loop_depth - 1U];
    for (k = c->loop_depth; k > 0U; k--) {
        if (strcmp(c->loops[k - 1U].label, label) == 0) return &c->loops[k - 1U];
    }
    return NULL;
}

static void pz_attach_pending_label(pz_compiler_t *c, pz_loop_t *lp) {
    if (c->pending_label[0] != '\0') {
        (void)snprintf(lp->label, sizeof(lp->label), "%s", c->pending_label);
        c->pending_label[0] = '\0';
    }
}

static void pz_finish_simple_stmt(pz_compiler_t *c, utility_u32_t body_start, const char *semi_err) {
    if (c->had_err) return;
    if (pz_is_kw(c, "if") || pz_is_kw(c, "unless")) {
        int invert = pz_is_kw(c, "unless");
        utility_u32_t body_end = c->prog->code_len;
        utility_u32_t body_len = (body_end >= body_start) ? (body_end - body_start) : 0U;
        utility_u32_t stack_buf[256];
        utility_u32_t *saved = stack_buf;
        utility_u32_t j_skip;
        utility_u32_t new_body_start;
        utility_u32_t shift;
        utility_u32_t i;

        if (body_len > 256U) {
            saved = (utility_u32_t *)malloc((size_t)body_len * sizeof(utility_u32_t));
            if (saved == NULL) {
                pz_error(c, "out of memory wrapping statement modifier");
                return;
            }
        }
        if (body_len > 0U) {
            memcpy(saved, c->prog->code + body_start, (size_t)body_len * sizeof(utility_u32_t));
        }

        /* Rewind so condition is evaluated STRICTLY BEFORE statement body */
        c->prog->code_len = body_start;
        pz_advance(c);
        pz_parse_expr(c, 0);
        if (invert) {
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_NOT, 0U));
        }
        j_skip = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));

        new_body_start = c->prog->code_len;
        shift = new_body_start - body_start;

        i = 0U;
        while (i < body_len) {
            utility_u32_t ins = saved[i];
            perlz_op_t op = PERLZ_DEC_OP(ins);
            utility_u32_t arg = PERLZ_DEC_ARG(ins);
            utility_u32_t extra = 0U;

            if (op == PERLZ_OP_JMP || op == PERLZ_OP_JMP_FALSE ||
                op == PERLZ_OP_JMP_TRUE || op == PERLZ_OP_JMP_DEFINED ||
                op == PERLZ_OP_TRY_BEGIN) {
                if (arg >= body_start && arg <= body_end) {
                    ins = PERLZ_ENC_OP(op, arg + shift);
                }
            } else if (op == PERLZ_OP_CALL || op == PERLZ_OP_REGEX_SUBST ||
                       op == PERLZ_OP_SPAWN || op == PERLZ_OP_CALL_HOST ||
                       op == PERLZ_OP_CALL_METHOD || op == PERLZ_OP_MAKE_CLOSURE ||
                       op == PERLZ_OP_HASH_SET_PATH || op == PERLZ_OP_ARR_SLICE ||
                       op == PERLZ_OP_HASH_SLICE) {
                extra = 1U;
            } else if (op == PERLZ_OP_SUPER_CALL) {
                extra = 2U;
            }

            (void)pz_emit(c, ins);
            i++;
            while (extra > 0U && i < body_len) {
                (void)pz_emit(c, saved[i]);
                i++;
                extra--;
            }
        }

        pz_patch_jump(c, j_skip, c->prog->code_len);
        if (saved != stack_buf) {
            free(saved);
        }
    }

    if (c->cur.kind != UTILITY_TOK_RBRACE && c->cur.kind != UTILITY_TOK_EOF) {
        pz_expect_punct(c, ";", semi_err ? semi_err : "expected ';'");
    }
}

static void pz_parse_stmt(pz_compiler_t *c) {
    utility_u32_t stmt_start;
    if (c->had_err) return;
    stmt_start = c->prog->code_len;
    if (pz_match_punct(c, ";")) return;
    if (c->cur.kind == UTILITY_TOK_LBRACE) {
        pz_parse_block(c);
        return;
    }

    /* Parenthesized list assignment statement: ($a, $b) = ($b, $a); */
    if (c->cur.kind == UTILITY_TOK_LPAREN) {
        size_t save_pos  = c->cur.offset;
        size_t save_line = c->cur.line;
        size_t save_col  = c->cur.col;
        utility_u32_t lhs_slots[32];
        int lhs_is_our[32];
        utility_u32_t lcnt = 0U, k;
        int is_list_assign = 1;

        pz_advance(c);
        while (!c->had_err && c->cur.kind != UTILITY_TOK_RPAREN && c->cur.kind != UTILITY_TOK_EOF) {
            utility_slice_t vname;
            utility_u32_t slot = 0U;
            if (!pz_is_punct(c, "$")) { is_list_assign = 0; break; }
            pz_advance(c);
            if (c->cur.kind != UTILITY_TOK_IDENT) { is_list_assign = 0; break; }
            vname = c->cur.lexeme;
            pz_advance(c);
            if (lcnt < 32U) {
                if (pz_find_local(c, '$', vname.data, vname.len, &slot)) {
                    lhs_slots[lcnt] = slot;
                    lhs_is_our[lcnt] = 0;
                } else if (pz_find_our(c, c->cur_pkg, vname.data, vname.len, &slot)) {
                    lhs_slots[lcnt] = slot;
                    lhs_is_our[lcnt] = 1;
                } else {
                    is_list_assign = 0; break;
                }
                lcnt++;
            }
            if (!pz_match_punct(c, ",")) break;
        }
        if (is_list_assign && lcnt > 0U && c->cur.kind == UTILITY_TOK_RPAREN) {
            pz_advance(c);
            if (pz_match_punct(c, "=")) {
                utility_u32_t ecnt = 0U;
                pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' on RHS of list assignment");
                if (c->cur.kind != UTILITY_TOK_RPAREN) {
                    for (;;) {
                        pz_parse_expr(c, 0);
                        ecnt++;
                        if (!pz_match_punct(c, ",")) break;
                        if (c->cur.kind == UTILITY_TOK_RPAREN) break;
                    }
                }
                pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after list assignment RHS");
                while (ecnt > lcnt) {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
                    ecnt--;
                }
                for (k = ecnt; k < lcnt; k++) {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
                }
                for (k = lcnt; k > 0U; k--) {
                    utility_u32_t idx = k - 1U;
                    (void)pz_emit(c, PERLZ_ENC_OP(lhs_is_our[idx] ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL,
                                                  lhs_slots[idx]));
                }
                pz_finish_simple_stmt(c, stmt_start, "expected ';' after list assignment");
                return;
            }
        }
        c->lex.pos = save_pos;
        c->lex.line = save_line;
        c->lex.col = save_col;
        c->lex.has_peek = 0;
        pz_advance(c);
    }

    /* Labeled loop prefix: LABEL: while/until/for/foreach */
    if (c->cur.kind == UTILITY_TOK_IDENT &&
        c->cur.offset + c->cur.lexeme.len < c->lex.input.len &&
        c->lex.input.data[c->cur.offset + c->cur.lexeme.len] == ':' &&
        (c->cur.offset + c->cur.lexeme.len + 1U >= c->lex.input.len ||
         c->lex.input.data[c->cur.offset + c->cur.lexeme.len + 1U] != ':')) {
        size_t ll = (c->cur.lexeme.len < sizeof(c->pending_label) - 1U)
                        ? c->cur.lexeme.len : (sizeof(c->pending_label) - 1U);
        memcpy(c->pending_label, c->cur.lexeme.data, ll);
        c->pending_label[ll] = '\0';
        pz_advance(c);
        pz_expect_punct(c, ":", "expected ':' after loop label");
        pz_parse_stmt(c);
        return;
    }

    /* Phase 4c: Hard fail-closed on arbitrary BEGIN blocks */
    if (pz_is_kw(c, "BEGIN")) {
        pz_error(c, "arbitrary BEGIN blocks are unsupported in perlz");
        return;
    }

    /* Stage-1 require Mod::Name; or require $expr; */
    if (pz_is_kw(c, "require")) {
        pz_advance(c);
        if (c->cur.kind == UTILITY_TOK_IDENT) {
            char mod[128];
            if (!pz_parse_qual_ident(c, mod, sizeof(mod))) {
                pz_error(c, "expected module name after require");
                return;
            }
            pz_expect_punct(c, ";", "expected ';' after require");
            pz_load_pm_module(c, mod, NULL, 0U);
            return;
        }
        pz_parse_expr(c, 0);
        pz_expect_punct(c, ";", "expected ';' after require");
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_REQUIRE_RT, 0U));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
        return;
    }

    /* Stage-1 local $our_var = expr; (dynamically scoped, unwound on block exit/die) */
    if (pz_is_kw(c, "local")) {
        utility_slice_t vname;
        utility_u32_t oslot = 0U;
        pz_advance(c);
        if (!pz_parse_sigil_var(c, '$', &vname)) return;
        if (!pz_find_our(c, c->cur_pkg, vname.data, vname.len, &oslot)) {
            pz_error(c, "local expects a declared package 'our' variable");
            return;
        }
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOCAL_OUR_SAVE, oslot));
        if (c->block_depth > 0U && c->block_depth <= 64U) {
            c->block_local_our_cnt[c->block_depth - 1U]++;
        }
        if (pz_match_punct(c, "=")) {
            pz_parse_expr(c, 0);
        } else {
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
        }
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_OUR, oslot));
        pz_expect_punct(c, ";", "expected ';' after local declaration");
        return;
    }

    /* Stage-1 die [expr] [if/unless cond]; */
    if (pz_is_kw(c, "die")) {
        int has_mod = 0, invert = 0;
        utility_u32_t j_skip = 0U, ci;
        pz_advance(c);
        if (!pz_is_punct(c, ";") && !pz_is_kw(c, "if") && !pz_is_kw(c, "unless")) {
            pz_parse_expr(c, 0);
        } else {
            ci = pz_add_const_str(c, "Died\n", 5U);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
        }
        if (pz_is_kw(c, "if") || pz_is_kw(c, "unless")) {
            has_mod = 1;
            invert = pz_is_kw(c, "unless");
            pz_advance(c);
            pz_parse_expr(c, 0);
            if (invert) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_NOT, 0U));
            j_skip = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
        }
        pz_expect_punct(c, ";", "expected ';' after die");
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_DIE, 0U));
        if (has_mod) {
            pz_patch_jump(c, j_skip, c->prog->code_len);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
        }
        return;
    }

    /* Stage-1 exit [code] [if/unless cond]; */
    if (pz_is_kw(c, "exit")) {
        int has_mod = 0, invert = 0;
        utility_u32_t j_skip = 0U, ci;
        pz_advance(c);
        if (!pz_is_punct(c, ";") && !pz_is_kw(c, "if") && !pz_is_kw(c, "unless")) {
            pz_parse_expr(c, 0);
        } else {
            ci = pz_add_const_int(c, 0);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, ci));
        }
        if (pz_is_kw(c, "if") || pz_is_kw(c, "unless")) {
            has_mod = 1;
            invert = pz_is_kw(c, "unless");
            pz_advance(c);
            pz_parse_expr(c, 0);
            if (invert) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_NOT, 0U));
            j_skip = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
        }
        pz_expect_punct(c, ";", "expected ';' after exit");
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_EXIT, 0U));
        if (has_mod) {
            pz_patch_jump(c, j_skip, c->prog->code_len);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
        }
        return;
    }

    /* Stage-1 eval { ... }; statement form */
    if (pz_is_kw(c, "eval")) {
        pz_parse_primary(c);
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
        (void)pz_match_punct(c, ";");
        return;
    }

    /* Phase 4c: `package Foo::Bar;` */
    if (pz_is_kw(c, "package")) {
        char pkg[128];
        pz_advance(c);
        if (!pz_parse_qual_ident(c, pkg, sizeof(pkg))) {
            pz_error(c, "expected package name after 'package'");
            return;
        }
        (void)snprintf(c->cur_pkg, sizeof(c->cur_pkg), "%s", pkg);
        (void)pz_intern_class(c, pkg, strlen(pkg));
        pz_expect_punct(c, ";", "expected ';' after package declaration");
        return;
    }

    /* Phase 4c: `use ...;` (pragmas, constant, parent, Exporter, virtual Layer 0, .pm linker) */
    if (pz_is_kw(c, "use")) {
        char mod[128];
        char req_words[32][64];
        utility_u32_t req_cnt = 0U;
        pz_advance(c);

        /* Zero-cost version pragma: `use v5.36;` or `use 5.036;` */
        if (c->cur.kind == UTILITY_TOK_NUMBER ||
            (c->cur.kind == UTILITY_TOK_IDENT && c->cur.lexeme.len >= 2U &&
             c->cur.lexeme.data[0] == 'v' && pz_p_is_digit((unsigned char)c->cur.lexeme.data[1]))) {
            while (!c->had_err && !pz_is_punct(c, ";") && c->cur.kind != UTILITY_TOK_EOF) {
                pz_advance(c);
            }
            pz_expect_punct(c, ";", "expected ';' after version pragma");
            return;
        }

        if (!pz_parse_qual_ident(c, mod, sizeof(mod))) {
            pz_error(c, "expected module name after 'use'");
            return;
        }

        /* Hard fail-closed on legacy Perl 5 XSLoader; DynaLoader resolves via @INC only in Stage-2 */
        if (strcmp(mod, "XSLoader") == 0) {
            pz_error(c, "binary XS modules (XSLoader) are permanently unsupported in perlz");
            return;
        }

        /* Zero-cost compile-time pragmas */
        if (strcmp(mod, "strict") == 0 || strcmp(mod, "warnings") == 0 ||
            strcmp(mod, "utf8") == 0) {
            while (!c->had_err && !pz_is_punct(c, ";") && c->cur.kind != UTILITY_TOK_EOF) {
                pz_advance(c);
            }
            pz_expect_punct(c, ";", "expected ';' after pragma");
            return;
        }

        /* Static `use Exporter 'import';` */
        if (strcmp(mod, "Exporter") == 0) {
            while (!c->had_err && !pz_is_punct(c, ";") && c->cur.kind != UTILITY_TOK_EOF) {
                pz_advance(c);
            }
            pz_expect_punct(c, ";", "expected ';' after use Exporter");
            return;
        }

        /* Static `use constant NAME => literal;` */
        if (strcmp(mod, "constant") == 0) {
            char cname[64];
            utility_u32_t ci = 0U;
            if (c->cur.kind != UTILITY_TOK_IDENT || c->cur.lexeme.len >= sizeof(cname)) {
                pz_error(c, "expected constant name after 'use constant'");
                return;
            }
            memcpy(cname, c->cur.lexeme.data, c->cur.lexeme.len);
            cname[c->cur.lexeme.len] = '\0';
            pz_advance(c);
            if (pz_is_two_char_op(c, '=', '>')) {
                if (c->cur.lexeme.len == 2U) pz_advance(c);
                else { pz_advance(c); pz_advance(c); }
            } else {
                pz_expect_punct(c, ",", "expected '=>' after constant name");
            }
            if (c->cur.kind == UTILITY_TOK_NUMBER) {
                int is_fl = (memchr(c->cur.lexeme.data, '.', c->cur.lexeme.len) != NULL);
                if (is_fl) ci = pz_add_const_float(c, strtod(c->cur.lexeme.data, NULL));
                else ci = pz_add_const_int(c, (utility_i64_t)strtol(c->cur.lexeme.data, NULL, 10));
                pz_advance(c);
            } else if (c->cur.kind == UTILITY_TOK_STRING || c->cur.kind == UTILITY_TOK_CHAR) {
                ci = pz_add_const_str(c, c->cur.payload.data, c->cur.payload.len);
                pz_advance(c);
            } else {
                pz_error(c, "use constant expects a numeric or string literal");
                return;
            }
            pz_add_alias(c, c->cur_pkg, cname, 2, ci);
            pz_expect_punct(c, ";", "expected ';' after use constant");
            return;
        }

        /* Static single-level inheritance: `use parent 'Base';` or `use parent qw(Base);` */
        if (strcmp(mod, "parent") == 0) {
            char pbase[128];
            pbase[0] = '\0';
            if (pz_is_kw(c, "qw")) {
                if (pz_parse_qw_list(c, req_words, &req_cnt) && req_cnt > 0U) {
                    (void)snprintf(pbase, sizeof(pbase), "%s", req_words[0]);
                }
            } else if (c->cur.kind == UTILITY_TOK_CHAR || c->cur.kind == UTILITY_TOK_STRING) {
                size_t pl = (c->cur.payload.len < sizeof(pbase) - 1U) ? c->cur.payload.len : (sizeof(pbase) - 1U);
                memcpy(pbase, c->cur.payload.data, pl);
                pbase[pl] = '\0';
                pz_advance(c);
            }
            if (pbase[0] != '\0') {
                utility_u32_t cid = pz_intern_class(c, c->cur_pkg, strlen(c->cur_pkg));
                utility_u32_t pid = pz_intern_class(c, pbase, strlen(pbase));
                if (cid > 0U && cid < c->prog->class_len) {
                    c->prog->classes[cid].parent_class_id = pid;
                }
            }
            pz_expect_punct(c, ";", "expected ';' after use parent");
            return;
        }

        /* Optional import list: qw(a b c) or ('a', 'b') */
        if (pz_is_kw(c, "qw")) {
            (void)pz_parse_qw_list(c, req_words, &req_cnt);
        } else if (c->cur.kind == UTILITY_TOK_LPAREN) {
            pz_advance(c);
            while (!c->had_err && c->cur.kind != UTILITY_TOK_RPAREN && c->cur.kind != UTILITY_TOK_EOF) {
                if ((c->cur.kind == UTILITY_TOK_CHAR || c->cur.kind == UTILITY_TOK_STRING) &&
                    req_cnt < 32U && c->cur.payload.len < 64U) {
                    memcpy(req_words[req_cnt], c->cur.payload.data, c->cur.payload.len);
                    req_words[req_cnt][c->cur.payload.len] = '\0';
                    req_cnt++;
                }
                pz_advance(c);
                (void)pz_match_punct(c, ",");
            }
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after import list");
        }
        pz_expect_punct(c, ";", "expected ';' after use statement");

        /* 1. Try built-in Layer 0 virtual core module BEFORE touching disk! */
        if (pz_try_virtual_module(c, mod, req_words, req_cnt)) return;

        /* 2. Compile-time Pure-Perl .pm static linking */
        pz_load_pm_module(c, mod, req_words, req_cnt);
        return;
    }

    /* Phase 4c: `our $var = ...;` and static `our @EXPORT / @EXPORT_OK / @ISA = qw(...);` */
    if (pz_is_kw(c, "our")) {
        pz_advance(c);
        if (pz_is_punct(c, "@")) {
            utility_slice_t aname;
            char words[32][64];
            utility_u32_t wcnt = 0U, k;
            if (!pz_parse_sigil_var(c, '@', &aname)) return;
            pz_expect_punct(c, "=", "expected '=' after our @EXPORT/@EXPORT_OK/@ISA");
            if (pz_is_kw(c, "qw")) {
                (void)pz_parse_qw_list(c, words, &wcnt);
            } else if (c->cur.kind == UTILITY_TOK_LPAREN) {
                pz_advance(c);
                while (!c->had_err && c->cur.kind != UTILITY_TOK_RPAREN && c->cur.kind != UTILITY_TOK_EOF) {
                    if ((c->cur.kind == UTILITY_TOK_CHAR || c->cur.kind == UTILITY_TOK_STRING) &&
                        wcnt < 32U && c->cur.payload.len < 64U) {
                        memcpy(words[wcnt], c->cur.payload.data, c->cur.payload.len);
                        words[wcnt][c->cur.payload.len] = '\0';
                        wcnt++;
                    }
                    pz_advance(c);
                    (void)pz_match_punct(c, ",");
                }
                pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
            }
            pz_expect_punct(c, ";", "expected ';' after our @array");
            if (pz_sl_eq(aname, "EXPORT")) {
                for (k = 0U; k < wcnt; k++) pz_add_export(c, c->cur_pkg, words[k], 1);
            } else if (pz_sl_eq(aname, "EXPORT_OK")) {
                for (k = 0U; k < wcnt; k++) pz_add_export(c, c->cur_pkg, words[k], 0);
            } else if (pz_sl_eq(aname, "ISA") && wcnt > 0U) {
                utility_u32_t cid = pz_intern_class(c, c->cur_pkg, strlen(c->cur_pkg));
                utility_u32_t pid = pz_intern_class(c, words[0], strlen(words[0]));
                if (cid > 0U && cid < c->prog->class_len) {
                    c->prog->classes[cid].parent_class_id = pid;
                }
            }
            return;
        }
        {
            utility_slice_t vname;
            utility_u32_t oslot;
            if (!pz_parse_sigil_var(c, '$', &vname)) return;
            oslot = pz_declare_our(c, c->cur_pkg, vname.data, vname.len);
            if (pz_match_punct(c, "=")) {
                pz_parse_expr(c, 0);
            } else {
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_OUR, oslot));
            pz_expect_punct(c, ";", "expected ';' after our declaration");
            return;
        }
    }

    if (pz_is_kw(c, "my")) {
        pz_advance(c);
        /* Parenthesized list declaration: my ($a, $b, ...) = ...; */
        if (c->cur.kind == UTILITY_TOK_LPAREN) {
            char decl_sigils[32];
            utility_u32_t decl_slots[32];
            int decl_is_our[32];
            utility_u32_t dcnt = 0U;
            utility_u32_t k;

            pz_advance(c);
            while (!c->had_err && c->cur.kind != UTILITY_TOK_RPAREN && c->cur.kind != UTILITY_TOK_EOF) {
                char sg = '$';
                utility_slice_t vname;
                if (pz_is_punct(c, "@")) sg = '@';
                else if (pz_is_punct(c, "%")) sg = '%';
                else if (pz_is_punct(c, "$")) sg = '$';
                else {
                    pz_error(c, "expected '$', '@', or '%' variable in my (...) list");
                    return;
                }
                if (!pz_parse_sigil_var(c, sg, &vname)) return;
                if (dcnt < 32U) {
                    decl_sigils[dcnt] = sg;
                    decl_slots[dcnt] = pz_declare_local(c, sg, vname.data, vname.len);
                    decl_is_our[dcnt] = 0;
                    dcnt++;
                }
                if (!pz_match_punct(c, ",")) break;
            }
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after my (...) list");
            if (pz_match_punct(c, "=")) {
                if (pz_is_punct(c, "@")) {
                    utility_slice_t aname;
                    utility_u32_t aslot = 0U;
                    int is_argv = 0;
                    int is_inc = 0;
                    if (!pz_parse_sigil_var(c, '@', &aname)) return;
                    if (pz_sl_eq(aname, "ARGV")) is_argv = 1;
                    else if (pz_sl_eq(aname, "INC")) is_inc = 1;
                    else if (!pz_find_local(c, '@', aname.data, aname.len, &aslot)) {
                        pz_error(c, "undeclared @array on right-hand side of my (...) =");
                        return;
                    }
                    for (k = 0U; k < dcnt; k++) {
                        if (decl_sigils[k] == '@') {
                            if (k == 0U) {
                                if (is_argv) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_ARGV, 0U));
                                else if (is_inc) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_INC, 0U));
                                else (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, aslot));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, decl_slots[k]));
                            } else {
                                /* Tail slice @rest = @src[k .. $#src] */
                                utility_u32_t idx_s, c_k, c_1, loop_pc, j_done;
                                char tb[32];
                                (void)snprintf(tb, sizeof(tb), "__rest_i_%lu", (unsigned long)c->prog->code_len);
                                idx_s = pz_declare_local(c, '$', tb, strlen(tb));
                                c_k = pz_add_const_int(c, (utility_i64_t)k);
                                c_1 = pz_add_const_int(c, 1);
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_NEW, 0U));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, decl_slots[k]));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c_k));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, idx_s));
                                loop_pc = c->prog->code_len;
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_s));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_LEN, aslot));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LT_NUM, 0U));
                                j_done = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_s));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET, aslot));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_PUSH, decl_slots[k]));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_s));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c_1));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ADD, 0U));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, idx_s));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, loop_pc));
                                pz_patch_jump(c, j_done, c->prog->code_len);
                            }
                        } else {
                            utility_u32_t ci = pz_add_const_int(c, (utility_i64_t)k);
                            if (is_argv) {
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_ARGV, 0U));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, ci));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET_TOP, 0U));
                            } else if (is_inc) {
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_INC, 0U));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, ci));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET_TOP, 0U));
                            } else {
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, ci));
                                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET, aslot));
                            }
                            (void)pz_emit(c, PERLZ_ENC_OP(decl_is_our[k] ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL,
                                                          decl_slots[k]));
                        }
                    }
                } else if (c->cur.kind == UTILITY_TOK_LPAREN) {
                    utility_u32_t ecnt = 0U;
                    pz_advance(c);
                    if (c->cur.kind != UTILITY_TOK_RPAREN) {
                        for (;;) {
                            pz_parse_expr(c, 0);
                            ecnt++;
                            if (!pz_match_punct(c, ",")) break;
                            if (c->cur.kind == UTILITY_TOK_RPAREN) break;
                        }
                    }
                    pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after list initializer");
                    while (ecnt > dcnt) {
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
                        ecnt--;
                    }
                    for (k = ecnt; k < dcnt; k++) {
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
                    }
                    for (k = dcnt; k > 0U; k--) {
                        utility_u32_t idx = k - 1U;
                        (void)pz_emit(c, PERLZ_ENC_OP(decl_is_our[idx] ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL,
                                                      decl_slots[idx]));
                    }
                } else {
                    pz_parse_expr(c, 0);
                    if (dcnt > 0U) {
                        utility_u32_t tmp_s;
                        char tb[32];
                        (void)snprintf(tb, sizeof(tb), "__mret_%lu", (unsigned long)c->prog->code_len);
                        tmp_s = pz_declare_local(c, '@', tb, strlen(tb));
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, tmp_s));
                        for (k = 0U; k < dcnt; k++) {
                            utility_u32_t ci = pz_add_const_int(c, (utility_i64_t)k);
                            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, ci));
                            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET, tmp_s));
                            (void)pz_emit(c, PERLZ_ENC_OP(decl_is_our[k] ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL,
                                                          decl_slots[k]));
                        }
                    } else {
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
                    }
                }
            } else {
                for (k = 0U; k < dcnt; k++) {
                    if (decl_sigils[k] == '@') (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_NEW, 0U));
                    else if (decl_sigils[k] == '%') (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_NEW, 0U));
                    else (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
                    (void)pz_emit(c, PERLZ_ENC_OP(decl_is_our[k] ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL,
                                                  decl_slots[k]));
                }
            }
            pz_finish_simple_stmt(c, stmt_start, "expected ';' after my (...)");
            return;
        }
        if (pz_is_punct(c, "@")) {
            utility_slice_t vname;
            utility_u32_t slot, cnt = 0U;
            if (!pz_parse_sigil_var(c, '@', &vname)) return;
            slot = pz_declare_local(c, '@', vname.data, vname.len);
            if (pz_match_punct(c, "=")) {
                if (pz_is_kw(c, "qw")) {
                    char words[32][64];
                    utility_u32_t wcnt = 0U, k;
                    if (!pz_parse_qw_list(c, words, &wcnt)) return;
                    for (k = 0U; k < wcnt; k++) {
                        utility_u32_t ci = pz_add_const_str(c, words[k], strlen(words[k]));
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_STR, ci));
                    }
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_NEW, wcnt));
                } else if (c->cur.kind == UTILITY_TOK_LPAREN) {
                    pz_advance(c);
                    if (c->cur.kind != UTILITY_TOK_RPAREN) {
                        for (;;) {
                            pz_parse_expr(c, 0);
                            cnt++;
                            if (!pz_match_punct(c, ",")) break;
                        }
                    }
                    pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after array list");
                    if (!(cnt == 1U && c->prog->code_len > 0U &&
                          PERLZ_DEC_OP(c->prog->code[c->prog->code_len - 1U]) == PERLZ_OP_RANGE)) {
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_NEW, cnt));
                    }
                } else {
                    pz_parse_expr(c, 0);
                }
            } else {
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_NEW, 0U));
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, slot));
            pz_expect_punct(c, ";", "expected ';' after my @array");
            return;
        }
        if (pz_is_punct(c, "%")) {
            utility_slice_t vname;
            utility_u32_t slot, pairs = 0U;
            if (!pz_parse_sigil_var(c, '%', &vname)) return;
            slot = pz_declare_local(c, '%', vname.data, vname.len);
            if (pz_match_punct(c, "=")) {
                pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after my %hash =");
                if (c->cur.kind != UTILITY_TOK_RPAREN) {
                    for (;;) {
                        pz_parse_expr(c, 0);
                        if (pz_is_two_char_op(c, '=', '>')) {
                            if (c->cur.lexeme.len == 2U) { pz_advance(c); }
                            else { pz_advance(c); pz_advance(c); }
                        } else if (!pz_match_punct(c, ",")) {
                            pz_error(c, "expected '=>' or ',' in hash literal");
                            return;
                        }
                        pz_parse_expr(c, 0);
                        pairs++;
                        if (!pz_match_punct(c, ",")) break;
                        if (c->cur.kind == UTILITY_TOK_RPAREN) break;
                    }
                }
                pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after hash literal");
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_NEW, pairs));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, slot));
            pz_expect_punct(c, ";", "expected ';' after my %hash");
            return;
        }
        {
            utility_slice_t vname;
            utility_u32_t slot;
            if (!pz_parse_sigil_var(c, '$', &vname)) {
                pz_error(c, "expected variable name after 'my'");
                return;
            }
            slot = pz_declare_local(c, '$', vname.data, vname.len);
            if (pz_match_punct(c, "=")) {
                pz_parse_expr(c, 0);
            } else {
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, slot));
            pz_finish_simple_stmt(c, stmt_start, "expected ';' after my declaration");
            return;
        }
    }

    if (pz_is_kw(c, "chan_close")) {
        pz_advance(c);
        pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after chan_close");
        pz_parse_expr(c, 0);
        pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after chan_close");
        pz_expect_punct(c, ";", "expected ';' after chan_close");
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_CHAN_CLOSE, 0U));
        return;
    }

    if (pz_is_kw(c, "join_all")) {
        pz_advance(c);
        pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after join_all");
        pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after join_all");
        pz_expect_punct(c, ";", "expected ';' after join_all");
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JOIN_ALL, 0U));
        return;
    }

    if (pz_is_kw(c, "spawn")) {
        char qname[200];
        char fq[256];
        utility_u32_t sub_idx = 0U, argc = 0U;
        int akind = 0;
        utility_u32_t atarget = 0U;
        int found = 0;
        pz_advance(c);
        if (!pz_parse_qual_ident(c, qname, sizeof(qname))) {
            pz_error(c, "expected subroutine name after spawn");
            return;
        }
        if (pz_find_alias(c, c->cur_pkg, qname, strlen(qname), &akind, &atarget) && akind == 0) {
            sub_idx = atarget;
            found = 1;
        } else if (pz_find_sub(c, qname, strlen(qname), &sub_idx)) {
            found = 1;
        } else {
            (void)snprintf(fq, sizeof(fq), "%s::%s", c->cur_pkg, qname);
            found = pz_find_sub(c, fq, strlen(fq), &sub_idx);
        }
        if (!found) {
            pz_error(c, "spawn target subroutine is undefined");
            return;
        }
        pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after spawn sub name");
        if (c->cur.kind != UTILITY_TOK_RPAREN) {
            for (;;) {
                pz_parse_expr(c, 0);
                argc++;
                if (!pz_match_punct(c, ",")) break;
            }
        }
        pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after spawn args");
        pz_expect_punct(c, ";", "expected ';' after spawn");
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_SPAWN, sub_idx));
        (void)pz_emit(c, argc);
        return;
    }

    if (pz_is_kw(c, "push") || pz_is_kw(c, "unshift")) {
        int is_un = pz_is_kw(c, "unshift");
        int has_paren = 0;
        utility_slice_t aname;
        utility_u32_t slot = 0U;
        pz_advance(c);
        if (c->cur.kind == UTILITY_TOK_LPAREN) {
            has_paren = 1;
            pz_advance(c);
        }
        if (!pz_parse_sigil_var(c, '@', &aname) || !pz_find_local(c, '@', aname.data, aname.len, &slot)) {
            pz_error(c, "push/unshift expects declared @array");
            return;
        }
        pz_expect_punct(c, ",", "expected ',' after @array in push/unshift");
        for (;;) {
            pz_parse_expr(c, 0);
            (void)pz_emit(c, PERLZ_ENC_OP(is_un ? PERLZ_OP_ARR_UNSHIFT : PERLZ_OP_ARR_PUSH, slot));
            if (!pz_match_punct(c, ",")) break;
        }
        if (has_paren) {
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after push/unshift");
        }
        pz_finish_simple_stmt(c, stmt_start, "expected ';' after push/unshift");
        return;
    }

    /* C-style `for (init; cond; step) { ... }` AND `for my $x (...) { ... }` */
    if (pz_is_kw(c, "for") || pz_is_kw(c, "foreach")) {
        int is_for_kw = pz_is_kw(c, "for");
        pz_advance(c);
        if (is_for_kw && c->cur.kind == UTILITY_TOK_LPAREN) {
            /* C-style 3-part for loop */
            utility_u32_t cond_pc, j_exit = 0U, has_cond = 0U, j_body, step_pc, body_pc, k;
            pz_loop_t *lp;
            if (c->loop_depth >= PZ_MAX_LOOPS) { pz_error(c, "max loop depth"); return; }
            pz_advance(c);
            if (!pz_match_punct(c, ";")) {
                pz_parse_stmt(c);
            }
            cond_pc = c->prog->code_len;
            if (!pz_is_punct(c, ";")) {
                pz_parse_expr(c, 0);
                j_exit = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
                has_cond = 1U;
            }
            pz_expect_punct(c, ";", "expected ';' after for condition");
            j_body = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, 0U));
            step_pc = c->prog->code_len;
            if (c->cur.kind != UTILITY_TOK_RPAREN) {
                if (pz_is_punct(c, "$")) {
                    utility_slice_t sv;
                    utility_u32_t sslot = 0U;
                    int is_our = 0;
                    if (!pz_parse_sigil_var(c, '$', &sv)) return;
                    if (!pz_find_local(c, '$', sv.data, sv.len, &sslot)) {
                        if (pz_find_our(c, c->cur_pkg, sv.data, sv.len, &sslot)) is_our = 1;
                        else { pz_error(c, "undeclared variable in for step"); return; }
                    }
                    if (pz_is_two_char_op(c, '+', '+') || pz_is_two_char_op(c, '-', '-')) {
                        int is_inc = pz_is_two_char_op(c, '+', '+');
                        utility_u32_t c1 = pz_add_const_int(c, 1);
                        pz_consume_chars(c, 2U);
                        (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, sslot));
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c1));
                        (void)pz_emit(c, PERLZ_ENC_OP(is_inc ? PERLZ_OP_ADD : PERLZ_OP_SUB, 0U));
                        (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, sslot));
                    } else if (pz_match_punct(c, "+=")) {
                        (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, sslot));
                        pz_parse_expr(c, 0);
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ADD, 0U));
                        (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, sslot));
                    } else if (pz_match_punct(c, "-=")) {
                        (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, sslot));
                        pz_parse_expr(c, 0);
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_SUB, 0U));
                        (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, sslot));
                    } else {
                        pz_expect_punct(c, "=", "expected assignment or ++/-- in for step");
                        pz_parse_expr(c, 0);
                        (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, sslot));
                    }
                } else {
                    pz_parse_expr(c, 0);
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
                }
            }
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after for step");
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, cond_pc));

            body_pc = c->prog->code_len;
            pz_patch_jump(c, j_body, body_pc);

            lp = &c->loops[c->loop_depth++];
            memset(lp, 0, sizeof(*lp));
            pz_attach_pending_label(c, lp);
            lp->continue_pc = step_pc;
            lp->redo_pc = body_pc;

            pz_parse_block(c);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, step_pc));
            if (has_cond) pz_patch_jump(c, j_exit, c->prog->code_len);
            for (k = 0U; k < lp->break_count; k++) {
                pz_patch_jump(c, lp->break_pcs[k], c->prog->code_len);
            }
            c->loop_depth--;
            return;
        }
        /* Index-driven foreach/for my $x (...) { ... } — 100% UAF-safe! */
        {
            utility_slice_t vname;
            utility_u32_t var_slot, idx_slot, arr_slot = 0U;
            utility_u32_t loop_top, body_pc, j_exit, inc_pc, k;
            utility_u32_t c_zero, c_one;
            pz_loop_t *lp;

            if (c->loop_depth >= PZ_MAX_LOOPS) { pz_error(c, "max loop depth"); return; }
            if (pz_is_kw(c, "my")) pz_advance(c);
            if (!pz_parse_sigil_var(c, '$', &vname)) return;
            if (!pz_find_local(c, '$', vname.data, vname.len, &var_slot)) {
                var_slot = pz_declare_local(c, '$', vname.data, vname.len);
            }
            pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' in foreach");
            /* Fast direct slot for `foreach my $x (@local_arr)` so push/pop during loop is visible */
            {
                int direct_local = 0;
                if (pz_is_punct(c, "@")) {
                    utility_lexer_t saved_lex = c->lex;
                    utility_token_t saved_cur = c->cur;
                    utility_slice_t aname;
                    utility_u32_t dslot = 0U;
                    pz_advance(c);
                    if (c->cur.kind == UTILITY_TOK_IDENT) {
                        aname = c->cur.lexeme;
                        pz_advance(c);
                        if (c->cur.kind == UTILITY_TOK_RPAREN &&
                            !pz_sl_eq(aname, "INC") && !pz_sl_eq(aname, "ARGV") &&
                            pz_find_local(c, '@', aname.data, aname.len, &dslot)) {
                            arr_slot = dslot;
                            direct_local = 1;
                        } else {
                            c->lex = saved_lex;
                            c->cur = saved_cur;
                        }
                    } else {
                        c->lex = saved_lex;
                        c->cur = saved_cur;
                    }
                }
                if (!direct_local) {
                    utility_u32_t lcnt = 0U;
                    arr_slot = pz_declare_local(c, '@', "__fe_arr", 8U);
                    pz_parse_expr(c, 0);
                    lcnt = 1U;
                    if (pz_is_punct(c, ",")) {
                        while (pz_match_punct(c, ",")) {
                            pz_parse_expr(c, 0);
                            lcnt++;
                        }
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_NEW, lcnt));
                    }
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, arr_slot));
                }
            }
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' in foreach");

            idx_slot = pz_declare_local(c, '#', "__fe_idx", 8U);
            c_zero = pz_add_const_int(c, 0);
            c_one = pz_add_const_int(c, 1);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c_zero));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, idx_slot));

            lp = &c->loops[c->loop_depth++];
            memset(lp, 0, sizeof(*lp));
            pz_attach_pending_label(c, lp);
            lp->patch_next = 1;

            loop_top = c->prog->code_len;
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_slot));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_LEN, arr_slot));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LT_NUM, 0U));
            j_exit = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));

            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_slot));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_GET, arr_slot));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, var_slot));

            body_pc = c->prog->code_len;
            lp->redo_pc = body_pc;
            pz_parse_block(c);

            inc_pc = c->prog->code_len;
            for (k = 0U; k < lp->next_count; k++) {
                pz_patch_jump(c, lp->next_pcs[k], inc_pc);
            }
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, idx_slot));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c_one));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ADD, 0U));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STORE_LOCAL, idx_slot));
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, loop_top));

            pz_patch_jump(c, j_exit, c->prog->code_len);
            for (k = 0U; k < lp->break_count; k++) {
                pz_patch_jump(c, lp->break_pcs[k], c->prog->code_len);
            }
            c->loop_depth--;
            return;
        }
    }

    if (pz_is_kw(c, "if"))     { pz_advance(c); pz_parse_if_chain(c, 0); return; }
    if (pz_is_kw(c, "unless")) { pz_advance(c); pz_parse_if_chain(c, 1); return; }

    if (pz_is_kw(c, "while") || pz_is_kw(c, "until")) {
        int is_until = pz_is_kw(c, "until");
        utility_u32_t loop_start, body_pc, j_exit, k;
        pz_loop_t *lp;
        if (c->loop_depth >= PZ_MAX_LOOPS) { pz_error(c, "max loop depth"); return; }
        pz_advance(c);
        lp = &c->loops[c->loop_depth++];
        memset(lp, 0, sizeof(*lp));
        pz_attach_pending_label(c, lp);
        loop_start = c->prog->code_len;
        lp->continue_pc = loop_start;

        pz_expect_kind(c, UTILITY_TOK_LPAREN, "expected '(' after while/until");
        pz_parse_expr(c, 0);
        pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')'");
        j_exit = pz_emit(c, PERLZ_ENC_OP(is_until ? PERLZ_OP_JMP_TRUE : PERLZ_OP_JMP_FALSE, 0U));
        body_pc = c->prog->code_len;
        lp->redo_pc = body_pc;
        pz_parse_block(c);
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, loop_start));
        pz_patch_jump(c, j_exit, c->prog->code_len);
        for (k = 0U; k < lp->break_count; k++) {
            pz_patch_jump(c, lp->break_pcs[k], c->prog->code_len);
        }
        c->loop_depth--;
        return;
    }

    if (pz_is_kw(c, "last") || pz_is_kw(c, "next") || pz_is_kw(c, "redo")) {
        int kind = pz_is_kw(c, "last") ? 0 : (pz_is_kw(c, "next") ? 1 : 2);
        char lbl[64];
        pz_loop_t *lp;
        int has_mod = 0, invert = 0;
        utility_u32_t j_skip = 0U;
        lbl[0] = '\0';
        pz_advance(c);
        if (c->cur.kind == UTILITY_TOK_IDENT && !pz_is_kw(c, "if") && !pz_is_kw(c, "unless")) {
            size_t ll = (c->cur.lexeme.len < sizeof(lbl) - 1U) ? c->cur.lexeme.len : (sizeof(lbl) - 1U);
            memcpy(lbl, c->cur.lexeme.data, ll);
            lbl[ll] = '\0';
            pz_advance(c);
        }
        if (pz_is_kw(c, "if") || pz_is_kw(c, "unless")) {
            has_mod = 1;
            invert = pz_is_kw(c, "unless");
            pz_advance(c);
            pz_parse_expr(c, 0);
            if (invert) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_NOT, 0U));
            j_skip = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
        }
        pz_expect_punct(c, ";", "expected ';' after last/next/redo");
        lp = pz_find_loop(c, lbl);
        if (!lp) { pz_error(c, "last/next/redo outside matching loop"); return; }
        if (kind == 0) {
            if (lp->break_count < PZ_MAX_LOOP_PATCHES) {
                lp->break_pcs[lp->break_count++] = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, 0U));
            }
        } else if (kind == 1) {
            if (lp->patch_next) {
                if (lp->next_count < PZ_MAX_LOOP_PATCHES) {
                    lp->next_pcs[lp->next_count++] = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, 0U));
                }
            } else {
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, lp->continue_pc));
            }
        } else {
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, lp->redo_pc));
        }
        if (has_mod) pz_patch_jump(c, j_skip, c->prog->code_len);
        return;
    }

    if (pz_is_kw(c, "print") || pz_is_kw(c, "say")) {
        int is_say = pz_is_kw(c, "say");
        utility_u32_t cnt = 0U;
        pz_advance(c);
        /* Indirect filehandle print: `print $fh "data\n";` */
        if (pz_is_punct(c, "$")) {
            size_t save_pos  = c->cur.offset;
            size_t save_line = c->cur.line;
            size_t save_col  = c->cur.col;
            utility_slice_t fhname;
            utility_u32_t fh_slot = 0U;
            pz_advance(c);
            if (c->cur.kind == UTILITY_TOK_IDENT &&
                pz_find_local(c, '$', c->cur.lexeme.data, c->cur.lexeme.len, &fh_slot)) {
                fhname = c->cur.lexeme;
                (void)fhname;
                pz_advance(c);
                if (c->cur.kind == UTILITY_TOK_STRING || c->cur.kind == UTILITY_TOK_CHAR ||
                    c->cur.kind == UTILITY_TOK_NUMBER || pz_is_punct(c, "$") ||
                    c->cur.kind == UTILITY_TOK_LPAREN) {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_LOAD_LOCAL, fh_slot));
                    pz_parse_expr(c, 0);
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_FILE_WRITE, 0U));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
                    pz_finish_simple_stmt(c, stmt_start, "expected ';' after print $fh");
                    return;
                }
            }
            c->lex.pos = save_pos;
            c->lex.line = save_line;
            c->lex.col = save_col;
            c->lex.has_peek = 0;
            pz_advance(c);
        }
        if (!pz_is_punct(c, ";") && !pz_is_kw(c, "if") && !pz_is_kw(c, "unless") &&
            c->cur.kind != UTILITY_TOK_RBRACE && c->cur.kind != UTILITY_TOK_EOF) {
            for (;;) {
                pz_parse_expr(c, 0);
                cnt++;
                if (!pz_match_punct(c, ",")) break;
            }
        }
        (void)pz_emit(c, PERLZ_ENC_OP(is_say ? PERLZ_OP_SAY : PERLZ_OP_PRINT, cnt));
        pz_finish_simple_stmt(c, stmt_start, "expected ';' after print/say");
        return;
    }

    if (pz_is_kw(c, "return")) {
        int has_mod = 0, invert = 0;
        utility_u32_t j_skip = 0U;
        pz_advance(c);
        if (!pz_is_punct(c, ";") && !pz_is_kw(c, "if") && !pz_is_kw(c, "unless")) {
            pz_parse_expr(c, 0);
        } else {
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
        }
        if (pz_is_kw(c, "if") || pz_is_kw(c, "unless")) {
            has_mod = 1;
            invert = pz_is_kw(c, "unless");
            pz_advance(c);
            pz_parse_expr(c, 0);
            if (invert) (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_NOT, 0U));
            j_skip = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
        }
        pz_expect_punct(c, ";", "expected ';' after return");
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_RET, 0U));
        if (has_mod) {
            pz_patch_jump(c, j_skip, c->prog->code_len);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
        }
        return;
    }

    if (pz_is_kw(c, "sub")) {
        utility_slice_t sname;
        utility_u32_t j_skip, sub_idx, pcnt = 0U;
        pz_local_t saved_locals[PZ_MAX_LOCALS_PER_SCOPE];
        utility_u32_t saved_lcnt;
        int saved_in_sub;
        char fq[200];

        pz_advance(c);
        if (c->cur.kind != UTILITY_TOK_IDENT) { pz_error(c, "expected sub name"); return; }
        sname = c->cur.lexeme;
        if (pz_sl_eq(sname, "AUTOLOAD")) {
            pz_error(c, "AUTOLOAD is unsupported in perlz");
            return;
        }
        pz_advance(c);

        j_skip = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP, 0U));
        saved_lcnt = c->local_count;
        if (saved_lcnt > 0U) memcpy(saved_locals, c->locals, (size_t)saved_lcnt * sizeof(pz_local_t));
        if (!c->in_sub) {
            c->file_local_count = saved_lcnt;
            if (saved_lcnt > 0U) memcpy(c->file_locals, saved_locals, (size_t)saved_lcnt * sizeof(pz_local_t));
        }
        c->local_count = 0U;
        saved_in_sub = c->in_sub;
        c->in_sub = 1;

        if (c->cur.kind == UTILITY_TOK_LPAREN) {
            pz_advance(c);
            if (c->cur.kind != UTILITY_TOK_RPAREN) {
                for (;;) {
                    utility_slice_t pname;
                    if (!pz_parse_sigil_var(c, '$', &pname)) break;
                    (void)pz_declare_local(c, '$', pname.data, pname.len);
                    pcnt++;
                    if (!pz_match_punct(c, ",")) break;
                }
            }
            pz_expect_kind(c, UTILITY_TOK_RPAREN, "expected ')' after sub params");
        }

        (void)snprintf(fq, sizeof(fq), "%s::%.*s", c->cur_pkg, (int)sname.len, sname.data);
        sub_idx = pz_add_sub(c, fq, strlen(fq), c->prog->code_len, pcnt);
        if (pcnt == 0U && sub_idx < c->prog->sub_len) {
            utility_u32_t aslot = pz_declare_local(c, '@', "_", 1U);
            c->prog->subs[sub_idx].has_args_arr = 1;
            c->prog->subs[sub_idx].args_arr_slot = aslot;
        }
        pz_register_method(c, c->cur_pkg, sname.data, sname.len, sub_idx);
        pz_parse_block(c);
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_UNDEF, 0U));
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_RET, 0U));
        c->prog->subs[sub_idx].local_count = c->local_count;

        pz_clear_locals(c);
        c->local_count = saved_lcnt;
        if (saved_lcnt > 0U) memcpy(c->locals, saved_locals, (size_t)saved_lcnt * sizeof(pz_local_t));
        c->in_sub = saved_in_sub;
        pz_patch_jump(c, j_skip, c->prog->code_len);
        return;
    }

    /* Assignment or regex-subst statement: $x = ..., $x =~ s///, $a[i] = ..., $h{k} = ... */
    if (pz_is_punct(c, "$")) {
        utility_slice_t vname;
        utility_u32_t slot = 0U;
        if (!pz_parse_sigil_var(c, '$', &vname)) return;

        if (c->cur.kind == UTILITY_TOK_LBRACKET) {
            if (!pz_find_local(c, '@', vname.data, vname.len, &slot)) {
                pz_error(c, "assignment to undeclared @array");
                return;
            }
            pz_advance(c);
            pz_parse_expr(c, 0);
            pz_expect_kind(c, UTILITY_TOK_RBRACKET, "expected ']'");
            pz_expect_punct(c, "=", "expected '=' after $arr[idx]");
            pz_parse_expr(c, 0);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ARR_SET, slot));
            pz_finish_simple_stmt(c, stmt_start, "expected ';'");
            return;
        }
        if (c->cur.kind == UTILITY_TOK_LBRACE) {
            if (!pz_find_local(c, '%', vname.data, vname.len, &slot)) {
                pz_error(c, "assignment to undeclared %hash");
                return;
            }
            pz_advance(c);
            pz_parse_hash_key_expr(c);
            pz_expect_kind(c, UTILITY_TOK_RBRACE, "expected '}'");
            pz_expect_punct(c, "=", "expected '=' after $hash{key}");
            pz_parse_expr(c, 0);
            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_SET, slot));
            pz_finish_simple_stmt(c, stmt_start, "expected ';'");
            return;
        }

        {
            int is_our = 0;
            if (!pz_find_local(c, '$', vname.data, vname.len, &slot)) {
                int found_file = 0;
                if (c->in_sub) {
                    utility_u32_t fi;
                    for (fi = 0U; fi < c->file_local_count; fi++) {
                        if (c->file_locals[fi].sigil == '$' &&
                            c->file_locals[fi].name_len == vname.len &&
                            memcmp(c->file_locals[fi].name, vname.data, vname.len) == 0) {
                            slot = c->file_locals[fi].slot | 0x400000U;
                            found_file = 1;
                            break;
                        }
                    }
                }
                if (!found_file) {
                    if (pz_find_our(c, c->cur_pkg, vname.data, vname.len, &slot)) {
                        is_our = 1;
                    } else {
                        char eb[160];
                        (void)snprintf(eb, sizeof(eb),
                                       "assignment to undeclared variable '$%.*s' (strict mode)",
                                       (int)(vname.len < 60U ? vname.len : 60U), vname.data);
                        pz_error(c, eb);
                        return;
                    }
                }
            }
            if (pz_is_two_char_op(c, '-', '>')) {
                if (!is_our) {
                    /* Peek whether this is auto-vivifying $h->{k1}{k2} = val; */
                    size_t after_ar = c->cur.offset + 2U;
                    while (after_ar < c->lex.input.len &&
                           (c->lex.input.data[after_ar] == ' ' || c->lex.input.data[after_ar] == '\t')) {
                        after_ar++;
                    }
                    if (after_ar < c->lex.input.len && c->lex.input.data[after_ar] == '{') {
                        utility_u32_t depth = 0U;
                        if (c->cur.lexeme.len == 2U) pz_advance(c);
                        else { pz_advance(c); pz_advance(c); }
                        while (!c->had_err && depth < 16U) {
                            if (c->cur.kind == UTILITY_TOK_LBRACE) {
                                pz_advance(c);
                                pz_parse_hash_key_expr(c);
                                pz_expect_kind(c, UTILITY_TOK_RBRACE, "expected '}' in hash path");
                                depth++;
                            } else if (pz_is_two_char_op(c, '-', '>')) {
                                size_t a2 = c->cur.offset + 2U;
                                while (a2 < c->lex.input.len && c->lex.input.data[a2] == ' ') a2++;
                                if (a2 < c->lex.input.len && c->lex.input.data[a2] == '{') {
                                    if (c->cur.lexeme.len == 2U) pz_advance(c);
                                    else { pz_advance(c); pz_advance(c); }
                                    continue;
                                }
                                break;
                            } else {
                                break;
                            }
                        }
                        if (depth == 1U && (pz_is_two_char_op(c, '+', '+') || pz_is_two_char_op(c, '-', '-'))) {
                            int is_inc = pz_is_two_char_op(c, '+', '+');
                            utility_u32_t c1 = pz_add_const_int(c, 1);
                            pz_consume_chars(c, 2U);
                            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_DUP, 0U));
                            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_GET, slot));
                            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c1));
                            (void)pz_emit(c, PERLZ_ENC_OP(is_inc ? PERLZ_OP_ADD : PERLZ_OP_SUB, 0U));
                            (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_SET_PATH, slot));
                            (void)pz_emit(c, 1U);
                            pz_finish_simple_stmt(c, stmt_start, "expected ';' after $hash->{key}++");
                            return;
                        }
                        pz_expect_punct(c, "=", "expected '=' in $hash->{key} assignment");
                        pz_parse_expr(c, 0);
                        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HASH_SET_PATH, slot));
                        (void)pz_emit(c, depth);
                        pz_finish_simple_stmt(c, stmt_start, "expected ';' after $hash->{key} = ...");
                        return;
                    }
                }
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_arrow_chain(c);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
                pz_finish_simple_stmt(c, stmt_start, "expected ';' after method call");
                return;
            }
            if (pz_is_two_char_op(c, '=', '~')) {
                int is_subst = 0;
                utility_u32_t ridx = 0U;
                size_t after_op = c->cur.offset + 2U;
                if (pz_scan_regex_after_op(c, after_op, &is_subst, &ridx) != 0) return;
                if (is_subst) {
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_REGEX_SUBST, is_our ? (slot | 0x800000U) : slot));
                    (void)pz_emit(c, ridx);
                } else {
                    (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_REGEX_MATCH, ridx));
                }
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
                pz_finish_simple_stmt(c, stmt_start, "expected ';' after =~");
                return;
            }
            if (pz_is_two_char_op(c, '+', '+') || pz_is_two_char_op(c, '-', '-')) {
                int is_inc = pz_is_two_char_op(c, '+', '+');
                utility_u32_t c1 = pz_add_const_int(c, 1);
                pz_consume_chars(c, 2U);
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_PUSH_INT, c1));
                (void)pz_emit(c, PERLZ_ENC_OP(is_inc ? PERLZ_OP_ADD : PERLZ_OP_SUB, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_is_three_char_op(c, '/', '/', '=')) {
                utility_u32_t j_end;
                pz_consume_chars(c, 3U);
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                j_end = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_DEFINED, 0U));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
                pz_patch_jump(c, j_end, c->prog->code_len);
            } else if (pz_is_three_char_op(c, '|', '|', '=')) {
                utility_u32_t j_end;
                pz_consume_chars(c, 3U);
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                j_end = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_TRUE, 0U));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
                pz_patch_jump(c, j_end, c->prog->code_len);
            } else if (pz_is_three_char_op(c, '*', '*', '=')) {
                pz_consume_chars(c, 3U);
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POW, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_is_three_char_op(c, '&', '&', '=')) {
                utility_u32_t j_end;
                pz_consume_chars(c, 3U);
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                j_end = pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_JMP_FALSE, 0U));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
                pz_patch_jump(c, j_end, c->prog->code_len);
            } else if (pz_is_three_char_op(c, '<', '<', '=')) {
                pz_consume_chars(c, 3U);
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_SHL, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_is_three_char_op(c, '>', '>', '=')) {
                pz_consume_chars(c, 3U);
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_SHR, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_match_punct(c, "=")) {
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_match_punct(c, "+=")) {
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_ADD, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_match_punct(c, "-=")) {
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_SUB, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_match_punct(c, "*=")) {
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_MUL, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_match_punct(c, "/=")) {
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_DIV, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_match_punct(c, "%=")) {
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_MOD, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_match_punct(c, "&=")) {
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_BIT_AND, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_match_punct(c, "|=")) {
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_BIT_OR, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_match_punct(c, "^=")) {
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_BIT_XOR, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_is_kw(c, "x") && c->cur.offset + 1U < c->lex.input.len &&
                       c->lex.input.data[c->cur.offset + 1U] == '=') {
                pz_consume_chars(c, 2U);
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STR_REP, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else if (pz_match_punct(c, ".")) {
                pz_expect_punct(c, "=", "expected '=' after '.' in '.='");
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_LOAD_OUR : PERLZ_OP_LOAD_LOCAL, slot));
                pz_parse_expr(c, 0);
                (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_STR_CAT, 0U));
                (void)pz_emit(c, PERLZ_ENC_OP(is_our ? PERLZ_OP_STORE_OUR : PERLZ_OP_STORE_LOCAL, slot));
            } else {
                pz_error(c, "expected assignment or =~ after variable");
                return;
            }
            pz_finish_simple_stmt(c, stmt_start, "expected ';'");
            return;
        }
    }

    pz_parse_expr(c, 0);
    (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_POP, 0U));
    pz_finish_simple_stmt(c, stmt_start, "expected ';' after expression");
}

PERLZ_API utility_i32_t perlz_compile(
    const perlz_cfg_t *cfg,
    const char *src,
    size_t src_len,
    perlz_prog_t **out_prog,
    perlz_result_t *out_res
) {
    pz_compiler_t *c;
    perlz_prog_t *prog;
    perlz_cfg_t lcfg_copy;
    utility_lexer_cfg_t lcfg;
    utility_slice_t sl;

    if (out_prog) *out_prog = NULL;
    if (out_res) memset(out_res, 0, sizeof(*out_res));
    if (perlz_cfg_validate(cfg, &lcfg_copy) != 0) {
        if (out_res) {
            out_res->status_code = PERLZ_ERR_ABI;
            (void)snprintf(out_res->err_msg, sizeof(out_res->err_msg), "perlz_cfg_t ABI version/size mismatch");
        }
        return PERLZ_ERR_ABI;
    }
    if (!src || !out_prog) {
        if (out_res) out_res->status_code = PERLZ_ERR_INVALID;
        return PERLZ_ERR_INVALID;
    }

    c = (pz_compiler_t *)calloc(1U, sizeof(pz_compiler_t));
    prog = (perlz_prog_t *)calloc(1U, sizeof(perlz_prog_t));
    if (!c || !prog ||
        perlz_arena_init_heap_safe(&prog->regex_arena, 4096U, 4U * 1024U * 1024U) != UTILITY_SUCCESS) {
        free(c);
        free(prog);
        if (out_res) out_res->status_code = PERLZ_ERR_OOM;
        return PERLZ_ERR_OOM;
    }
    c->prog = prog;
    c->cfg = lcfg_copy;
    perlz_xs_reg_init(&prog->xs_reg);
    (void)snprintf(c->cur_pkg, sizeof(c->cur_pkg), "main");
    (void)pz_intern_class(c, "main", 4U);

    lcfg = utility_lexer_cfg_default();
    lcfg.comment_start = utility_slice_from_cstr("#");
    lcfg.comment_end = utility_slice_empty();
    lcfg.flags = UTILITY_LEX_FLAG_HASH_COMMENTS |
                 UTILITY_LEX_FLAG_C_STRINGS |
                 UTILITY_LEX_FLAG_NUMBERS |
                 UTILITY_LEX_FLAG_C_OPS;
    sl.data = src;
    sl.len = src_len;

    if (utility_lexer_init(&c->lex, sl, &lcfg, NULL) != UTILITY_SUCCESS) {
        free(c);
        perlz_prog_destroy(prog);
        if (out_res) out_res->status_code = PERLZ_ERR_COMPILE;
        return PERLZ_ERR_COMPILE;
    }

    pz_advance(c);
    while (!c->had_err && c->cur.kind != UTILITY_TOK_EOF) {
        pz_parse_stmt(c);
    }
    if (!c->had_err) {
        (void)pz_emit(c, PERLZ_ENC_OP(PERLZ_OP_HALT, 0U));
        prog->main_locals = c->local_count;
        pz_build_vtable(c);
    }

    pz_clear_locals(c);
    if (c->had_err) {
        const char *msg = c->err_msg ? c->err_msg : "compile error";
        utility_i32_t ret_code = (c->err_abi_override != PERLZ_OK)
                                     ? c->err_abi_override : PERLZ_ERR_COMPILE;
        if (out_res) {
            out_res->status_code = ret_code;
            out_res->exit_code = 1;
            out_res->err_line = c->err_line;
            out_res->err_col = c->err_col;
            (void)snprintf(out_res->err_msg, sizeof(out_res->err_msg), "%s", msg);
        }
        if (lcfg_copy.error_fn) {
            lcfg_copy.error_fn(lcfg_copy.userdata, msg, strlen(msg));
        }
        free(c);
        perlz_prog_destroy(prog);
        return ret_code;
    }

    free(c);
    *out_prog = prog;
    if (out_res) out_res->status_code = PERLZ_OK;
    return PERLZ_OK;
}

PERLZ_API utility_i32_t perlz_prog_register_fn(
    perlz_prog_t *prog,
    const char *name,
    perlz_host_fn fn,
    void *userdata
) {
    utility_u32_t i;
    size_t len;
    char *copy;
    if (!prog || !name || !fn) return PERLZ_ERR_INVALID;
    len = strlen(name);
    if (len == 0U) return PERLZ_ERR_INVALID;

    for (i = 0U; i < prog->host_len; i++) {
        if (prog->hosts[i].name_len == len && memcmp(prog->hosts[i].name, name, len) == 0) {
            prog->hosts[i].fn = fn;
            prog->hosts[i].userdata = userdata;
            return PERLZ_OK;
        }
    }
    if (prog->host_len >= prog->host_cap) {
        utility_u32_t ncap = (prog->host_cap == 0U) ? 8U : (prog->host_cap * 2U);
        perlz_host_entry_t *nh = (perlz_host_entry_t *)realloc(
            prog->hosts, (size_t)ncap * sizeof(perlz_host_entry_t));
        if (!nh) return PERLZ_ERR_OOM;
        prog->hosts = nh;
        prog->host_cap = ncap;
    }
    copy = (char *)malloc(len + 1U);
    if (!copy) return PERLZ_ERR_OOM;
    memcpy(copy, name, len + 1U);
    prog->hosts[prog->host_len].name = copy;
    prog->hosts[prog->host_len].name_len = len;
    prog->hosts[prog->host_len].fn = fn;
    prog->hosts[prog->host_len].userdata = userdata;
    prog->host_len++;
    return PERLZ_OK;
}

PERLZ_API void perlz_prog_destroy(perlz_prog_t *prog) {
    utility_u32_t i;
    if (!prog) return;
    if (prog->code) free(prog->code);
    for (i = 0U; i < prog->const_len; i++) {
        if (prog->consts[i].str) free(prog->consts[i].str);
    }
    if (prog->consts) free(prog->consts);
    for (i = 0U; i < prog->sub_len; i++) {
        if (prog->subs[i].name) free(prog->subs[i].name);
    }
    if (prog->subs) free(prog->subs);
    for (i = 0U; i < prog->host_len; i++) {
        if (prog->hosts[i].name) free(prog->hosts[i].name);
    }
    if (prog->hosts) free(prog->hosts);
    for (i = 0U; i < prog->class_len; i++) {
        if (prog->classes[i].name) free(prog->classes[i].name);
    }
    if (prog->classes) free(prog->classes);
    for (i = 0U; i < prog->method_len; i++) {
        if (prog->method_names[i]) free(prog->method_names[i]);
    }
    if (prog->method_names) free(prog->method_names);
    if (prog->method_name_lens) free(prog->method_name_lens);
    if (prog->vtable) free(prog->vtable);
    for (i = 0U; i < prog->regex_len; i++) {
        if (prog->regexes[i].repl) free(prog->regexes[i].repl);
    }
    if (prog->regexes) free(prog->regexes);
    perlz_xs_reg_destroy(&prog->xs_reg);
    utility_arena_destroy(&prog->regex_arena);
    free(prog);
}
