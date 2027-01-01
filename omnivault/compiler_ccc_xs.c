/******************************************************************************
- Filename:    compiler_ccc_xs.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: CCC Clean-Room `.xs` Lexer, Parser, Validator & ANSI C89 Tier 3
               `perlz_api_abi.h` Binding Generator (xsubpp replacement).
               Uses Layer 0 Gen 2b: utility_intern, utility_symtab,
               utility_diag, utility_scan, plus utility_lexer & utility_arena.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "compiler_ccc_xs.h"
#include "utility_slice.h"
#include "utility_arena.h"
#include "utility_interner.h"
#include "utility_symbol_table.h"
#include "utility_diagnostic.h"
#include "utility_scanner.h"
#include "utility_lexer.h"

#define CCC_XS_MAX_FILE_BYTES ((size_t)(4U * 1024U * 1024U))
#define CCC_XS_MAX_PARAMS     16U
#define CCC_XS_MAX_XSUBS      1024U

typedef enum {
    XS_TY_VOID = 0,
    XS_TY_I64  = 1,
    XS_TY_F64  = 2,
    XS_TY_STR  = 3
} xs_type_t;

typedef struct {
    xs_type_t       type;
    utility_slice_t name;
} xs_param_t;

typedef struct xs_xsub {
    utility_slice_t  module_name;
    utility_slice_t  pkg_name;
    utility_slice_t  prefix;
    utility_slice_t  c_name;        /* raw name in .xs (before PREFIX strip) */
    utility_slice_t  exposed_name;  /* name exposed to perlz (after PREFIX strip) */
    utility_sym_id_t exposed_id;
    xs_type_t        ret_type;
    xs_param_t       params[CCC_XS_MAX_PARAMS];
    utility_u32_t    param_count;
    utility_slice_t  preinit_body;
    utility_slice_t  code_body;
    int              has_code;
    int              has_output_retval;
    int              short_unique;  /* 1 iff exposed_name is unambiguous across pkgs */
    utility_u32_t    line;
    utility_u32_t    col;
    struct xs_xsub  *next;
} xs_xsub_t;

typedef struct {
    utility_arena_t    arena;
    utility_intern_t   intern;
    utility_symtab_t   pkg_symtab;   /* per-package duplicate detection */
    utility_symtab_t   short_symtab; /* module-wide short-name ambiguity check */
    utility_diag_bag_t diags;
    utility_sym_id_t   file_id;
    utility_slice_t    preamble;
    utility_slice_t    primary_module;
    xs_xsub_t         *head;
    xs_xsub_t         *tail;
    utility_u32_t      xsub_count;
    utility_u32_t      pkg_count;
} xs_unit_t;

/* --- ASCII Helpers (zero <ctype.h>) --- */
static int xs_is_space(unsigned char c) {
    return (c == ' ' || c == '\t' || c == '\r' || c == '\n') ? 1 : 0;
}

static int xs_is_ident_start(unsigned char c) {
    return ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') ? 1 : 0;
}

static int xs_is_ident_char(unsigned char c) {
    return (xs_is_ident_start(c) || (c >= '0' && c <= '9')) ? 1 : 0;
}

static utility_slice_t xs_slice_buf(const char *p, size_t n) {
    utility_slice_t s;
    s.data = (n > 0U) ? p : NULL;
    s.len  = n;
    return s;
}

static utility_slice_t xs_trim_slice(utility_slice_t s) {
    size_t a = 0U;
    size_t b = s.len;
    while (a < b && xs_is_space((unsigned char)s.data[a])) a++;
    while (b > a && xs_is_space((unsigned char)s.data[b - 1U])) b--;
    s.data = (b > a) ? (s.data + a) : NULL;
    s.len  = b - a;
    return s;
}

static int xs_slice_eq_cstr(utility_slice_t s, const char *cstr) {
    size_t n = strlen(cstr);
    return (s.len == n && (n == 0U || memcmp(s.data, cstr, n) == 0)) ? 1 : 0;
}

static int xs_slice_starts_with(utility_slice_t s, const char *pfx) {
    size_t n = strlen(pfx);
    return (s.len >= n && (n == 0U || memcmp(s.data, pfx, n) == 0)) ? 1 : 0;
}

/* Sanitize any non-[A-Za-z0-9_] run (e.g. "::") to a single '_' for C identifiers. */
static void xs_emit_sanitized_ident(FILE *out, utility_slice_t s) {
    size_t i;
    int prev_us = 0;
    if (s.data == NULL || s.len == 0U) {
        fputs("anon", out);
        return;
    }
    for (i = 0U; i < s.len; i++) {
        unsigned char c = (unsigned char)s.data[i];
        if (xs_is_ident_char(c)) {
            fputc((int)c, out);
            prev_us = (c == '_') ? 1 : 0;
        } else {
            if (!prev_us) {
                fputc('_', out);
                prev_us = 1;
            }
        }
    }
}

static const char *xs_type_name(xs_type_t t) {
    switch (t) {
        case XS_TY_VOID: return "void";
        case XS_TY_I64:  return "utility_i64_t";
        case XS_TY_F64:  return "double";
        case XS_TY_STR:  return "const char *";
        default:         return "void";
    }
}

