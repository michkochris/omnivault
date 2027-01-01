/******************************************************************************
- Filename:    utility_xs_parser.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room Dual-Mode `.xs` Parser backed by real
               `ccc_pp` + `ccc_c` C89 preamble harvesting and signature parsing.
               Enforces hard legacy Perl 5 pitfall rejections ([NEG-01]..[NEG-04]).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utility_xs_parser.h"
#include "utility_scanner.h"
#include "utility_lexer.h"

/* --- ASCII Helpers (zero <ctype.h>) --- */
static int xsp_is_space(unsigned char c) {
    return (c == ' ' || c == '\t' || c == '\r' || c == '\n') ? 1 : 0;
}

static int xsp_is_ident_start(unsigned char c) {
    return ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') ? 1 : 0;
}

static int xsp_is_ident_char(unsigned char c) {
    return (xsp_is_ident_start(c) || (c >= '0' && c <= '9')) ? 1 : 0;
}

static utility_slice_t xsp_slice(const char *p, size_t n) {
    utility_slice_t s;
    s.data = (n > 0U) ? p : NULL;
    s.len = n;
    return s;
}

static utility_slice_t xsp_trim(utility_slice_t s) {
    size_t a = 0U;
    size_t b = s.len;
    while (a < b && xsp_is_space((unsigned char)s.data[a])) a++;
    while (b > a && xsp_is_space((unsigned char)s.data[b - 1U])) b--;
    s.data = (b > a) ? (s.data + a) : NULL;
    s.len = b - a;
    return s;
}

static int xsp_eq(utility_slice_t s, const char *cstr) {
    size_t n = strlen(cstr);
    return (s.len == n && (n == 0U || memcmp(s.data, cstr, n) == 0)) ? 1 : 0;
}

static int xsp_starts(utility_slice_t s, const char *pfx) {
    size_t n = strlen(pfx);
    return (s.len >= n && (n == 0U || memcmp(s.data, pfx, n) == 0)) ? 1 : 0;
}

/* ============================================================================
 * Mandatory Legacy Perl 5 Pitfall Guardrail Scanner ([NEG-01]..[NEG-03])
 * Uses utility_lexer (C89 mode) so comments and string literals are ignored.
 * ============================================================================ */
static int xsp_is_forbidden_context_macro(utility_slice_t lx) {
    static const char *const k_ctx[] = {
        "pTHX", "pTHX_", "aTHX", "aTHX_", "dTHX", "PERL_GET_THX"
    };
    size_t i;
    for (i = 0U; i < sizeof(k_ctx) / sizeof(k_ctx[0]); i++) {
        if (xsp_eq(lx, k_ctx[i])) return 1;
    }
    return 0;
}

static int xsp_is_forbidden_stack_macro(utility_slice_t lx) {
    static const char *const k_stk[] = {
        "dSP", "dMARK", "dITEMS", "dXSARGS", "PUTBACK", "SPAGAIN", "EXTEND",
        "PUSHs", "XPUSHs", "mPUSH", "mPUSHs", "mPUSHi", "mPUSHu", "mPUSHn", "mPUSHp",
        "XSRETURN", "XSRETURN_IV", "XSRETURN_NV", "XSRETURN_PV",
        "XSRETURN_UNDEF", "XSRETURN_EMPTY", "PPCODE"
    };
    size_t i;
    for (i = 0U; i < sizeof(k_stk) / sizeof(k_stk[0]); i++) {
        if (xsp_eq(lx, k_stk[i])) return 1;
    }
    return 0;
}

static int xsp_is_forbidden_raw_struct(utility_slice_t lx) {
    static const char *const k_raw[] = {
        "SV", "AV", "HV", "CV", "GV",
        "SvPVX", "SvPV_nolen", "SvPV", "SvIV", "SvNV",
        "SvFLAGS", "SvREFCNT", "SvREFCNT_inc", "SvREFCNT_dec",
        "SvUTF8", "SvGETMAGIC", "SvSETMAGIC",
        "newSViv", "newSVnv", "newSVpv", "newSVpvn", "MAGIC"
    };
    size_t i;
    for (i = 0U; i < sizeof(k_raw) / sizeof(k_raw[0]); i++) {
        if (xsp_eq(lx, k_raw[i])) return 1;
    }
    return 0;
}

static void xsp_scan_legacy_guardrails(ccc_xs_unit_t *u, const char *src, size_t src_len) {
    utility_lexer_t lex;
    utility_lexer_cfg_t lcfg;
    utility_token_t tok;
    utility_token_t next_tok;

    lcfg = utility_lexer_cfg_c89();
    if (utility_lexer_init(&lex, xsp_slice(src, src_len), &lcfg, NULL) != UTILITY_SUCCESS) {
        return;
    }

    for (;;) {
        if (utility_lexer_next(&lex, &tok, NULL) != UTILITY_SUCCESS) break;
        if (tok.kind == UTILITY_TOK_EOF) break;

        if (xsp_eq(tok.lexeme, "#")) {
            if (utility_lexer_peek(&lex, &next_tok, NULL) == UTILITY_SUCCESS &&
                next_tok.kind == UTILITY_TOK_IDENT && xsp_eq(next_tok.lexeme, "include")) {
                utility_token_t hdr;
                (void)utility_lexer_next(&lex, &next_tok, NULL);
                if (utility_lexer_peek(&lex, &hdr, NULL) == UTILITY_SUCCESS) {
                    if (xsp_eq(hdr.lexeme, "\"EXTERN.h\"") || xsp_eq(hdr.lexeme, "\"perl.h\"") ||
                        xsp_eq(hdr.lexeme, "\"XSUB.h\"") || xsp_eq(hdr.lexeme, "EXTERN.h") ||
                        xsp_eq(hdr.lexeme, "perl.h") || xsp_eq(hdr.lexeme, "XSUB.h")) {
                        (void)utility_diag_bag_emit(
                            &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3101U, u->file_id,
                            (utility_u32_t)hdr.line, (utility_u32_t)hdr.col, (utility_u32_t)hdr.lexeme.len,
                            UTILITY_DIAG_NO_PARENT,
                            "[NEG-03] legacy Perl 5 header rejected; target perlz_xs_interface.h Tier 3 ABI",
                            NULL
                        );
                    }
                }
            }
            continue;
        }

        if (tok.kind != UTILITY_TOK_IDENT) continue;

        if (xsp_is_forbidden_context_macro(tok.lexeme)) {
            (void)utility_diag_bag_emit(
                &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3102U, u->file_id,
                (utility_u32_t)tok.line, (utility_u32_t)tok.col, (utility_u32_t)tok.lexeme.len,
                UTILITY_DIAG_NO_PARENT,
                "[NEG-01] legacy Perl 5 thread-context macro (pTHX/aTHX/dTHX) rejected",
                NULL
            );
        } else if (xsp_eq(tok.lexeme, "ST")) {
            if (utility_lexer_peek(&lex, &next_tok, NULL) == UTILITY_SUCCESS &&
                xsp_eq(next_tok.lexeme, "(")) {
                (void)utility_diag_bag_emit(
                    &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3103U, u->file_id,
                    (utility_u32_t)tok.line, (utility_u32_t)tok.col, 2U,
                    UTILITY_DIAG_NO_PARENT,
                    "[NEG-02] legacy Perl 5 stack macro ST(n) rejected; use typed C89 parameters",
                    NULL
                );
            }
        } else if (xsp_is_forbidden_stack_macro(tok.lexeme)) {
            (void)utility_diag_bag_emit(
                &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3104U, u->file_id,
                (utility_u32_t)tok.line, (utility_u32_t)tok.col, (utility_u32_t)tok.lexeme.len,
                UTILITY_DIAG_NO_PARENT,
                "[NEG-02] legacy Perl 5 raw stack/PPCODE/XSRETURN macro rejected",
                NULL
            );
        } else if (xsp_eq(tok.lexeme, "croak")) {
            if (utility_lexer_peek(&lex, &next_tok, NULL) == UTILITY_SUCCESS &&
                xsp_eq(next_tok.lexeme, "(")) {
                (void)utility_diag_bag_emit(
                    &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3105U, u->file_id,
                    (utility_u32_t)tok.line, (utility_u32_t)tok.col, 5U,
                    UTILITY_DIAG_NO_PARENT,
                    "[NEG-03] legacy Perl 5 croak() (longjmp) rejected; return perlz_status_t error",
                    NULL
                );
            }
        } else if (xsp_is_forbidden_raw_struct(tok.lexeme)) {
            (void)utility_diag_bag_emit(
                &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3106U, u->file_id,
                (utility_u32_t)tok.line, (utility_u32_t)tok.col, (utility_u32_t)tok.lexeme.len,
                UTILITY_DIAG_NO_PARENT,
                "[NEG-03] legacy Perl 5 raw SV/AV/HV/Sv* internal symbol rejected",
                NULL
            );
        }
    }
}