/* Parse a supported .xs type name into xs_type_t (1 = valid, 0 = unsupported). */
static int xs_parse_type(utility_slice_t raw, xs_type_t *out_type) {
    utility_slice_t t = xs_trim_slice(raw);
    if (xs_slice_eq_cstr(t, "void")) {
        *out_type = XS_TY_VOID;
        return 1;
    }
    if (xs_slice_eq_cstr(t, "int64_t") || xs_slice_eq_cstr(t, "utility_i64_t") ||
        xs_slice_eq_cstr(t, "long") || xs_slice_eq_cstr(t, "int") ||
        xs_slice_eq_cstr(t, "IV")) {
        *out_type = XS_TY_I64;
        return 1;
    }
    if (xs_slice_eq_cstr(t, "double") || xs_slice_eq_cstr(t, "NV")) {
        *out_type = XS_TY_F64;
        return 1;
    }
    if (xs_slice_eq_cstr(t, "const char *") || xs_slice_eq_cstr(t, "const char*") ||
        xs_slice_eq_cstr(t, "char *") || xs_slice_eq_cstr(t, "char*") ||
        xs_slice_eq_cstr(t, "str")) {
        *out_type = XS_TY_STR;
        return 1;
    }
    return 0;
}

/* --- Legacy Perl 5 XS Guardrail (via utility_lexer — ignores comments/strings) --- */
static int xs_is_forbidden_p5_ident(utility_slice_t lexeme) {
    static const char *const k_forbidden[] = {
        "SV", "AV", "HV", "CV", "GV",
        "dTHX", "pTHX", "pTHX_", "aTHX", "aTHX_",
        "SvREFCNT", "SvREFCNT_inc", "SvREFCNT_dec",
        "MAGIC", "XSRETURN", "XSRETURN_IV", "XSRETURN_NV",
        "XSRETURN_PV", "XSRETURN_UNDEF", "XSRETURN_EMPTY",
        "PPCODE", "ALIAS", "INTERFACE",
        "newSViv", "newSVnv", "newSVpv", "newSVpvn",
        "SvIV", "SvNV", "SvPV", "SvPV_nolen"
    };
    size_t i;
    for (i = 0U; i < sizeof(k_forbidden) / sizeof(k_forbidden[0]); i++) {
        if (xs_slice_eq_cstr(lexeme, k_forbidden[i])) {
            return 1;
        }
    }
    return 0;
}

static void xs_scan_legacy_guardrails(xs_unit_t *u, const char *src, size_t src_len) {
    utility_lexer_t lex;
    utility_lexer_cfg_t lcfg;
    utility_token_t tok;
    utility_token_t next_tok;

    lcfg = utility_lexer_cfg_c89();
    if (utility_lexer_init(&lex, xs_slice_buf(src, src_len), &lcfg, NULL) != UTILITY_SUCCESS) {
        return;
    }

    for (;;) {
        if (utility_lexer_next(&lex, &tok, NULL) != UTILITY_SUCCESS) {
            break;
        }
        if (tok.kind == UTILITY_TOK_EOF) {
            break;
        }
        /* Reject #include "EXTERN.h", "perl.h", "XSUB.h" */
        if (xs_slice_eq_cstr(tok.lexeme, "#")) {
            if (utility_lexer_peek(&lex, &next_tok, NULL) == UTILITY_SUCCESS &&
                next_tok.kind == UTILITY_TOK_IDENT &&
                xs_slice_eq_cstr(next_tok.lexeme, "include")) {
                utility_token_t hdr_tok;
                (void)utility_lexer_next(&lex, &next_tok, NULL);
                if (utility_lexer_peek(&lex, &hdr_tok, NULL) == UTILITY_SUCCESS) {
                    if (xs_slice_eq_cstr(hdr_tok.lexeme, "\"EXTERN.h\"") ||
                        xs_slice_eq_cstr(hdr_tok.lexeme, "\"perl.h\"") ||
                        xs_slice_eq_cstr(hdr_tok.lexeme, "\"XSUB.h\"") ||
                        xs_slice_eq_cstr(hdr_tok.lexeme, "EXTERN.h") ||
                        xs_slice_eq_cstr(hdr_tok.lexeme, "perl.h") ||
                        xs_slice_eq_cstr(hdr_tok.lexeme, "XSUB.h")) {
                        (void)utility_diag_bag_emit(
                            &u->diags, UTILITY_DIAG_SEV_ERROR, 1001U, u->file_id,
                            (utility_u32_t)hdr_tok.line, (utility_u32_t)hdr_tok.col,
                            (utility_u32_t)hdr_tok.lexeme.len, UTILITY_DIAG_NO_PARENT,
                            "legacy Perl 5 XS header rejected; use #include \"perlz_api_abi.h\" (Tier 3 ABI)",
                            NULL
                        );
                    }
                }
            }
            continue;
        }
        if (tok.kind == UTILITY_TOK_IDENT) {
            if (xs_slice_eq_cstr(tok.lexeme, "ST")) {
                if (utility_lexer_peek(&lex, &next_tok, NULL) == UTILITY_SUCCESS &&
                    xs_slice_eq_cstr(next_tok.lexeme, "(")) {
                    (void)utility_diag_bag_emit(
                        &u->diags, UTILITY_DIAG_SEV_ERROR, 1002U, u->file_id,
                        (utility_u32_t)tok.line, (utility_u32_t)tok.col,
                        2U, UTILITY_DIAG_NO_PARENT,
                        "legacy Perl 5 stack macro ST(n) rejected; use typed XSUB parameters (perlz_api_abi.h Tier 3)",
                        NULL
                    );
                }
            } else if (xs_is_forbidden_p5_ident(tok.lexeme)) {
                (void)utility_diag_bag_emit(
                    &u->diags, UTILITY_DIAG_SEV_ERROR, 1003U, u->file_id,
                    (utility_u32_t)tok.line, (utility_u32_t)tok.col,
                    (utility_u32_t)tok.lexeme.len, UTILITY_DIAG_NO_PARENT,
                    "legacy Perl 5 XS internal symbol rejected (Pitfall #9); target perlz_api_abi.h Tier 3 ABI",
                    NULL
                );
            }
        }
    }
}

/* --- Line-Oriented XS Parser (using utility_scan) --- */
typedef struct {
    utility_slice_t raw;
    utility_u32_t   line_no;
} xs_line_t;

static int xs_read_line(utility_scan_t *sc, xs_line_t *out) {
    size_t start;
    unsigned char ch = 0U;

    if (utility_scan_eof(sc)) {
        return 0;
    }
    out->line_no = sc->line;
    start = sc->pos;
    while (utility_scan_peek(sc, &ch) && ch != (unsigned char)'\n') {
        (void)utility_scan_next(sc, NULL);
    }
    (void)utility_scan_slice_from(sc, start, &out->raw);
    if (out->raw.len > 0U && out->raw.data[out->raw.len - 1U] == '\r') {
        out->raw.len--;
    }
    if (utility_scan_peek(sc, &ch) && ch == (unsigned char)'\n') {
        (void)utility_scan_next(sc, NULL);
    }
    return 1;
}

static int xs_parse_module_directive(
    utility_slice_t line,
    utility_slice_t *out_mod,
    utility_slice_t *out_pkg,
    utility_slice_t *out_pfx
) {
    utility_scan_t sc;
    utility_slice_t key;
    utility_slice_t val;
    unsigned char ch = 0U;
    int got_mod = 0;

    *out_mod = utility_slice_empty();
    *out_pkg = utility_slice_empty();
    *out_pfx = utility_slice_empty();

    if (utility_scan_init(&sc, line) != UTILITY_SUCCESS) {
        return 0;
    }
    (void)utility_scan_skip_hspace(&sc);
    if (!utility_scan_match_cstr(&sc, "MODULE")) {
        return 0;
    }
    /* Rewind and parse KEY = VAL pairs cleanly */
    (void)utility_scan_init(&sc, line);
    while (!utility_scan_eof(&sc)) {
        size_t ks;
        size_t vs;
        (void)utility_scan_skip_hspace(&sc);
        if (utility_scan_eof(&sc)) break;
        ks = sc.pos;
        while (utility_scan_peek(&sc, &ch) && xs_is_ident_char(ch)) {
            (void)utility_scan_next(&sc, NULL);
        }
        (void)utility_scan_slice_from(&sc, ks, &key);
        (void)utility_scan_skip_hspace(&sc);
        if (!utility_scan_match_byte(&sc, (unsigned char)'=')) {
            return 0;
        }
        (void)utility_scan_skip_hspace(&sc);
        vs = sc.pos;
        while (utility_scan_peek(&sc, &ch) && !xs_is_space(ch)) {
            (void)utility_scan_next(&sc, NULL);
        }
        (void)utility_scan_slice_from(&sc, vs, &val);
        if (xs_slice_eq_cstr(key, "MODULE")) {
            *out_mod = val;
            got_mod = 1;
        } else if (xs_slice_eq_cstr(key, "PACKAGE")) {
            *out_pkg = val;
        } else if (xs_slice_eq_cstr(key, "PREFIX")) {
            *out_pfx = val;
        }
    }
    if (got_mod && out_pkg->len == 0U) {
        *out_pkg = *out_mod;
    }
    return got_mod;
}

static int xs_parse_param_list(
    xs_unit_t *u,
    utility_slice_t plist,
    utility_u32_t line_no,
    xs_param_t *out_params,
    utility_u32_t *out_count
) {
    utility_slice_t trimmed = xs_trim_slice(plist);
    size_t pos = 0U;

    *out_count = 0U;
    if (trimmed.len == 0U || xs_slice_eq_cstr(trimmed, "void")) {
        return 1;
    }

    while (pos < trimmed.len) {
        size_t start = pos;
        utility_slice_t item;
        size_t name_end;
        size_t name_start;
        utility_slice_t type_part;
        utility_slice_t name_part;
        xs_type_t pty = XS_TY_VOID;

        while (pos < trimmed.len && trimmed.data[pos] != ',') {
            pos++;
        }
        item.data = trimmed.data + start;
        item.len  = pos - start;
        item = xs_trim_slice(item);
        if (pos < trimmed.len && trimmed.data[pos] == ',') {
            pos++;
        }
        if (item.len == 0U) {
            continue;
        }
        if (*out_count >= CCC_XS_MAX_PARAMS) {
            (void)utility_diag_bag_emit(
                &u->diags, UTILITY_DIAG_SEV_ERROR, 2001U, u->file_id,
                line_no, 1U, 1U, UTILITY_DIAG_NO_PARENT,
                "XSUB exceeds maximum parameter count (16)", NULL
            );
            return 0;
        }

        /* Extract trailing identifier as parameter name, preceding tokens as type */
        name_end = item.len;
        name_start = name_end;
        while (name_start > 0U && xs_is_ident_char((unsigned char)item.data[name_start - 1U])) {
            name_start--;
        }
        name_part.data = item.data + name_start;
        name_part.len  = name_end - name_start;
        type_part.data = item.data;
        type_part.len  = name_start;
        type_part = xs_trim_slice(type_part);

        if (name_part.len == 0U || !xs_parse_type(type_part, &pty) || pty == XS_TY_VOID) {
            (void)utility_diag_bag_emit(
                &u->diags, UTILITY_DIAG_SEV_ERROR, 2002U, u->file_id,
                line_no, 1U, (utility_u32_t)item.len, UTILITY_DIAG_NO_PARENT,
                "unsupported XSUB parameter type (allowed: int64_t/long/int, double, const char *)",
                NULL
            );
            return 0;
        }
        out_params[*out_count].type = pty;
        out_params[*out_count].name = name_part;
        (*out_count)++;
    }
    return 1;
}