/* ============================================================================
 * Lifecycle
 * ============================================================================ */
utility_error_t ccc_xs_unit_init(ccc_xs_unit_t *u, const ccc_pp_cfg_t *pp_cfg) {
    utility_error_t rc;
    if (u == NULL) return UTILITY_ERROR_INVALID_INPUT;
    memset(u, 0, sizeof(*u));

    rc = ccc_pp_init(&u->pp, pp_cfg);
    if (rc != UTILITY_SUCCESS) return rc;

    rc = ccc_c89_init(&u->c89, &u->pp.arena, &u->pp.intern, &u->pp.diag);
    if (rc != UTILITY_SUCCESS) {
        ccc_pp_destroy(&u->pp);
        return rc;
    }

    rc = utility_symtab_init(&u->pkg_symtab, &u->pp.arena, 64U, 1024U);
    if (rc != UTILITY_SUCCESS) {
        ccc_c89_destroy(&u->c89);
        ccc_pp_destroy(&u->pp);
        return rc;
    }

    ccc_xs_typemap_init(&u->typemap);
    return UTILITY_SUCCESS;
}

void ccc_xs_unit_destroy(ccc_xs_unit_t *u) {
    if (u == NULL) return;
    ccc_c89_destroy(&u->c89);
    ccc_pp_destroy(&u->pp);
    memset(u, 0, sizeof(*u));
}

/* ============================================================================
 * Line Scanner & Directive Helpers
 * ============================================================================ */
typedef struct {
    utility_slice_t raw;
    utility_u32_t   line_no;
} xsp_line_t;