static int xs_parse_unit(xs_unit_t *u, const char *src, size_t src_len) {
    utility_scan_t sc;
    xs_line_t ln;
    int in_xs = 0;
    utility_slice_t cur_mod = utility_slice_empty();
    utility_slice_t cur_pkg = utility_slice_empty();
    utility_slice_t cur_pfx = utility_slice_empty();
    size_t preamble_end = src_len;
    int have_pending_ret = 0;
    xs_type_t pending_ret = XS_TY_VOID;
    xs_xsub_t *cur_xsub = NULL;
    int section_mode = 0; /* 0=none, 1=PREINIT, 2=CODE, 3=OUTPUT */
    size_t sec_start = 0U;
    size_t sec_end = 0U;

    /* Run token-based legacy Perl 5 XS guardrail across full input first */
    xs_scan_legacy_guardrails(u, src, src_len);

    if (utility_scan_init(&sc, xs_slice_buf(src, src_len)) != UTILITY_SUCCESS) {
        return 0;
    }

    while (xs_read_line(&sc, &ln)) {
        utility_slice_t trimmed = xs_trim_slice(ln.raw);

        /* Detect MODULE = ... directive (starts XS section or switches PACKAGE) */
        if (xs_slice_starts_with(trimmed, "MODULE")) {
            utility_slice_t m, p, x;
            if (xs_parse_module_directive(trimmed, &m, &p, &x)) {
                /* Flush any active CODE/PREINIT section */
                if (cur_xsub != NULL && section_mode == 1 && sec_end > sec_start) {
                    cur_xsub->preinit_body = xs_slice_buf(src + sec_start, sec_end - sec_start);
                } else if (cur_xsub != NULL && section_mode == 2 && sec_end > sec_start) {
                    cur_xsub->code_body = xs_slice_buf(src + sec_start, sec_end - sec_start);
                }
                cur_xsub = NULL;
                section_mode = 0;
                have_pending_ret = 0;

                if (!in_xs) {
                    preamble_end = (size_t)(ln.raw.data - src);
                    u->preamble = xs_slice_buf(src, preamble_end);
                    u->primary_module = m;
                    in_xs = 1;
                } else if (utility_symtab_depth(&u->pkg_symtab) > 0U) {
                    (void)utility_symtab_pop_scope(&u->pkg_symtab);
                }
                if (utility_symtab_push_scope(&u->pkg_symtab) != UTILITY_SUCCESS) {
                    (void)utility_diag_bag_emit(
                        &u->diags, UTILITY_DIAG_SEV_ERROR, 2003U, u->file_id,
                        ln.line_no, 1U, 6U, UTILITY_DIAG_NO_PARENT,
                        "too many PACKAGE scopes in .xs file", NULL
                    );
                    return 0;
                }
                cur_mod = m;
                cur_pkg = p;
                cur_pfx = x;
                u->pkg_count++;
                continue;
            }
        }

        if (!in_xs) {
            continue;
        }

        /* Section transitions (PREINIT: / CODE: / OUTPUT:) may be indented in .xs */
        if (cur_xsub != NULL &&
            (xs_slice_eq_cstr(trimmed, "PREINIT:") ||
             xs_slice_eq_cstr(trimmed, "CODE:") ||
             xs_slice_eq_cstr(trimmed, "OUTPUT:"))) {
            if (section_mode == 1 && sec_end > sec_start) {
                cur_xsub->preinit_body = xs_slice_buf(src + sec_start, sec_end - sec_start);
            } else if (section_mode == 2 && sec_end > sec_start) {
                cur_xsub->code_body = xs_slice_buf(src + sec_start, sec_end - sec_start);
            }
            sec_start = 0U;
            sec_end = 0U;
            if (xs_slice_eq_cstr(trimmed, "PREINIT:")) {
                section_mode = 1;
            } else if (xs_slice_eq_cstr(trimmed, "CODE:")) {
                section_mode = 2;
                cur_xsub->has_code = 1;
            } else {
                section_mode = 3;
            }
            continue;
        }

        /* Inside XS section: handle indented body lines for PREINIT / CODE / OUTPUT */
        if (cur_xsub != NULL && section_mode != 0 &&
            (trimmed.len == 0U || (ln.raw.len > 0U && (ln.raw.data[0] == ' ' || ln.raw.data[0] == '\t')))) {
            if (section_mode == 3) {
                if (xs_slice_eq_cstr(trimmed, "RETVAL")) {
                    cur_xsub->has_output_retval = 1;
                }
            } else if (trimmed.len > 0U) {
                if (sec_start == 0U && sec_end == 0U) {
                    sec_start = (size_t)(ln.raw.data - src);
                }
                sec_end = (size_t)((ln.raw.data - src) + ln.raw.len);
            }
            continue;
        }

        /* Flush previous section if we hit a non-indented directive or new XSUB */
        if (cur_xsub != NULL && section_mode != 0) {
            if (section_mode == 1 && sec_end > sec_start) {
                cur_xsub->preinit_body = xs_slice_buf(src + sec_start, sec_end - sec_start);
            } else if (section_mode == 2 && sec_end > sec_start) {
                cur_xsub->code_body = xs_slice_buf(src + sec_start, sec_end - sec_start);
            }
            section_mode = 0;
            sec_start = 0U;
            sec_end = 0U;
        }

        if (trimmed.len == 0U || trimmed.data[0] == '#') {
            continue;
        }

        /* Directives inside XS section */
        if (xs_slice_starts_with(trimmed, "PROTOTYPES:")) {
            continue;
        }

        /* Check if line is a return type for the next XSUB */
        if (!have_pending_ret) {
            xs_type_t rty = XS_TY_VOID;
            if (xs_parse_type(trimmed, &rty)) {
                have_pending_ret = 1;
                pending_ret = rty;
                cur_xsub = NULL;
                continue;
            }
        }

        /* Check if line is an XSUB signature: name(params) */
        if (have_pending_ret) {
            const char *lp = NULL;
            const char *rp = NULL;
            size_t i;
            for (i = 0U; i < trimmed.len; i++) {
                if (trimmed.data[i] == '(' && lp == NULL) lp = trimmed.data + i;
                if (trimmed.data[i] == ')') rp = trimmed.data + i;
            }
            if (lp != NULL && rp != NULL && rp > lp) {
                void *raw_xs = NULL;
                xs_xsub_t *xs;
                utility_slice_t cname;
                utility_slice_t ename;
                utility_slice_t plist;
                utility_sym_id_t eid = UTILITY_SYM_INVALID;
                utility_sym_entry_t sent;

                if (u->xsub_count >= CCC_XS_MAX_XSUBS) {
                    (void)utility_diag_bag_emit(
                        &u->diags, UTILITY_DIAG_SEV_ERROR, 2004U, u->file_id,
                        ln.line_no, 1U, 1U, UTILITY_DIAG_NO_PARENT,
                        "maximum XSUB count (1024) exceeded", NULL
                    );
                    return 0;
                }
                if (utility_arena_calloc(&u->arena, 1U, sizeof(xs_xsub_t), &raw_xs) != UTILITY_SUCCESS) {
                    return 0;
                }
                xs = (xs_xsub_t *)raw_xs;
                cname.data = trimmed.data;
                cname.len  = (size_t)(lp - trimmed.data);
                cname = xs_trim_slice(cname);

                /* Apply PREFIX stripping BEFORE utility_symtab duplicate checks */
                ename = cname;
                if (cur_pfx.len > 0U && cname.len > cur_pfx.len &&
                    memcmp(cname.data, cur_pfx.data, cur_pfx.len) == 0) {
                    ename.data = cname.data + cur_pfx.len;
                    ename.len  = cname.len - cur_pfx.len;
                }

                plist.data = lp + 1;
                plist.len  = (size_t)(rp - (lp + 1));

                xs->module_name  = cur_mod;
                xs->pkg_name     = cur_pkg;
                xs->prefix       = cur_pfx;
                xs->c_name       = cname;
                xs->exposed_name = ename;
                xs->ret_type     = pending_ret;
                xs->line         = ln.line_no;
                xs->col          = 1U;
                xs->short_unique = 1;

                if (!xs_parse_param_list(u, plist, ln.line_no, xs->params, &xs->param_count)) {
                    have_pending_ret = 0;
                    continue;
                }

                if (utility_intern_slice(&u->intern, ename, &eid) != UTILITY_SUCCESS) {
                    return 0;
                }
                xs->exposed_id = eid;

                /* Check duplicate exposed name in SAME PACKAGE scope */
                memset(&sent, 0, sizeof(sent));
                sent.sym_id   = eid;
                sent.ns       = UTILITY_SYM_NS_ORDINARY;
                sent.kind     = 1U;
                sent.line     = ln.line_no;
                sent.col      = 1U;
                sent.user_ptr = xs;
                if (utility_symtab_define(&u->pkg_symtab, &sent) != UTILITY_SUCCESS) {
                    (void)utility_diag_bag_emit(
                        &u->diags, UTILITY_DIAG_SEV_ERROR, 2005U, u->file_id,
                        ln.line_no, 1U, (utility_u32_t)ename.len, UTILITY_DIAG_NO_PARENT,
                        "duplicate XSUB name in same PACKAGE scope (after PREFIX stripping)",
                        NULL
                    );
                    have_pending_ret = 0;
                    continue;
                }

                /* Track module-wide short-name ambiguity across packages */
                {
                    utility_sym_entry_t prev_short;
                    if (utility_symtab_lookup(&u->short_symtab, eid, UTILITY_SYM_NS_ORDINARY, &prev_short)) {
                        xs_xsub_t *other = (xs_xsub_t *)prev_short.user_ptr;
                        if (other != NULL) {
                            other->short_unique = 0;
                        }
                        xs->short_unique = 0;
                    } else {
                        (void)utility_symtab_define(&u->short_symtab, &sent);
                    }
                }

                if (u->tail == NULL) {
                    u->head = u->tail = xs;
                } else {
                    u->tail->next = xs;
                    u->tail = xs;
                }
                u->xsub_count++;
                cur_xsub = xs;
                have_pending_ret = 0;
                continue;
            }
            have_pending_ret = 0;
        }
    }

    /* Flush trailing CODE/PREINIT section at EOF */
    if (cur_xsub != NULL && section_mode == 1 && sec_end > sec_start) {
        cur_xsub->preinit_body = xs_slice_buf(src + sec_start, sec_end - sec_start);
    } else if (cur_xsub != NULL && section_mode == 2 && sec_end > sec_start) {
        cur_xsub->code_body = xs_slice_buf(src + sec_start, sec_end - sec_start);
    }

    if (!in_xs) {
        (void)utility_diag_bag_emit(
            &u->diags, UTILITY_DIAG_SEV_ERROR, 2006U, u->file_id,
            1U, 1U, 1U, UTILITY_DIAG_NO_PARENT,
            "missing required 'MODULE = ... PACKAGE = ...' directive in .xs file",
            NULL
        );
    }

    return utility_diag_bag_has_errors(&u->diags) ? 0 : 1;
}

/* --- Strict ANSI C89 Codegen Targeting perlz_api_abi.h Tier 3 --- */
static void xs_emit_c89(const xs_unit_t *u, FILE *out) {
    const xs_xsub_t *xs;
    utility_u32_t i;

    fprintf(out, "/* Generated by ccc_xs (Clean C89 Compiler Collection) */\n");
    fprintf(out, "/* Target ABI: perlz_api_abi.h Tier 3 (Pure ANSI C89, Zero-GIL) */\n\n");
    fprintf(out, "#include <stddef.h>\n");
    fprintf(out, "#include <string.h>\n");
    fprintf(out, "#include \"perlz_api_abi.h\"\n\n");

    if (u->preamble.data != NULL && u->preamble.len > 0U) {
        fwrite(u->preamble.data, 1U, u->preamble.len, out);
        fputc('\n', out);
    }

    for (xs = u->head; xs != NULL; xs = xs->next) {
        fprintf(out, "static utility_i32_t pz_xs_");
        xs_emit_sanitized_ident(out, xs->pkg_name);
        fputc('_', out);
        xs_emit_sanitized_ident(out, xs->exposed_name);
        fprintf(out, "(perlz_call_t *call, void *ud)\n{\n");

        /* 1. Strict C89: ALL local declarations BEFORE first statement */
        if (xs->ret_type != XS_TY_VOID) {
            if (xs->ret_type == XS_TY_STR) {
                fprintf(out, "    const char *RETVAL = NULL;\n");
            } else if (xs->ret_type == XS_TY_F64) {
                fprintf(out, "    double RETVAL = 0.0;\n");
            } else {
                fprintf(out, "    utility_i64_t RETVAL = 0;\n");
            }
        }
        for (i = 0U; i < xs->param_count; i++) {
            const xs_param_t *p = &xs->params[i];
            if (p->type == XS_TY_STR) {
                fprintf(out, "    const char *");
                fwrite(p->name.data, 1U, p->name.len, out);
                fprintf(out, " = NULL;\n    size_t ");
                fwrite(p->name.data, 1U, p->name.len, out);
                fprintf(out, "_len = 0U;\n");
            } else if (p->type == XS_TY_F64) {
                fprintf(out, "    double ");
                fwrite(p->name.data, 1U, p->name.len, out);
                fprintf(out, " = 0.0;\n");
            } else {
                fprintf(out, "    utility_i64_t ");
                fwrite(p->name.data, 1U, p->name.len, out);
                fprintf(out, " = 0;\n");
            }
        }

        /* 2. Unused-parameter suppression + arity & typed unpacking */
        fprintf(out, "    (void)ud;\n");
        fprintf(out, "    if (perlz_call_argc(call) != %luU) {\n",
                (unsigned long)xs->param_count);
        fprintf(out, "        return PERLZ_ERR_TYPE;\n    }\n");

        for (i = 0U; i < xs->param_count; i++) {
            const xs_param_t *p = &xs->params[i];
            if (p->type == XS_TY_STR) {
                fprintf(out, "    if (perlz_call_arg_str(call, %luU, &", (unsigned long)i);
                fwrite(p->name.data, 1U, p->name.len, out);
                fprintf(out, ", &");
                fwrite(p->name.data, 1U, p->name.len, out);
                fprintf(out, "_len) != PERLZ_OK) {\n        return PERLZ_ERR_TYPE;\n    }\n");
                fprintf(out, "    (void)");
                fwrite(p->name.data, 1U, p->name.len, out);
                fprintf(out, "_len;\n");
            } else if (p->type == XS_TY_F64) {
                fprintf(out, "    if (perlz_call_arg_f64(call, %luU, &", (unsigned long)i);
                fwrite(p->name.data, 1U, p->name.len, out);
                fprintf(out, ") != PERLZ_OK) {\n        return PERLZ_ERR_TYPE;\n    }\n");
            } else {
                fprintf(out, "    if (perlz_call_arg_i64(call, %luU, &", (unsigned long)i);
                fwrite(p->name.data, 1U, p->name.len, out);
                fprintf(out, ") != PERLZ_OK) {\n        return PERLZ_ERR_TYPE;\n    }\n");
            }
        }

        /* 3. Nested { ... } block so PREINIT: declarations stay valid C89 */
        fprintf(out, "    {\n");
        if (xs->preinit_body.data != NULL && xs->preinit_body.len > 0U) {
            fwrite(xs->preinit_body.data, 1U, xs->preinit_body.len, out);
            fputc('\n', out);
        }
        if (xs->has_code && xs->code_body.data != NULL && xs->code_body.len > 0U) {
            fwrite(xs->code_body.data, 1U, xs->code_body.len, out);
            fputc('\n', out);
        } else {
            /* Auto-forwarding call to C function c_name(args...) */
            fprintf(out, "        ");
            if (xs->ret_type != XS_TY_VOID) {
                fprintf(out, "RETVAL = ");
            }
            fwrite(xs->c_name.data, 1U, xs->c_name.len, out);
            fputc('(', out);
            for (i = 0U; i < xs->param_count; i++) {
                if (i > 0U) fputs(", ", out);
                fwrite(xs->params[i].name.data, 1U, xs->params[i].name.len, out);
            }
            fprintf(out, ");\n");
        }
        fprintf(out, "    }\n");

        /* 4. Return value via perlz_call_ret_* (NULL-guarded for const char *) */
        if (xs->ret_type == XS_TY_VOID) {
            fprintf(out, "    return perlz_call_ret_undef(call);\n");
        } else if (xs->ret_type == XS_TY_STR) {
            fprintf(out, "    return (RETVAL != NULL) ? perlz_call_ret_str(call, RETVAL, strlen(RETVAL)) : perlz_call_ret_undef(call);\n");
        } else if (xs->ret_type == XS_TY_F64) {
            fprintf(out, "    return perlz_call_ret_f64(call, RETVAL);\n");
        } else {
            fprintf(out, "    return perlz_call_ret_i64(call, RETVAL);\n");
        }
        fprintf(out, "}\n\n");
    }

    /* Registration entrypoint */
    fprintf(out, "utility_i32_t perlz_xs_register_");
    xs_emit_sanitized_ident(out, u->primary_module);
    fprintf(out, "(perlz_prog_t *prog, void *ud)\n{\n");
    fprintf(out, "    utility_i32_t rc;\n");
    for (xs = u->head; xs != NULL; xs = xs->next) {
        /* Always register qualified Pkg::name */
        fprintf(out, "    rc = perlz_prog_register_fn(prog, \"");
        fwrite(xs->pkg_name.data, 1U, xs->pkg_name.len, out);
        fputs("::", out);
        fwrite(xs->exposed_name.data, 1U, xs->exposed_name.len, out);
        fprintf(out, "\", pz_xs_");
        xs_emit_sanitized_ident(out, xs->pkg_name);
        fputc('_', out);
        xs_emit_sanitized_ident(out, xs->exposed_name);
        fprintf(out, ", ud);\n    if (rc != PERLZ_OK) return rc;\n");

        /* Register bare short name ONLY when unambiguous across packages */
        if (xs->short_unique) {
            fprintf(out, "    rc = perlz_prog_register_fn(prog, \"");
            fwrite(xs->exposed_name.data, 1U, xs->exposed_name.len, out);
            fprintf(out, "\", pz_xs_");
            xs_emit_sanitized_ident(out, xs->pkg_name);
            fputc('_', out);
            xs_emit_sanitized_ident(out, xs->exposed_name);
            fprintf(out, ", ud);\n    if (rc != PERLZ_OK) return rc;\n");
        }
    }
    fprintf(out, "    return PERLZ_OK;\n}\n");
}