static int xsp_read_line(utility_scan_t *sc, xsp_line_t *out) {
    size_t start;
    unsigned char ch = 0U;

    if (utility_scan_eof(sc)) return 0;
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

static int xsp_parse_module_line(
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

    if (utility_scan_init(&sc, line) != UTILITY_SUCCESS) return 0;
    (void)utility_scan_skip_hspace(&sc);
    if (!utility_scan_match_cstr(&sc, "MODULE")) return 0;
    (void)utility_scan_init(&sc, line);

    while (!utility_scan_eof(&sc)) {
        size_t ks;
        size_t vs;
        (void)utility_scan_skip_hspace(&sc);
        if (utility_scan_eof(&sc)) break;
        ks = sc.pos;
        while (utility_scan_peek(&sc, &ch) && xsp_is_ident_char(ch)) {
            (void)utility_scan_next(&sc, NULL);
        }
        (void)utility_scan_slice_from(&sc, ks, &key);
        (void)utility_scan_skip_hspace(&sc);
        if (!utility_scan_match_byte(&sc, (unsigned char)'=')) return 0;
        (void)utility_scan_skip_hspace(&sc);
        vs = sc.pos;
        while (utility_scan_peek(&sc, &ch) && !xsp_is_space(ch)) {
            (void)utility_scan_next(&sc, NULL);
        }
        (void)utility_scan_slice_from(&sc, vs, &val);
        if (xsp_eq(key, "MODULE")) {
            *out_mod = val;
            got_mod = 1;
        } else if (xsp_eq(key, "PACKAGE")) {
            *out_pkg = val;
        } else if (xsp_eq(key, "PREFIX")) {
            *out_pfx = val;
        }
    }
    if (got_mod && out_pkg->len == 0U) *out_pkg = *out_mod;
    return got_mod;
}

/* Parse a synthesized C89 prototype string using real ccc_pp + ccc_c89 */
static int xsp_parse_c89_sig(
    ccc_xs_unit_t *u,
    const char *proto_buf,
    size_t proto_len,
    utility_u32_t line_no,
    ccc_xs_xsub_t *xs
) {
    utility_sym_id_t fn_id = UTILITY_SYM_INVALID;
    ccc_c89_type_t *fn_ty = NULL;
    ccc_c89_param_t *pm;
    utility_u32_t idx = 0U;
    utility_error_t rc;
    utility_slice_t fn_slice;

    u->pp.output.count = 0U;
    rc = ccc_pp_run_mem(&u->pp, u->source_path, xsp_slice(proto_buf, proto_len));
    if (rc != UTILITY_SUCCESS || utility_diag_bag_has_errors(&u->pp.diag)) {
        return 0;
    }

    rc = ccc_c89_parse_single_decl_from_pp(
        &u->c89, u->pp.output.items, u->pp.output.count, &fn_id, &fn_ty
    );
    if (rc != UTILITY_SUCCESS || fn_ty == NULL || fn_ty->kind != C89_TY_FUNC) {
        (void)utility_diag_bag_emit(
            &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3201U, u->file_id,
            line_no, 1U, 1U, UTILITY_DIAG_NO_PARENT,
            "failed to parse XSUB signature via C89 frontend", NULL
        );
        return 0;
    }

    if (fn_id == UTILITY_SYM_INVALID) {
        (void)utility_diag_bag_emit(
            &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3202U, u->file_id,
            line_no, 1U, 1U, UTILITY_DIAG_NO_PARENT,
            "missing XSUB function identifier in signature", NULL
        );
        return 0;
    }

    if (utility_intern_get(&u->pp.intern, fn_id, &fn_slice) != UTILITY_SUCCESS) {
        return 0;
    }
    xs->c_name = fn_slice;
    xs->exposed_name = fn_slice;
    if (xs->prefix.len > 0U && fn_slice.len > xs->prefix.len &&
        memcmp(fn_slice.data, xs->prefix.data, xs->prefix.len) == 0) {
        xs->exposed_name.data = fn_slice.data + xs->prefix.len;
        xs->exposed_name.len = fn_slice.len - xs->prefix.len;
    }

    xs->ret_c89_type = fn_ty->base;
    if (ccc_xs_typemap_resolve(&u->typemap, &u->pp.intern, xs->ret_c89_type, 1, &xs->ret_resolved) != UTILITY_SUCCESS) {
        (void)utility_diag_bag_emit(
            &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3203U, u->file_id,
            line_no, 1U, 1U, UTILITY_DIAG_NO_PARENT,
            "unsupported XSUB return type for Tier 3 typemap", NULL
        );
        return 0;
    }

    for (pm = fn_ty->params; pm != NULL; pm = pm->next) {
        utility_slice_t pname = utility_slice_empty();
        if (idx >= CCC_XS_V2_MAX_PARAMS) {
            (void)utility_diag_bag_emit(
                &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3204U, u->file_id,
                line_no, 1U, 1U, UTILITY_DIAG_NO_PARENT,
                "XSUB exceeds maximum parameter count (16)", NULL
            );
            return 0;
        }
        if (pm->name_id == UTILITY_SYM_INVALID) {
            char gen[32];
            utility_sym_id_t gid = UTILITY_SYM_INVALID;
            (void)snprintf(gen, sizeof(gen), "arg%lu", (unsigned long)idx);
            (void)utility_intern_cstr(&u->pp.intern, gen, &gid);
            (void)utility_intern_get(&u->pp.intern, gid, &pname);
        } else {
            (void)utility_intern_get(&u->pp.intern, pm->name_id, &pname);
        }
        xs->params[idx].name = pname;
        xs->params[idx].c89_type = pm->type;
        if (ccc_xs_typemap_resolve(&u->typemap, &u->pp.intern, pm->type, 0, &xs->params[idx].resolved) != UTILITY_SUCCESS) {
            (void)utility_diag_bag_emit(
                &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3205U, u->file_id,
                line_no, 1U, 1U, UTILITY_DIAG_NO_PARENT,
                "unsupported XSUB parameter type for Tier 3 typemap", NULL
            );
            return 0;
        }
        idx++;
    }
    xs->param_count = idx;
    return 1;
}

/* Flush any active indented body section (PREINIT/INIT/CODE/CLEANUP/BOOT/FINI) */
typedef enum {
    SEC_NONE = 0,
    SEC_PREINIT,
    SEC_INIT,
    SEC_CODE,
    SEC_OUTPUT,
    SEC_CLEANUP,
    SEC_BOOT,
    SEC_FINI,
    SEC_CLASSIC_PARAMS
} xsp_sec_t;

typedef struct {
    utility_slice_t ret_line;
    utility_slice_t sig_line;
    utility_u32_t   line_no;
    utility_slice_t param_decls[CCC_XS_V2_MAX_PARAMS];
    utility_u32_t   param_decl_count;
} xsp_pending_classic_t;

static int xsp_finalize_classic_xsub(
    ccc_xs_unit_t *u,
    ccc_xs_xsub_t *xs,
    const xsp_pending_classic_t *pc
) {
    char proto[2048];
    size_t pos = 0U;
    const char *lp = NULL;
    const char *rp = NULL;
    size_t i;

    for (i = 0U; i < pc->sig_line.len; i++) {
        if (pc->sig_line.data[i] == '(' && lp == NULL) lp = pc->sig_line.data + i;
        if (pc->sig_line.data[i] == ')') rp = pc->sig_line.data + i;
    }
    if (lp == NULL || rp == NULL || rp <= lp) return 0;

    if (pc->param_decl_count > 0U) {
        /* Build ANSI prototype: <ret> <name>(<decl0>, <decl1>, ...); */
        size_t name_len = (size_t)(lp - pc->sig_line.data);
        int n = snprintf(proto, sizeof(proto), "%.*s %.*s(",
                         (int)pc->ret_line.len, pc->ret_line.data,
                         (int)name_len, pc->sig_line.data);
        if (n < 0 || (size_t)n >= sizeof(proto)) return 0;
        pos = (size_t)n;
        for (i = 0U; i < (size_t)pc->param_decl_count; i++) {
            utility_slice_t d = xsp_trim(pc->param_decls[i]);
            if (d.len > 0U && d.data[d.len - 1U] == ';') d.len--;
            d = xsp_trim(d);
            if (i > 0U && pos + 2U < sizeof(proto)) {
                proto[pos++] = ',';
                proto[pos++] = ' ';
            }
            if (pos + d.len + 4U >= sizeof(proto)) return 0;
            memcpy(proto + pos, d.data, d.len);
            pos += d.len;
        }
        proto[pos++] = ')';
        proto[pos++] = ';';
        proto[pos] = '\0';
    } else {
        /* Build ANSI prototype directly: <ret> <sig_line>; */
        int n = snprintf(proto, sizeof(proto), "%.*s %.*s;",
                         (int)pc->ret_line.len, pc->ret_line.data,
                         (int)pc->sig_line.len, pc->sig_line.data);
        if (n < 0 || (size_t)n >= sizeof(proto)) return 0;
        pos = (size_t)n;
    }

    return xsp_parse_c89_sig(u, proto, pos, pc->line_no, xs);
}

static int xsp_register_xsub_in_pkg(ccc_xs_unit_t *u, ccc_xs_xsub_t *xs) {
    utility_sym_id_t eid = UTILITY_SYM_INVALID;
    utility_sym_entry_t sent;

    if (utility_intern_slice(&u->pp.intern, xs->exposed_name, &eid) != UTILITY_SUCCESS) {
        return 0;
    }
    memset(&sent, 0, sizeof(sent));
    sent.sym_id = eid;
    sent.ns = UTILITY_SYM_NS_ORDINARY;
    sent.kind = 1U;
    sent.line = xs->line;
    sent.col = 1U;
    sent.user_ptr = xs;

    if (utility_symtab_define(&u->pkg_symtab, &sent) != UTILITY_SUCCESS) {
        (void)utility_diag_bag_emit(
            &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3206U, u->file_id,
            xs->line, 1U, (utility_u32_t)xs->exposed_name.len, UTILITY_DIAG_NO_PARENT,
            "duplicate XSUB name in same PACKAGE scope (after PREFIX stripping)", NULL
        );
        return 0;
    }
    if (u->tail == NULL) {
        u->head = u->tail = xs;
    } else {
        u->tail->next = xs;
        u->tail = xs;
    }
    u->xsub_count++;
    return 1;
}

static void xsp_flush_section(
    ccc_xs_unit_t *u,
    ccc_xs_xsub_t *cur_xsub,
    xsp_sec_t *sec,
    const char *src,
    size_t *sec_start,
    size_t *sec_end,
    xsp_pending_classic_t *pc,
    int *pc_active
) {
    if (*sec == SEC_CLASSIC_PARAMS && *pc_active && cur_xsub != NULL) {
        if (xsp_finalize_classic_xsub(u, cur_xsub, pc)) {
            (void)xsp_register_xsub_in_pkg(u, cur_xsub);
        }
        *pc_active = 0;
    } else if (*sec_end > *sec_start) {
        utility_slice_t body = xsp_slice(src + *sec_start, *sec_end - *sec_start);
        if (*sec == SEC_BOOT) {
            u->boot_body = body;
            u->has_boot = 1;
        } else if (*sec == SEC_FINI) {
            u->fini_body = body;
            u->has_fini = 1;
        } else if (cur_xsub != NULL) {
            if (*sec == SEC_PREINIT) cur_xsub->preinit_body = body;
            else if (*sec == SEC_INIT) cur_xsub->init_body = body;
            else if (*sec == SEC_CODE) cur_xsub->code_body = body;
            else if (*sec == SEC_CLEANUP) cur_xsub->cleanup_body = body;
        }
    }
    *sec = SEC_NONE;
    *sec_start = 0U;
    *sec_end = 0U;
}

/* Check if a non-indented line has both a return type AND name(...) on one line */
static int xsp_looks_single_line_sig(utility_slice_t line) {
    const char *lp = NULL;
    const char *rp = NULL;
    size_t i;
    size_t before_lp;
    int tokens_before = 0;
    int in_word = 0;

    for (i = 0U; i < line.len; i++) {
        if (line.data[i] == '(' && lp == NULL) lp = line.data + i;
        if (line.data[i] == ')') rp = line.data + i;
    }
    if (lp == NULL || rp == NULL || rp <= lp) return 0;

    before_lp = (size_t)(lp - line.data);
    for (i = 0U; i < before_lp; i++) {
        unsigned char c = (unsigned char)line.data[i];
        if (xsp_is_ident_char(c)) {
            if (!in_word) { tokens_before++; in_word = 1; }
        } else if (c == '*') {
            tokens_before++;
            in_word = 0;
        } else {
            in_word = 0;
        }
    }
    return (tokens_before >= 2) ? 1 : 0;
}

static int xsp_has_parens(utility_slice_t line) {
    const char *lp = NULL;
    const char *rp = NULL;
    size_t i;
    for (i = 0U; i < line.len; i++) {
        if (line.data[i] == '(' && lp == NULL) lp = line.data + i;
        if (line.data[i] == ')') rp = line.data + i;
    }
    return (lp != NULL && rp != NULL && rp > lp) ? 1 : 0;
}

static int xsp_is_section_keyword(utility_slice_t trimmed, xsp_sec_t *out_sec) {
    if (xsp_eq(trimmed, "PREINIT:")) { *out_sec = SEC_PREINIT; return 1; }
    if (xsp_eq(trimmed, "INIT:"))    { *out_sec = SEC_INIT;    return 1; }
    if (xsp_eq(trimmed, "CODE:"))    { *out_sec = SEC_CODE;    return 1; }
    if (xsp_eq(trimmed, "OUTPUT:"))  { *out_sec = SEC_OUTPUT;  return 1; }
    if (xsp_eq(trimmed, "CLEANUP:")) { *out_sec = SEC_CLEANUP; return 1; }
    if (xsp_eq(trimmed, "BOOT:"))    { *out_sec = SEC_BOOT;    return 1; }
    if (xsp_eq(trimmed, "FINI:"))    { *out_sec = SEC_FINI;    return 1; }
    return 0;
}

utility_error_t ccc_xs_unit_parse_mem(
    ccc_xs_unit_t *u,
    const char *src,
    size_t src_len,
    const char *filename
) {
    utility_scan_t sc;
    xsp_line_t ln;
    int in_xs = 0;
    utility_slice_t cur_mod = utility_slice_empty();
    utility_slice_t cur_pkg = utility_slice_empty();
    utility_slice_t cur_pfx = utility_slice_empty();
    ccc_xs_xsub_t *cur_xsub = NULL;
    xsp_sec_t sec = SEC_NONE;
    size_t sec_start = 0U;
    size_t sec_end = 0U;
    int have_pending_ret = 0;
    utility_slice_t pending_ret_line = utility_slice_empty();
    utility_u32_t pending_ret_lineno = 0U;
    xsp_pending_classic_t pc;
    int pc_active = 0;

    if (u == NULL || (src == NULL && src_len > 0U)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    (void)utility_defensive_secure_strcpy(
        u->source_path, sizeof(u->source_path),
        (filename != NULL && filename[0] != '\0') ? filename : "<input.xs>"
    );
    (void)utility_intern_cstr(&u->pp.intern, u->source_path, &u->file_id);
    memset(&pc, 0, sizeof(pc));

    /* 1. Mandatory Legacy Perl 5 Pitfall Guardrails across full source */
    xsp_scan_legacy_guardrails(u, src, src_len);

    if (utility_scan_init(&sc, xsp_slice(src, src_len)) != UTILITY_SUCCESS) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    /* 2. Two-mode line scan: Mode A (C89 preamble) -> Mode B (XS directives) */
    while (xsp_read_line(&sc, &ln)) {
        utility_slice_t trimmed = xsp_trim(ln.raw);
        xsp_sec_t next_sec = SEC_NONE;
        int is_indented = (ln.raw.len > 0U && (ln.raw.data[0] == ' ' || ln.raw.data[0] == '\t')) ? 1 : 0;

        /* Detect MODULE = ... directive */
        if (!is_indented && xsp_starts(trimmed, "MODULE")) {
            utility_slice_t m, p, x;
            if (xsp_parse_module_line(trimmed, &m, &p, &x)) {
                xsp_flush_section(u, cur_xsub, &sec, src, &sec_start, &sec_end, &pc, &pc_active);
                cur_xsub = NULL;
                have_pending_ret = 0;

                if (!in_xs) {
                    size_t pre_end = (size_t)(ln.raw.data - src);
                    u->preamble = xsp_slice(src, pre_end);
                    u->primary_module = m;
                    in_xs = 1;

                    /* Harvest Mode A C89 preamble via real ccc_pp + ccc_c89 */
                    if (u->preamble.len > 0U) {
                        u->pp.output.count = 0U;
                        if (ccc_pp_run_mem(&u->pp, u->source_path, u->preamble) == UTILITY_SUCCESS &&
                            !utility_diag_bag_has_errors(&u->pp.diag)) {
                            (void)ccc_c89_harvest_decls(&u->c89, u->pp.output.items, u->pp.output.count);
                        }
                    }
                } else if (utility_symtab_depth(&u->pkg_symtab) > 0U) {
                    (void)utility_symtab_pop_scope(&u->pkg_symtab);
                }

                if (utility_symtab_push_scope(&u->pkg_symtab) != UTILITY_SUCCESS) {
                    (void)utility_diag_bag_emit(
                        &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3207U, u->file_id,
                        ln.line_no, 1U, 6U, UTILITY_DIAG_NO_PARENT,
                        "too many PACKAGE scopes in .xs file", NULL
                    );
                    return UTILITY_ERROR_SIZE_LIMIT;
                }
                cur_mod = m;
                cur_pkg = p;
                cur_pfx = x;
                u->pkg_count++;
                continue;
            }
        }

        if (!in_xs) continue;

        /* Section headers (PREINIT:/INIT:/CODE:/OUTPUT:/CLEANUP:/BOOT:/FINI:) */
        if (xsp_is_section_keyword(trimmed, &next_sec)) {
            if (next_sec == SEC_BOOT || next_sec == SEC_FINI) {
                xsp_flush_section(u, cur_xsub, &sec, src, &sec_start, &sec_end, &pc, &pc_active);
                cur_xsub = NULL;
                have_pending_ret = 0;
                sec = next_sec;
                continue;
            }
            if (cur_xsub != NULL) {
                xsp_flush_section(u, cur_xsub, &sec, src, &sec_start, &sec_end, &pc, &pc_active);
                sec = next_sec;
                if (next_sec == SEC_CODE) cur_xsub->has_code = 1;
                continue;
            }
        }

        /* Collect indented body lines for active section */
        if (sec != SEC_NONE && (trimmed.len == 0U || is_indented)) {
            if (sec == SEC_CLASSIC_PARAMS) {
                if (trimmed.len > 0U && pc.param_decl_count < CCC_XS_V2_MAX_PARAMS) {
                    pc.param_decls[pc.param_decl_count++] = trimmed;
                }
            } else if (sec == SEC_OUTPUT) {
                if (xsp_eq(trimmed, "RETVAL") && cur_xsub != NULL) {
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

        /* Non-indented line ends previous indented section */
        if (sec != SEC_NONE) {
            xsp_flush_section(u, cur_xsub, &sec, src, &sec_start, &sec_end, &pc, &pc_active);
        }

        if (trimmed.len == 0U || trimmed.data[0] == '#') continue;
        if (xsp_starts(trimmed, "PROTOTYPES:")) continue;

        /* Option A: ANSI single-line signature (`int64_t add_i64(int64_t a, int64_t b)`) */
        if (!have_pending_ret && xsp_looks_single_line_sig(trimmed)) {
            void *raw_xs = NULL;
            ccc_xs_xsub_t *xs;
            char proto[2048];
            int n;

            if (u->xsub_count >= CCC_XS_V2_MAX_XSUBS) return UTILITY_ERROR_SIZE_LIMIT;
            if (utility_arena_calloc(&u->pp.arena, 1U, sizeof(ccc_xs_xsub_t), &raw_xs) != UTILITY_SUCCESS) {
                return UTILITY_ERROR_MEMORY_ALLOCATION;
            }
            xs = (ccc_xs_xsub_t *)raw_xs;
            xs->module_name = cur_mod;
            xs->pkg_name = cur_pkg;
            xs->prefix = cur_pfx;
            xs->line = ln.line_no;
            xs->col = 1U;

            n = snprintf(proto, sizeof(proto), "%.*s;", (int)trimmed.len, trimmed.data);
            if (n > 0 && (size_t)n < sizeof(proto) &&
                xsp_parse_c89_sig(u, proto, (size_t)n, ln.line_no, xs)) {
                (void)xsp_register_xsub_in_pkg(u, xs);
                cur_xsub = xs;
            } else {
                cur_xsub = NULL;
            }
            continue;
        }

        /* Option B: Classic two-line XS signature */
        if (!have_pending_ret) {
            have_pending_ret = 1;
            pending_ret_line = trimmed;
            pending_ret_lineno = ln.line_no;
            cur_xsub = NULL;
            continue;
        }

        if (have_pending_ret && xsp_has_parens(trimmed)) {
            void *raw_xs = NULL;
            ccc_xs_xsub_t *xs;

            if (u->xsub_count >= CCC_XS_V2_MAX_XSUBS) return UTILITY_ERROR_SIZE_LIMIT;
            if (utility_arena_calloc(&u->pp.arena, 1U, sizeof(ccc_xs_xsub_t), &raw_xs) != UTILITY_SUCCESS) {
                return UTILITY_ERROR_MEMORY_ALLOCATION;
            }
            xs = (ccc_xs_xsub_t *)raw_xs;
            xs->module_name = cur_mod;
            xs->pkg_name = cur_pkg;
            xs->prefix = cur_pfx;
            xs->line = ln.line_no;
            xs->col = 1U;

            memset(&pc, 0, sizeof(pc));
            pc.ret_line = pending_ret_line;
            pc.sig_line = trimmed;
            pc.line_no = pending_ret_lineno;
            pc_active = 1;
            cur_xsub = xs;
            sec = SEC_CLASSIC_PARAMS;
            have_pending_ret = 0;
            continue;
        }

        have_pending_ret = 0;
    }

    /* Flush trailing section at EOF */
    xsp_flush_section(u, cur_xsub, &sec, src, &sec_start, &sec_end, &pc, &pc_active);

    if (!in_xs) {
        (void)utility_diag_bag_emit(
            &u->pp.diag, UTILITY_DIAG_SEV_ERROR, 3208U, u->file_id,
            1U, 1U, 1U, UTILITY_DIAG_NO_PARENT,
            "missing required 'MODULE = ...' directive in .xs file", NULL
        );
    }

    return utility_diag_bag_has_errors(&u->pp.diag) ? UTILITY_ERROR_INVALID_INPUT : UTILITY_SUCCESS;
}