static char *xs_read_file(const char *path, size_t *out_len) {
    FILE *fp;
    long sz;
    char *buf;
    size_t got;

    fp = fopen(path, "rb");
    if (fp == NULL) {
        return NULL;
    }
    if (fseek(fp, 0L, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    sz = ftell(fp);
    if (sz < 0L || (size_t)sz > CCC_XS_MAX_FILE_BYTES) {
        fclose(fp);
        return NULL;
    }
    rewind(fp);
    buf = (char *)malloc((size_t)sz + 1U);
    if (buf == NULL) {
        fclose(fp);
        return NULL;
    }
    got = ((size_t)sz > 0U) ? fread(buf, 1U, (size_t)sz, fp) : 0U;
    fclose(fp);
    buf[got] = '\0';
    *out_len = got;
    return buf;
}

static int xs_use_color(FILE *out) {
    const char *no_color = getenv("NO_COLOR");
    if (no_color != NULL && no_color[0] != '\0') {
        return 0;
    }
    return isatty(fileno(out)) ? 1 : 0;
}

int ccc_xs_cmd_main(int argc, char **argv) {
    int mode_lex = 0;
    int mode_emit_c = 0;
    int color_out = xs_use_color(stdout);
    int color_err = xs_use_color(stderr);
    const char *c_hi  = color_out ? "\033[1;36m" : "";
    const char *c_blu = color_out ? "\033[1;34m" : "";
    const char *c_wht = color_out ? "\033[1;37m" : "";
    const char *c_rst = color_out ? "\033[0m"    : "";
    const char *e_red = color_err ? "\033[1;31m" : "";
    const char *e_rst = color_err ? "\033[0m"    : "";
    const char *in_path = NULL;
    const char *out_path = NULL;
    char *src = NULL;
    size_t src_len = 0U;
    xs_unit_t u;
    int i;
    int ok;

    for (i = 0; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("%sUsage:%s %sccc_xs%s %s[%s--lex%s | %s--parse%s | %s--emit-c%s [%s-o%s out.c]] <file.xs>%s\n",
                   c_wht, c_rst, c_hi, c_rst, c_wht, c_hi, c_wht, c_hi, c_wht, c_hi, c_wht, c_hi, c_wht, c_rst);
            printf("  %sClean-room .xs parser & perlz_api_abi.h Tier 3 C89 binding generator.%s\n",
                   c_wht, c_rst);
            return 0;
        } else if (strcmp(argv[i], "--lex") == 0) {
            mode_lex = 1;
        } else if (strcmp(argv[i], "--parse") == 0) {
            mode_lex = 0;
            mode_emit_c = 0;
        } else if (strcmp(argv[i], "--emit-c") == 0) {
            mode_emit_c = 1;
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else if (argv[i][0] != '-') {
            in_path = argv[i];
        }
    }

    if (in_path == NULL) {
        fprintf(stderr, "%sccc_xs: missing input .xs file (use --help)%s\n", e_red, e_rst);
        return 1;
    }

    src = xs_read_file(in_path, &src_len);
    if (src == NULL) {
        fprintf(stderr, "%sccc_xs: cannot read '%s'%s\n", e_red, in_path, e_rst);
        return 1;
    }

    if (mode_lex) {
        utility_lexer_t lex;
        utility_lexer_cfg_t lcfg = utility_lexer_cfg_c89();
        utility_token_t tok;
        size_t count = 0U;
        if (utility_lexer_init(&lex, xs_slice_buf(src, src_len), &lcfg, NULL) != UTILITY_SUCCESS) {
            free(src);
            return 1;
        }
        printf("%s===%s %s[ccc_xs --lex]%s %s%s (%lu bytes)%s %s===%s\n",
               c_blu, c_rst, c_hi, c_rst, c_wht, in_path, (unsigned long)src_len, c_rst, c_blu, c_rst);
        while (utility_lexer_next(&lex, &tok, NULL) == UTILITY_SUCCESS && tok.kind != UTILITY_TOK_EOF) {
            count++;
            if (count <= 80U) {
                printf("  %s%4lu:%-3lu%s  %s",
                       c_blu, (unsigned long)tok.line, (unsigned long)tok.col, c_rst, c_wht);
                fwrite(tok.lexeme.data, 1U, tok.lexeme.len, stdout);
                printf("%s\n", c_rst);
            }
        }
        printf("%s===%s %s[ccc_xs]%s %stokens=%lu%s %s===%s\n",
               c_blu, c_rst, c_hi, c_rst, c_wht, (unsigned long)count, c_rst, c_blu, c_rst);
        free(src);
        return 0;
    }

    memset(&u, 0, sizeof(u));
    if (utility_arena_init_heap(&u.arena, 32768U, 4U * 1024U * 1024U) != UTILITY_SUCCESS ||
        utility_intern_init(&u.intern, 0U, 0U) != UTILITY_SUCCESS ||
        utility_symtab_init(&u.pkg_symtab, &u.arena, 64U, 2048U) != UTILITY_SUCCESS ||
        utility_symtab_init(&u.short_symtab, &u.arena, 4U, 2048U) != UTILITY_SUCCESS ||
        utility_diag_bag_init(&u.diags, &u.arena, &u.intern, 64U) != UTILITY_SUCCESS) {
        utility_intern_destroy(&u.intern);
        utility_arena_destroy(&u.arena);
        free(src);
        fprintf(stderr, "%sccc_xs: Layer 0 Gen 2b init failed%s\n", e_red, e_rst);
        return 1;
    }

    (void)utility_intern_cstr(&u.intern, in_path, &u.file_id);
    ok = xs_parse_unit(&u, src, src_len);

    if (!ok) {
        utility_u32_t d;
        utility_u32_t dcnt = utility_diag_bag_count(&u.diags, UTILITY_DIAG_SEV_NOTE);
        for (d = 0U; d < dcnt; d++) {
            char dbuf[512];
            if (utility_diag_bag_format_line(&u.diags, d, dbuf, sizeof(dbuf), NULL) == UTILITY_SUCCESS) {
                fprintf(stderr, "%s%s%s\n", e_red, dbuf, e_rst);
            }
        }
        utility_intern_destroy(&u.intern);
        utility_arena_destroy(&u.arena);
        free(src);
        return 1;
    }

    if (mode_emit_c) {
        FILE *ofp = stdout;
        if (out_path != NULL) {
            ofp = fopen(out_path, "wb");
            if (ofp == NULL) {
                fprintf(stderr, "%sccc_xs: cannot open output '%s'%s\n", e_red, out_path, e_rst);
                utility_intern_destroy(&u.intern);
                utility_arena_destroy(&u.arena);
                free(src);
                return 1;
            }
        }
        xs_emit_c89(&u, ofp);
        if (out_path != NULL) {
            fclose(ofp);
        }
    } else {
        const xs_xsub_t *xs;
        printf("%s===%s %s[ccc_xs --parse]%s %s%s (%lu bytes)%s %s===%s\n",
               c_blu, c_rst, c_hi, c_rst, c_wht, in_path, (unsigned long)src_len, c_rst, c_blu, c_rst);
        for (xs = u.head; xs != NULL; xs = xs->next) {
            printf("  %s%4lu:%-3lu%s  %sXSUB%s       %s",
                   c_blu, (unsigned long)xs->line, (unsigned long)xs->col, c_rst,
                   c_hi, c_rst, c_wht);
            fwrite(xs->pkg_name.data, 1U, xs->pkg_name.len, stdout);
            printf("%s::%s", c_hi, c_wht);
            fwrite(xs->exposed_name.data, 1U, xs->exposed_name.len, stdout);
            printf("%s %s->%s %s%s%s %s(params=%lu%s)%s\n",
                   c_rst, c_blu, c_rst, c_hi, xs_type_name(xs->ret_type), c_rst,
                   c_wht, (unsigned long)xs->param_count,
                   xs->short_unique ? "" : ", qualified-only", c_rst);
        }
        printf("%s===%s %s[ccc_xs summary]%s %spackages=%lu | xsubs=%lu | syms=%lu | errors=0%s %s===%s\n",
               c_blu, c_rst, c_hi, c_rst, c_wht,
               (unsigned long)u.pkg_count,
               (unsigned long)u.xsub_count,
               (unsigned long)utility_intern_count(&u.intern),
               c_rst, c_blu, c_rst);
    }

    utility_intern_destroy(&u.intern);
    utility_arena_destroy(&u.arena);
    free(src);
    return 0;
}
