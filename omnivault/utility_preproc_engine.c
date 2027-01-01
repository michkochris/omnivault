/******************************************************************************
- Filename:    utility_preproc_engine.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room ANSI C89 Preprocessor Driver (Translation
               Phase 4: directives, #if/#elif expression evaluator with C89
               signed/unsigned long promotion & short-circuiting, #include
               stack, #line remapping, #error/#pragma, and ccc_pp CLI).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_preproc_engine.h"

ccc_pp_cfg_t ccc_pp_cfg_default(void) {
    ccc_pp_cfg_t cfg;
    cfg.flags = CCC_PP_FLAG_NONE;
    cfg.max_include_depth = CCC_PP_MAX_INCLUDE_DEPTH;
    cfg.max_if_depth = CCC_PP_MAX_IF_DEPTH;
    cfg.max_macro_depth = CCC_PP_MAX_MACRO_DEPTH;
    cfg.max_token_budget = CCC_PP_DEFAULT_TOKEN_BUDGET;
    cfg.date_override = NULL;
    cfg.time_override = NULL;
    return cfg;
}

utility_error_t ccc_pp_init(ccc_pp_ctx_t *ctx, const ccc_pp_cfg_t *cfg) {
    utility_error_t rc;
    ccc_pp_cfg_t eff;
    if (!ctx) return UTILITY_ERROR_NULL_POINTER;
    memset(ctx, 0, sizeof(*ctx));
    eff = cfg ? *cfg : ccc_pp_cfg_default();
    if (eff.max_include_depth == 0U || eff.max_include_depth > CCC_PP_MAX_INCLUDE_DEPTH) {
        eff.max_include_depth = CCC_PP_MAX_INCLUDE_DEPTH;
    }
    if (eff.max_if_depth == 0U || eff.max_if_depth > CCC_PP_MAX_IF_DEPTH) {
        eff.max_if_depth = CCC_PP_MAX_IF_DEPTH;
    }
    if (eff.max_macro_depth == 0U || eff.max_macro_depth > CCC_PP_MAX_MACRO_DEPTH) {
        eff.max_macro_depth = CCC_PP_MAX_MACRO_DEPTH;
    }
    if (eff.max_token_budget == 0U) {
        eff.max_token_budget = CCC_PP_DEFAULT_TOKEN_BUDGET;
    }
    ctx->cfg = eff;

    rc = utility_arena_init_heap(&ctx->arena, 65536U, 64U * 1024U * 1024U);
    if (rc != UTILITY_SUCCESS) return rc;

    rc = utility_intern_init(&ctx->intern, 256U, 16U * 1024U * 1024U);
    if (rc != UTILITY_SUCCESS) {
        utility_arena_destroy(&ctx->arena);
        return rc;
    }

    rc = utility_diag_bag_init(&ctx->diag, &ctx->arena, &ctx->intern, 128U);
    if (rc != UTILITY_SUCCESS) {
        utility_intern_destroy(&ctx->intern);
        utility_arena_destroy(&ctx->arena);
        return rc;
    }

    rc = ccc_pp_macros_init(
        &ctx->macros,
        &ctx->arena,
        &ctx->intern,
        &ctx->diag,
        eff.flags,
        eff.date_override,
        eff.time_override
    );
    if (rc != UTILITY_SUCCESS) {
        utility_intern_destroy(&ctx->intern);
        utility_arena_destroy(&ctx->arena);
        return rc;
    }
    ctx->macros.max_macro_depth = eff.max_macro_depth;
    ctx->macros.max_token_budget = eff.max_token_budget;
    ccc_pp_tokvec_init(&ctx->output);
    ctx->initialized = 1;
    return UTILITY_SUCCESS;
}

void ccc_pp_destroy(ccc_pp_ctx_t *ctx) {
    if (!ctx || !ctx->initialized) return;
    ccc_pp_tokvec_destroy(&ctx->output);
    ccc_pp_macros_destroy(&ctx->macros);
    utility_intern_destroy(&ctx->intern);
    utility_arena_destroy(&ctx->arena);
    ctx->initialized = 0;
}

utility_error_t ccc_pp_add_include_dir(ccc_pp_ctx_t *ctx, const char *dir) {
    utility_slice_t dup;
    utility_error_t rc;
    if (!ctx || !dir) return UTILITY_ERROR_NULL_POINTER;
    if (ctx->inc_dir_count >= CCC_PP_MAX_INC_DIRS) return UTILITY_ERROR_SIZE_LIMIT;
    rc = utility_arena_dup_slice(&ctx->arena, utility_slice_from_cstr(dir), &dup);
    if (rc != UTILITY_SUCCESS) return rc;
    ctx->inc_dirs[ctx->inc_dir_count++] = dup.data;
    return UTILITY_SUCCESS;
}

utility_error_t ccc_pp_add_sys_dir(ccc_pp_ctx_t *ctx, const char *dir) {
    utility_slice_t dup;
    utility_error_t rc;
    if (!ctx || !dir) return UTILITY_ERROR_NULL_POINTER;
    if (ctx->sys_dir_count >= CCC_PP_MAX_INC_DIRS) return UTILITY_ERROR_SIZE_LIMIT;
    rc = utility_arena_dup_slice(&ctx->arena, utility_slice_from_cstr(dir), &dup);
    if (rc != UTILITY_SUCCESS) return rc;
    ctx->sys_dirs[ctx->sys_dir_count++] = dup.data;
    return UTILITY_SUCCESS;
}

utility_error_t ccc_pp_define(ccc_pp_ctx_t *ctx, const char *name, const char *value_or_null) {
    utility_sym_id_t nid = UTILITY_SYM_INVALID;
    utility_sym_id_t fid = UTILITY_SYM_INVALID;
    ccc_pp_tokvec_t tv;
    ccc_pp_macro_t m;
    utility_error_t rc;
    const char *val = value_or_null ? value_or_null : "1";

    if (!ctx || !name || name[0] == '\0') return UTILITY_ERROR_NULL_POINTER;
    rc = utility_intern_cstr(&ctx->intern, name, &nid);
    if (rc != UTILITY_SUCCESS) return rc;
    rc = utility_intern_cstr(&ctx->intern, "<command-line>", &fid);
    if (rc != UTILITY_SUCCESS) return rc;

    ccc_pp_tokvec_init(&tv);
    rc = ccc_pp_scan_source(
        &ctx->arena, &ctx->intern, &ctx->diag, fid,
        utility_slice_from_cstr(val),
        ctx->cfg.flags & (~CCC_PP_FLAG_PEDANTIC_EOF_NL),
        0, &tv
    );
    if (rc != UTILITY_SUCCESS) {
        ccc_pp_tokvec_destroy(&tv);
        return rc;
    }

    memset(&m, 0, sizeof(m));
    m.name_id = nid;
    m.is_func_like = 0;
    m.body = tv.items;
    m.body_count = (tv.count > 0U && tv.items[tv.count - 1U].kind == PP_TOK_EOF)
                   ? (tv.count - 1U) : tv.count;
    m.def_file_id = fid;
    m.def_line = 1U;
    m.def_col = 1U;

    rc = ccc_pp_macros_define(&ctx->macros, &m);
    ccc_pp_tokvec_destroy(&tv);
    return rc;
}

utility_error_t ccc_pp_undef(ccc_pp_ctx_t *ctx, const char *name) {
    utility_sym_id_t nid = UTILITY_SYM_INVALID;
    utility_sym_id_t fid = UTILITY_SYM_INVALID;
    utility_error_t rc;
    if (!ctx || !name) return UTILITY_ERROR_NULL_POINTER;
    rc = utility_intern_cstr(&ctx->intern, name, &nid);
    if (rc != UTILITY_SUCCESS) return rc;
    rc = utility_intern_cstr(&ctx->intern, "<command-line>", &fid);
    if (rc != UTILITY_SUCCESS) return rc;
    return ccc_pp_macros_undef(&ctx->macros, nid, fid, 1U, 1U);
}

/* ============================================================================
 * C89 #if / #elif Constant Expression Evaluator
 * Honors exact C89 signed long / unsigned long promotion, character escapes,
 * short-circuiting (0 && (1/0) and 1 ? 42 : (1/0)), and depth caps.
 * ============================================================================ */

typedef struct {
    utility_u64_t val;
    int           is_unsigned;
} pp_ival_t;

typedef struct {
    const ccc_pp_tok_t *toks;
    size_t              count;
    size_t              pos;
    utility_diag_bag_t *diag;
    utility_sym_id_t    file_id;
    utility_u32_t       line;
    utility_u32_t       depth;
    int                 had_error;
} pp_if_parser_t;

static void pp_if_err(pp_if_parser_t *p, const char *msg) {
    if (!p->had_error) {
        p->had_error = 1;
        if (p->diag) {
            utility_u32_t col = (p->pos < p->count) ? p->toks[p->pos].col : 1U;
            (void)utility_diag_bag_emit(
                p->diag, UTILITY_DIAG_SEV_ERROR, 1201U,
                p->file_id, p->line, col, 1U, UTILITY_DIAG_NO_PARENT, msg, NULL
            );
        }
    }
}

static int pp_if_is_punct(const pp_if_parser_t *p, const char *s) {
    if (p->pos >= p->count) return 0;
    return (p->toks[p->pos].kind == PP_TOK_PUNCT &&
            utility_slice_eq_cstr(p->toks[p->pos].text, s));
}

static int pp_decode_char_const(utility_slice_t text, pp_ival_t *out) {
    size_t i = 0U;
    unsigned char ch;
    utility_u64_t val = 0U;

    if (text.len < 3U) return 0;
    if (text.data[0] == 'L') i = 1U;
    if (i >= text.len || text.data[i] != '\'') return 0;
    i++;
    if (i >= text.len || text.data[i] == '\'') return 0;

    if (text.data[i] == '\\') {
        i++;
        if (i >= text.len) return 0;
        ch = (unsigned char)text.data[i++];
        switch (ch) {
            case 'a':  val = 7U; break;
            case 'b':  val = 8U; break;
            case 'f':  val = 12U; break;
            case 'n':  val = 10U; break;
            case 'r':  val = 13U; break;
            case 't':  val = 9U; break;
            case 'v':  val = 11U; break;
            case '\\': val = (unsigned char)'\\'; break;
            case '\'': val = (unsigned char)'\''; break;
            case '"':  val = (unsigned char)'"'; break;
            case '?':  val = (unsigned char)'?'; break;
            case 'x': {
                int digits = 0;
                val = 0U;
                while (i < text.len && ccc_pp_is_xdigit((unsigned char)text.data[i])) {
                    unsigned char d = (unsigned char)text.data[i++];
                    utility_u64_t dv;
                    if (d >= '0' && d <= '9') dv = (utility_u64_t)(d - '0');
                    else if (d >= 'a' && d <= 'f') dv = (utility_u64_t)(10 + (d - 'a'));
                    else dv = (utility_u64_t)(10 + (d - 'A'));
                    val = (val << 4) | dv;
                    digits++;
                }
                if (digits == 0) return 0;
                break;
            }
            default:
                if (ccc_pp_is_odigit(ch)) {
                    int cnt = 1;
                    val = (utility_u64_t)(ch - '0');
                    while (cnt < 3 && i < text.len && ccc_pp_is_odigit((unsigned char)text.data[i])) {
                        val = (val << 3) | (utility_u64_t)(text.data[i++] - '0');
                        cnt++;
                    }
                } else {
                    return 0;
                }
                break;
        }
    } else {
        val = (utility_u64_t)(unsigned char)text.data[i++];
    }

    if (i >= text.len || text.data[i] != '\'') return 0;
    out->val = (utility_u64_t)(utility_i64_t)(signed char)(val & 0xFFU);
    out->is_unsigned = 0;
    return 1;
}

static int pp_decode_int_lit(utility_slice_t text, pp_ival_t *out) {
    size_t i = 0U;
    int base = 10;
    utility_u64_t v = 0U;
    int has_u = 0;
    int has_l = 0;
    int any_digit = 0;

    if (text.len == 0U) return 0;
    if (text.data[0] == '0') {
        if (text.len > 1U && (text.data[1] == 'x' || text.data[1] == 'X')) {
            base = 16;
            i = 2U;
        } else {
            base = 8;
            i = 0U;
        }
    }

    while (i < text.len) {
        unsigned char c = (unsigned char)text.data[i];
        utility_u64_t d;
        if (base == 16 && ccc_pp_is_xdigit(c)) {
            if (c >= '0' && c <= '9') d = (utility_u64_t)(c - '0');
            else if (c >= 'a' && c <= 'f') d = (utility_u64_t)(10 + (c - 'a'));
            else d = (utility_u64_t)(10 + (c - 'A'));
            v = v * 16U + d;
            any_digit = 1;
            i++;
        } else if (base == 8 && ccc_pp_is_odigit(c)) {
            v = v * 8U + (utility_u64_t)(c - '0');
            any_digit = 1;
            i++;
        } else if (base == 10 && ccc_pp_is_digit(c)) {
            v = v * 10U + (utility_u64_t)(c - '0');
            any_digit = 1;
            i++;
        } else {
            break;
        }
    }
    if (!any_digit) return 0;

    while (i < text.len) {
        unsigned char c = (unsigned char)text.data[i];
        if ((c == 'u' || c == 'U') && !has_u) {
            has_u = 1;
            i++;
        } else if ((c == 'l' || c == 'L') && !has_l) {
            has_l = 1;
            i++;
        } else {
            return 0;
        }
    }

    out->val = v;
    if (has_u || v > (utility_u64_t)0x7FFFFFFFFFFFFFFFUL) {
        out->is_unsigned = 1;
    } else {
        out->is_unsigned = 0;
    }
    return 1;
}

static pp_ival_t pp_if_parse_expr(pp_if_parser_t *p, int eval);

static pp_ival_t pp_if_parse_unary(pp_if_parser_t *p, int eval) {
    pp_ival_t res;
    res.val = 0U;
    res.is_unsigned = 0;

    if (p->had_error) return res;
    if (p->depth >= 128U) {
        pp_if_err(p, "#if expression nesting depth exceeded");
        return res;
    }
    p->depth++;

    if (pp_if_is_punct(p, "+")) {
        p->pos++;
        res = pp_if_parse_unary(p, eval);
    } else if (pp_if_is_punct(p, "-")) {
        p->pos++;
        res = pp_if_parse_unary(p, eval);
        if (eval) {
            res.val = (utility_u64_t)(0U - res.val);
        }
    } else if (pp_if_is_punct(p, "~")) {
        p->pos++;
        res = pp_if_parse_unary(p, eval);
        if (eval) {
            res.val = ~res.val;
        }
    } else if (pp_if_is_punct(p, "!")) {
        p->pos++;
        res = pp_if_parse_unary(p, eval);
        if (eval) {
            res.val = (res.val == 0U) ? 1U : 0U;
            res.is_unsigned = 0;
        }
    } else if (pp_if_is_punct(p, "(")) {
        p->pos++;
        res = pp_if_parse_expr(p, eval);
        if (!pp_if_is_punct(p, ")")) {
            pp_if_err(p, "expected ')' in #if expression");
        } else {
            p->pos++;
        }
    } else if (p->pos < p->count) {
        const ccc_pp_tok_t *t = &p->toks[p->pos++];
        if (t->kind == PP_TOK_PP_NUMBER) {
            if (!pp_decode_int_lit(t->text, &res)) {
                pp_if_err(p, "invalid integer constant in #if expression");
            }
        } else if (t->kind == PP_TOK_CHAR_CONST) {
            if (!pp_decode_char_const(t->text, &res)) {
                pp_if_err(p, "invalid character constant in #if expression");
            }
        } else if (t->kind == PP_TOK_IDENT) {
            /* C89 3.8.1: remaining identifiers evaluate to 0L */
            res.val = 0U;
            res.is_unsigned = 0;
        } else {
            pp_if_err(p, "unexpected token in #if expression");
        }
    } else {
        pp_if_err(p, "unexpected end of #if expression");
    }

    p->depth--;
    return res;
}

static pp_ival_t pp_if_parse_mul(pp_if_parser_t *p, int eval) {
    pp_ival_t lhs = pp_if_parse_unary(p, eval);
    while (!p->had_error) {
        int op = 0;
        if (pp_if_is_punct(p, "*")) op = 1;
        else if (pp_if_is_punct(p, "/")) op = 2;
        else if (pp_if_is_punct(p, "%")) op = 3;
        else break;
        p->pos++;
        {
            pp_ival_t rhs = pp_if_parse_unary(p, eval);
            if (eval && !p->had_error) {
                int uns = (lhs.is_unsigned || rhs.is_unsigned) ? 1 : 0;
                if (op == 1) {
                    lhs.val = lhs.val * rhs.val;
                } else if (rhs.val == 0U) {
                    pp_if_err(p, "division by zero in #if expression");
                } else if (uns) {
                    lhs.val = (op == 2) ? (lhs.val / rhs.val) : (lhs.val % rhs.val);
                } else {
                    utility_i64_t a = (utility_i64_t)lhs.val;
                    utility_i64_t b = (utility_i64_t)rhs.val;
                    if (a == (-9223372036854775807L - 1L) && b == -1L) {
                        lhs.val = (op == 2) ? lhs.val : 0U;
                    } else {
                        lhs.val = (utility_u64_t)((op == 2) ? (a / b) : (a % b));
                    }
                }
                lhs.is_unsigned = uns;
            }
        }
    }
    return lhs;
}

static pp_ival_t pp_if_parse_add(pp_if_parser_t *p, int eval) {
    pp_ival_t lhs = pp_if_parse_mul(p, eval);
    while (!p->had_error) {
        int op = 0;
        if (pp_if_is_punct(p, "+")) op = 1;
        else if (pp_if_is_punct(p, "-")) op = 2;
        else break;
        p->pos++;
        {
            pp_ival_t rhs = pp_if_parse_mul(p, eval);
            if (eval && !p->had_error) {
                lhs.is_unsigned = (lhs.is_unsigned || rhs.is_unsigned) ? 1 : 0;
                lhs.val = (op == 1) ? (lhs.val + rhs.val) : (lhs.val - rhs.val);
            }
        }
    }
    return lhs;
}

static pp_ival_t pp_if_parse_shift(pp_if_parser_t *p, int eval) {
    pp_ival_t lhs = pp_if_parse_add(p, eval);
    while (!p->had_error) {
        int op = 0;
        if (pp_if_is_punct(p, "<<")) op = 1;
        else if (pp_if_is_punct(p, ">>")) op = 2;
        else break;
        p->pos++;
        {
            pp_ival_t rhs = pp_if_parse_add(p, eval);
            if (eval && !p->had_error) {
                utility_u64_t sh = rhs.val & 63U;
                if (op == 1) {
                    lhs.val = lhs.val << sh;
                } else if (lhs.is_unsigned) {
                    lhs.val = lhs.val >> sh;
                } else {
                    utility_i64_t a = (utility_i64_t)lhs.val;
                    lhs.val = (utility_u64_t)(a >> sh);
                }
            }
        }
    }
    return lhs;
}

static pp_ival_t pp_if_parse_rel(pp_if_parser_t *p, int eval) {
    pp_ival_t lhs = pp_if_parse_shift(p, eval);
    while (!p->had_error) {
        int op = 0;
        if (pp_if_is_punct(p, "<")) op = 1;
        else if (pp_if_is_punct(p, "<=")) op = 2;
        else if (pp_if_is_punct(p, ">")) op = 3;
        else if (pp_if_is_punct(p, ">=")) op = 4;
        else break;
        p->pos++;
        {
            pp_ival_t rhs = pp_if_parse_shift(p, eval);
            if (eval && !p->had_error) {
                int uns = (lhs.is_unsigned || rhs.is_unsigned) ? 1 : 0;
                int r = 0;
                if (uns) {
                    if (op == 1) r = (lhs.val < rhs.val);
                    else if (op == 2) r = (lhs.val <= rhs.val);
                    else if (op == 3) r = (lhs.val > rhs.val);
                    else r = (lhs.val >= rhs.val);
                } else {
                    utility_i64_t a = (utility_i64_t)lhs.val;
                    utility_i64_t b = (utility_i64_t)rhs.val;
                    if (op == 1) r = (a < b);
                    else if (op == 2) r = (a <= b);
                    else if (op == 3) r = (a > b);
                    else r = (a >= b);
                }
                lhs.val = r ? 1U : 0U;
                lhs.is_unsigned = 0;
            }
        }
    }
    return lhs;
}

static pp_ival_t pp_if_parse_eq(pp_if_parser_t *p, int eval) {
    pp_ival_t lhs = pp_if_parse_rel(p, eval);
    while (!p->had_error) {
        int op = 0;
        if (pp_if_is_punct(p, "==")) op = 1;
        else if (pp_if_is_punct(p, "!=")) op = 2;
        else break;
        p->pos++;
        {
            pp_ival_t rhs = pp_if_parse_rel(p, eval);
            if (eval && !p->had_error) {
                int r = (op == 1) ? (lhs.val == rhs.val) : (lhs.val != rhs.val);
                lhs.val = r ? 1U : 0U;
                lhs.is_unsigned = 0;
            }
        }
    }
    return lhs;
}

static pp_ival_t pp_if_parse_bitand(pp_if_parser_t *p, int eval) {
    pp_ival_t lhs = pp_if_parse_eq(p, eval);
    while (!p->had_error && pp_if_is_punct(p, "&")) {
        pp_ival_t rhs;
        p->pos++;
        rhs = pp_if_parse_eq(p, eval);
        if (eval && !p->had_error) {
            lhs.is_unsigned = (lhs.is_unsigned || rhs.is_unsigned) ? 1 : 0;
            lhs.val &= rhs.val;
        }
    }
    return lhs;
}

static pp_ival_t pp_if_parse_bitxor(pp_if_parser_t *p, int eval) {
    pp_ival_t lhs = pp_if_parse_bitand(p, eval);
    while (!p->had_error && pp_if_is_punct(p, "^")) {
        pp_ival_t rhs;
        p->pos++;
        rhs = pp_if_parse_bitand(p, eval);
        if (eval && !p->had_error) {
            lhs.is_unsigned = (lhs.is_unsigned || rhs.is_unsigned) ? 1 : 0;
            lhs.val ^= rhs.val;
        }
    }
    return lhs;
}

static pp_ival_t pp_if_parse_bitor(pp_if_parser_t *p, int eval) {
    pp_ival_t lhs = pp_if_parse_bitxor(p, eval);
    while (!p->had_error && pp_if_is_punct(p, "|")) {
        pp_ival_t rhs;
        p->pos++;
        rhs = pp_if_parse_bitxor(p, eval);
        if (eval && !p->had_error) {
            lhs.is_unsigned = (lhs.is_unsigned || rhs.is_unsigned) ? 1 : 0;
            lhs.val |= rhs.val;
        }
    }
    return lhs;
}

static pp_ival_t pp_if_parse_logand(pp_if_parser_t *p, int eval) {
    pp_ival_t lhs = pp_if_parse_bitor(p, eval);
    while (!p->had_error && pp_if_is_punct(p, "&&")) {
        int eval_rhs;
        pp_ival_t rhs;
        p->pos++;
        eval_rhs = (eval && lhs.val != 0U) ? 1 : 0;
        rhs = pp_if_parse_bitor(p, eval_rhs);
        if (eval && !p->had_error) {
            lhs.val = (lhs.val != 0U && rhs.val != 0U) ? 1U : 0U;
            lhs.is_unsigned = 0;
        }
    }
    return lhs;
}

static pp_ival_t pp_if_parse_logor(pp_if_parser_t *p, int eval) {
    pp_ival_t lhs = pp_if_parse_logand(p, eval);
    while (!p->had_error && pp_if_is_punct(p, "||")) {
        int eval_rhs;
        pp_ival_t rhs;
        p->pos++;
        eval_rhs = (eval && lhs.val == 0U) ? 1 : 0;
        rhs = pp_if_parse_logand(p, eval_rhs);
        if (eval && !p->had_error) {
            lhs.val = (lhs.val != 0U || rhs.val != 0U) ? 1U : 0U;
            lhs.is_unsigned = 0;
        }
    }
    return lhs;
}

static pp_ival_t pp_if_parse_cond(pp_if_parser_t *p, int eval) {
    pp_ival_t c = pp_if_parse_logor(p, eval);
    if (!p->had_error && pp_if_is_punct(p, "?")) {
        pp_ival_t tval;
        pp_ival_t fval;
        int take_true = (eval && c.val != 0U) ? 1 : 0;
        int take_false = (eval && c.val == 0U) ? 1 : 0;
        p->pos++;
        tval = pp_if_parse_expr(p, take_true);
        if (!pp_if_is_punct(p, ":")) {
            pp_if_err(p, "expected ':' in ternary #if expression");
            return c;
        }
        p->pos++;
        fval = pp_if_parse_cond(p, take_false);
        if (eval && !p->had_error) {
            int uns = (tval.is_unsigned || fval.is_unsigned) ? 1 : 0;
            c.val = (c.val != 0U) ? tval.val : fval.val;
            c.is_unsigned = uns;
        }
    }
    return c;
}

static pp_ival_t pp_if_parse_expr(pp_if_parser_t *p, int eval) {
    pp_ival_t lhs = pp_if_parse_cond(p, eval);
    while (!p->had_error && pp_if_is_punct(p, ",")) {
        p->pos++;
        lhs = pp_if_parse_cond(p, eval);
    }
    return lhs;
}

static utility_error_t pp_eval_if_line(
    ccc_pp_ctx_t *ctx,
    const ccc_pp_tok_t *line_toks,
    size_t line_count,
    utility_sym_id_t file_id,
    utility_u32_t line_no,
    int *out_truth
) {
    ccc_pp_tokvec_t pre_exp;
    ccc_pp_tokvec_t exp;
    size_t i = 0U;
    utility_error_t rc = UTILITY_SUCCESS;
    pp_if_parser_t parser;
    pp_ival_t val;

    ccc_pp_tokvec_init(&pre_exp);
    ccc_pp_tokvec_init(&exp);

    /* Step 1: resolve `defined IDENT` and `defined ( IDENT )` BEFORE macro expansion */
    while (i < line_count) {
        const ccc_pp_tok_t *t = &line_toks[i];
        if (t->kind == PP_TOK_IDENT && t->sym_id == ctx->macros.id_defined) {
            int has_paren = 0;
            utility_sym_id_t target = UTILITY_SYM_INVALID;
            ccc_pp_tok_t num_tok;
            i++;
            if (i < line_count && line_toks[i].kind == PP_TOK_PUNCT &&
                utility_slice_eq_cstr(line_toks[i].text, "(")) {
                has_paren = 1;
                i++;
            }
            if (i >= line_count || line_toks[i].kind != PP_TOK_IDENT) {
                (void)utility_diag_bag_emit(
                    &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1202U,
                    file_id, line_no, t->col, 7U, UTILITY_DIAG_NO_PARENT,
                    "expected identifier after 'defined'", NULL
                );
                rc = UTILITY_ERROR_INVALID_INPUT;
                break;
            }
            target = line_toks[i].sym_id;
            i++;
            if (has_paren) {
                if (i >= line_count || line_toks[i].kind != PP_TOK_PUNCT ||
                    !utility_slice_eq_cstr(line_toks[i].text, ")")) {
                    (void)utility_diag_bag_emit(
                        &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1203U,
                        file_id, line_no, t->col, 1U, UTILITY_DIAG_NO_PARENT,
                        "expected ')' after defined(identifier)", NULL
                    );
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                i++;
            }
            memset(&num_tok, 0, sizeof(num_tok));
            num_tok.kind = PP_TOK_PP_NUMBER;
            num_tok.file_id = file_id;
            num_tok.line = line_no;
            num_tok.col = t->col;
            if (ccc_pp_macros_find(&ctx->macros, target) != NULL ||
                target == ctx->macros.id_file || target == ctx->macros.id_line ||
                target == ctx->macros.id_date || target == ctx->macros.id_time ||
                target == ctx->macros.id_stdc) {
                num_tok.text = utility_slice_from_cstr("1");
            } else {
                num_tok.text = utility_slice_from_cstr("0");
            }
            rc = ccc_pp_tokvec_push(&pre_exp, &num_tok);
            if (rc != UTILITY_SUCCESS) break;
            continue;
        }
        rc = ccc_pp_tokvec_push(&pre_exp, t);
        if (rc != UTILITY_SUCCESS) break;
        i++;
    }

    /* Step 2: expand remaining macros */
    if (rc == UTILITY_SUCCESS) {
        rc = ccc_pp_macros_expand_stream(
            &ctx->macros, pre_exp.items, pre_exp.count,
            file_id, line_no, 1, &exp
        );
    }

    /* Step 3: evaluate constant expression with C89 promotion + short-circuit */
    if (rc == UTILITY_SUCCESS) {
        memset(&parser, 0, sizeof(parser));
        parser.toks = exp.items;
        parser.count = exp.count;
        parser.pos = 0U;
        parser.diag = &ctx->diag;
        parser.file_id = file_id;
        parser.line = line_no;
        if (parser.count == 0U) {
            pp_if_err(&parser, "#if with no expression");
        } else {
            val = pp_if_parse_expr(&parser, 1);
            if (!parser.had_error && parser.pos < parser.count) {
                pp_if_err(&parser, "trailing tokens in #if expression");
            }
        }
        if (parser.had_error) {
            rc = UTILITY_ERROR_INVALID_INPUT;
        } else {
            *out_truth = (val.val != 0U) ? 1 : 0;
        }
    }

    ccc_pp_tokvec_destroy(&pre_exp);
    ccc_pp_tokvec_destroy(&exp);
    return rc;
}

/* ============================================================================
 * File Reading & Include Path Resolution
 * ============================================================================ */

static utility_error_t pp_read_entire_file(
    utility_arena_t *arena,
    const char *path,
    utility_slice_t *out_slice
) {
    FILE *fp;
    long fsize;
    size_t nread;
    void *mem = NULL;
    utility_error_t rc;

    if (!arena || !path || !out_slice) return UTILITY_ERROR_NULL_POINTER;
    fp = fopen(path, "rb");
    if (!fp) return UTILITY_ERR_NOT_FOUND;
    if (fseek(fp, 0L, SEEK_END) != 0) {
        fclose(fp);
        return UTILITY_ERROR;
    }
    fsize = ftell(fp);
    if (fsize < 0L || (unsigned long)fsize > (unsigned long)(16UL * 1024UL * 1024UL)) {
        fclose(fp);
        return UTILITY_ERROR_SIZE_LIMIT;
    }
    if (fseek(fp, 0L, SEEK_SET) != 0) {
        fclose(fp);
        return UTILITY_ERROR;
    }
    rc = utility_arena_alloc(arena, (size_t)fsize + 1U, &mem);
    if (rc != UTILITY_SUCCESS) {
        fclose(fp);
        return rc;
    }
    nread = ((size_t)fsize > 0U) ? fread(mem, 1U, (size_t)fsize, fp) : 0U;
    fclose(fp);
    if (nread != (size_t)fsize) return UTILITY_ERROR;
    ((char *)mem)[nread] = '\0';
    out_slice->data = (const char *)mem;
    out_slice->len = nread;
    return UTILITY_SUCCESS;
}

static int pp_file_exists(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    fclose(fp);
    return 1;
}

static utility_error_t pp_resolve_include_path(
    ccc_pp_ctx_t *ctx,
    const char *cur_phys_file,
    const char *hdr,
    int is_angled,
    char *out_path,
    size_t out_cap
) {
    size_t i;
    if (!hdr || hdr[0] == '\0') return UTILITY_ERROR_INVALID_INPUT;

    /* Absolute path */
    if (hdr[0] == '/') {
        if (pp_file_exists(hdr)) {
            (void)utility_defensive_secure_strcpy(out_path, out_cap, hdr);
            return UTILITY_SUCCESS;
        }
        return UTILITY_ERR_NOT_FOUND;
    }

    /* Quoted include: search directory of current physical file first */
    if (!is_angled && cur_phys_file) {
        const char *slash = strrchr(cur_phys_file, '/');
        if (slash) {
            size_t dlen = (size_t)(slash - cur_phys_file);
            if (dlen + 1U + strlen(hdr) + 1U <= out_cap) {
                memcpy(out_path, cur_phys_file, dlen);
                out_path[dlen] = '/';
                (void)utility_defensive_secure_strcpy(out_path + dlen + 1U, out_cap - dlen - 1U, hdr);
                if (pp_file_exists(out_path)) return UTILITY_SUCCESS;
            }
        } else {
            if (pp_file_exists(hdr)) {
                (void)utility_defensive_secure_strcpy(out_path, out_cap, hdr);
                return UTILITY_SUCCESS;
            }
        }
    }

    /* Configured -I directories */
    for (i = 0U; i < ctx->inc_dir_count; i++) {
        (void)utility_secure_snprintf(out_path, out_cap, "%s/%s", ctx->inc_dirs[i], hdr);
        if (pp_file_exists(out_path)) return UTILITY_SUCCESS;
    }

    /* System include directories */
    for (i = 0U; i < ctx->sys_dir_count; i++) {
        (void)utility_secure_snprintf(out_path, out_cap, "%s/%s", ctx->sys_dirs[i], hdr);
        if (pp_file_exists(out_path)) return UTILITY_SUCCESS;
    }

    return UTILITY_ERR_NOT_FOUND;
}

/* ============================================================================
 * Core Directive Driver
 * ============================================================================ */

typedef struct {
    int parent_active;
    int branch_active;
    int branch_taken;
    int saw_else;
    utility_u32_t start_line;
} pp_if_frame_t;

static utility_error_t pp_flush_pending(
    ccc_pp_ctx_t *ctx,
    ccc_pp_tokvec_t *pending,
    utility_sym_id_t logical_file_id
) {
    utility_error_t rc;
    if (pending->count == 0U) return UTILITY_SUCCESS;
    rc = ccc_pp_macros_expand_stream(
        &ctx->macros,
        pending->items,
        pending->count,
        logical_file_id,
        0U,
        0,
        &ctx->output
    );
    ccc_pp_tokvec_clear(pending);
    return rc;
}

static utility_error_t pp_process_buffer(
    ccc_pp_ctx_t *ctx,
    const char *phys_path,
    utility_slice_t src,
    utility_u32_t include_depth
) {
    ccc_pp_tokvec_t toks;
    ccc_pp_tokvec_t pending;
    pp_if_frame_t if_stack[CCC_PP_MAX_IF_DEPTH];
    utility_u32_t if_depth = 0U;
    utility_sym_id_t logical_file_id = UTILITY_SYM_INVALID;
    utility_i64_t line_delta = 0L;
    size_t i = 0U;
    utility_error_t rc;

    if (include_depth > ctx->cfg.max_include_depth) {
        utility_sym_id_t fid = UTILITY_SYM_INVALID;
        (void)utility_intern_cstr(&ctx->intern, phys_path ? phys_path : "<input>", &fid);
        (void)utility_diag_bag_emit(
            &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1210U,
            fid, 1U, 1U, 1U, UTILITY_DIAG_NO_PARENT,
            "#include nesting depth limit exceeded", NULL
        );
        return UTILITY_ERR_SEC_BOMB_CAP;
    }

    rc = utility_intern_cstr(&ctx->intern, phys_path ? phys_path : "<input>", &logical_file_id);
    if (rc != UTILITY_SUCCESS) return rc;

    ccc_pp_tokvec_init(&toks);
    ccc_pp_tokvec_init(&pending);

    rc = ccc_pp_scan_source(
        &ctx->arena, &ctx->intern, &ctx->diag,
        logical_file_id, src, ctx->cfg.flags, 0, &toks
    );
    if (rc != UTILITY_SUCCESS) {
        ccc_pp_tokvec_destroy(&toks);
        ccc_pp_tokvec_destroy(&pending);
        return rc;
    }

    while (i < toks.count && toks.items[i].kind != PP_TOK_EOF) {
        int active = (if_depth == 0U) ? 1 : if_stack[if_depth - 1U].branch_active;
        size_t line_start = i;
        size_t line_end = i;
        utility_u32_t phys_line = toks.items[i].line;
        utility_u32_t log_line = (utility_u32_t)((utility_i64_t)phys_line + line_delta);

        while (line_end < toks.count &&
               toks.items[line_end].kind != PP_TOK_NEWLINE &&
               toks.items[line_end].kind != PP_TOK_EOF) {
            line_end++;
        }

        /* Check if this logical line is a preprocessor directive (# at BOL) */
        if (line_start < line_end &&
            toks.items[line_start].kind == PP_TOK_PUNCT &&
            utility_slice_eq_cstr(toks.items[line_start].text, "#") &&
            (toks.items[line_start].flags & CCC_PP_TOK_FLAG_BOL) != 0U) {
            size_t dpos = line_start + 1U;
            ccc_pp_tok_t dir_tok;

            /* Flush pending active tokens before applying any directive */
            if (active) {
                rc = pp_flush_pending(ctx, &pending, logical_file_id);
                if (rc != UTILITY_SUCCESS) break;
            }

            /* Null directive: lone `#` */
            if (dpos >= line_end) {
                i = (line_end < toks.count && toks.items[line_end].kind == PP_TOK_NEWLINE)
                    ? (line_end + 1U) : line_end;
                continue;
            }

            dir_tok = toks.items[dpos];
            if (dir_tok.kind != PP_TOK_IDENT) {
                if (active) {
                    (void)utility_diag_bag_emit(
                        &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1211U,
                        logical_file_id, log_line, dir_tok.col, 1U,
                        UTILITY_DIAG_NO_PARENT, "invalid preprocessing directive", NULL
                    );
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                i = (line_end < toks.count && toks.items[line_end].kind == PP_TOK_NEWLINE)
                    ? (line_end + 1U) : line_end;
                continue;
            }

            /* --- Conditional directives (processed even in inactive branches) --- */
            if (utility_slice_eq_cstr(dir_tok.text, "if") ||
                utility_slice_eq_cstr(dir_tok.text, "ifdef") ||
                utility_slice_eq_cstr(dir_tok.text, "ifndef")) {
                pp_if_frame_t fr;
                if (if_depth >= ctx->cfg.max_if_depth) {
                    (void)utility_diag_bag_emit(
                        &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1212U,
                        logical_file_id, log_line, dir_tok.col, 1U,
                        UTILITY_DIAG_NO_PARENT, "#if nesting depth exceeded", NULL
                    );
                    rc = UTILITY_ERR_SEC_BOMB_CAP;
                    break;
                }
                memset(&fr, 0, sizeof(fr));
                fr.parent_active = active;
                fr.start_line = log_line;
                if (!active) {
                    fr.branch_active = 0;
                    fr.branch_taken = 1;
                } else if (utility_slice_eq_cstr(dir_tok.text, "if")) {
                    int truth = 0;
                    rc = pp_eval_if_line(
                        ctx, toks.items + dpos + 1U, line_end - (dpos + 1U),
                        logical_file_id, log_line, &truth
                    );
                    if (rc != UTILITY_SUCCESS) break;
                    fr.branch_active = truth;
                    fr.branch_taken = truth;
                } else {
                    int is_neg = utility_slice_eq_cstr(dir_tok.text, "ifndef") ? 1 : 0;
                    int is_def = 0;
                    if (dpos + 1U >= line_end || toks.items[dpos + 1U].kind != PP_TOK_IDENT) {
                        (void)utility_diag_bag_emit(
                            &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1213U,
                            logical_file_id, log_line, dir_tok.col, 1U,
                            UTILITY_DIAG_NO_PARENT, "expected macro name after #ifdef/#ifndef", NULL
                        );
                        rc = UTILITY_ERROR_INVALID_INPUT;
                        break;
                    }
                    {
                        utility_sym_id_t mid = toks.items[dpos + 1U].sym_id;
                        is_def = (ccc_pp_macros_find(&ctx->macros, mid) != NULL ||
                                  mid == ctx->macros.id_file || mid == ctx->macros.id_line ||
                                  mid == ctx->macros.id_date || mid == ctx->macros.id_time ||
                                  mid == ctx->macros.id_stdc) ? 1 : 0;
                    }
                    fr.branch_active = is_neg ? (!is_def) : is_def;
                    fr.branch_taken = fr.branch_active;
                }
                if_stack[if_depth++] = fr;
            } else if (utility_slice_eq_cstr(dir_tok.text, "elif")) {
                pp_if_frame_t *fr;
                if (if_depth == 0U || if_stack[if_depth - 1U].saw_else) {
                    (void)utility_diag_bag_emit(
                        &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1214U,
                        logical_file_id, log_line, dir_tok.col, 4U,
                        UTILITY_DIAG_NO_PARENT, "#elif without matching #if or after #else", NULL
                    );
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                fr = &if_stack[if_depth - 1U];
                if (!fr->parent_active || fr->branch_taken) {
                    fr->branch_active = 0;
                } else {
                    int truth = 0;
                    rc = pp_eval_if_line(
                        ctx, toks.items + dpos + 1U, line_end - (dpos + 1U),
                        logical_file_id, log_line, &truth
                    );
                    if (rc != UTILITY_SUCCESS) break;
                    fr->branch_active = truth;
                    if (truth) fr->branch_taken = 1;
                }
            } else if (utility_slice_eq_cstr(dir_tok.text, "else")) {
                pp_if_frame_t *fr;
                if (if_depth == 0U || if_stack[if_depth - 1U].saw_else) {
                    (void)utility_diag_bag_emit(
                        &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1215U,
                        logical_file_id, log_line, dir_tok.col, 4U,
                        UTILITY_DIAG_NO_PARENT, "unexpected #else directive", NULL
                    );
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                fr = &if_stack[if_depth - 1U];
                fr->saw_else = 1;
                fr->branch_active = (fr->parent_active && !fr->branch_taken) ? 1 : 0;
                if (fr->branch_active) fr->branch_taken = 1;
            } else if (utility_slice_eq_cstr(dir_tok.text, "endif")) {
                if (if_depth == 0U) {
                    (void)utility_diag_bag_emit(
                        &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1216U,
                        logical_file_id, log_line, dir_tok.col, 5U,
                        UTILITY_DIAG_NO_PARENT, "#endif without matching #if", NULL
                    );
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                if_depth--;
            } else if (!active) {
                /* Inactive branch: skip unknown or active-only directives without error */
            } else if (utility_slice_eq_cstr(dir_tok.text, "define")) {
                size_t p = dpos + 1U;
                ccc_pp_macro_t m;
                utility_sym_id_t param_buf[128];
                size_t pcnt = 0U;

                if (p >= line_end || toks.items[p].kind != PP_TOK_IDENT) {
                    (void)utility_diag_bag_emit(
                        &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1217U,
                        logical_file_id, log_line, dir_tok.col, 6U,
                        UTILITY_DIAG_NO_PARENT, "expected macro name after #define", NULL
                    );
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                memset(&m, 0, sizeof(m));
                m.name_id = toks.items[p].sym_id;
                m.def_file_id = logical_file_id;
                m.def_line = log_line;
                m.def_col = toks.items[p].col;
                p++;

                /* Function-like macro ONLY if '(' immediately follows name with NO whitespace */
                if (p < line_end &&
                    toks.items[p].kind == PP_TOK_PUNCT &&
                    utility_slice_eq_cstr(toks.items[p].text, "(") &&
                    (toks.items[p].flags & CCC_PP_TOK_FLAG_HAS_SPACE) == 0U) {
                    int closed = 0;
                    m.is_func_like = 1;
                    p++;
                    if (p < line_end && toks.items[p].kind == PP_TOK_PUNCT &&
                        utility_slice_eq_cstr(toks.items[p].text, ")")) {
                        closed = 1;
                        p++;
                    } else {
                        while (p < line_end) {
                            if (toks.items[p].kind == PP_TOK_PUNCT &&
                                utility_slice_eq_cstr(toks.items[p].text, "...")) {
                                (void)utility_diag_bag_emit(
                                    &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1218U,
                                    logical_file_id, log_line, toks.items[p].col, 3U,
                                    UTILITY_DIAG_NO_PARENT,
                                    "variadic macros are forbidden in strict ANSI C89 mode", NULL
                                );
                                rc = UTILITY_ERROR_INVALID_INPUT;
                                break;
                            }
                            if (toks.items[p].kind != PP_TOK_IDENT) {
                                (void)utility_diag_bag_emit(
                                    &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1219U,
                                    logical_file_id, log_line, toks.items[p].col, 1U,
                                    UTILITY_DIAG_NO_PARENT, "expected parameter name in #define", NULL
                                );
                                rc = UTILITY_ERROR_INVALID_INPUT;
                                break;
                            }
                            if (pcnt >= 128U) {
                                rc = UTILITY_ERROR_SIZE_LIMIT;
                                break;
                            }
                            param_buf[pcnt++] = toks.items[p].sym_id;
                            p++;
                            if (p < line_end && toks.items[p].kind == PP_TOK_PUNCT &&
                                utility_slice_eq_cstr(toks.items[p].text, ",")) {
                                p++;
                                continue;
                            }
                            if (p < line_end && toks.items[p].kind == PP_TOK_PUNCT &&
                                utility_slice_eq_cstr(toks.items[p].text, ")")) {
                                closed = 1;
                                p++;
                                break;
                            }
                            (void)utility_diag_bag_emit(
                                &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1220U,
                                logical_file_id, log_line, dir_tok.col, 1U,
                                UTILITY_DIAG_NO_PARENT, "expected ',' or ')' in macro parameter list", NULL
                            );
                            rc = UTILITY_ERROR_INVALID_INPUT;
                            break;
                        }
                    }
                    if (rc != UTILITY_SUCCESS) break;
                    if (!closed) {
                        (void)utility_diag_bag_emit(
                            &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1221U,
                            logical_file_id, log_line, dir_tok.col, 1U,
                            UTILITY_DIAG_NO_PARENT, "unterminated macro parameter list", NULL
                        );
                        rc = UTILITY_ERROR_INVALID_INPUT;
                        break;
                    }
                }

                m.params = param_buf;
                m.param_count = pcnt;
                m.body = (p < line_end) ? (toks.items + p) : NULL;
                m.body_count = (p < line_end) ? (line_end - p) : 0U;
                if (m.body_count > 0U) {
                    m.body[0].flags &= (~CCC_PP_TOK_FLAG_HAS_SPACE);
                }
                rc = ccc_pp_macros_define(&ctx->macros, &m);
                if (rc != UTILITY_SUCCESS) break;
            } else if (utility_slice_eq_cstr(dir_tok.text, "undef")) {
                if (dpos + 1U >= line_end || toks.items[dpos + 1U].kind != PP_TOK_IDENT) {
                    (void)utility_diag_bag_emit(
                        &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1222U,
                        logical_file_id, log_line, dir_tok.col, 5U,
                        UTILITY_DIAG_NO_PARENT, "expected macro name after #undef", NULL
                    );
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                rc = ccc_pp_macros_undef(
                    &ctx->macros,
                    toks.items[dpos + 1U].sym_id,
                    logical_file_id, log_line, toks.items[dpos + 1U].col
                );
                if (rc != UTILITY_SUCCESS) break;
            } else if (utility_slice_eq_cstr(dir_tok.text, "include")) {
                ccc_pp_tok_t hdr_tok;
                int have_hdr = 0;
                int is_angled = 0;
                char hdr_name[512];
                char resolved[1024];

                memset(&hdr_tok, 0, sizeof(hdr_tok));
                if (dpos + 1U < line_end && toks.items[dpos + 1U].kind == PP_TOK_HEADER_NAME) {
                    hdr_tok = toks.items[dpos + 1U];
                    have_hdr = 1;
                } else if (dpos + 1U < line_end) {
                    /* Computed include: expand macros, assemble spelling, re-lex as header */
                    ccc_pp_tokvec_t exp_hdr;
                    char tmp_hdr[512];
                    size_t pos = 0U;
                    size_t k;
                    ccc_pp_tokvec_init(&exp_hdr);
                    rc = ccc_pp_macros_expand_stream(
                        &ctx->macros,
                        toks.items + dpos + 1U,
                        line_end - (dpos + 1U),
                        logical_file_id, log_line, 0, &exp_hdr
                    );
                    if (rc == UTILITY_SUCCESS) {
                        for (k = 0U; k < exp_hdr.count; k++) {
                            if (pos + exp_hdr.items[k].text.len + 1U < sizeof(tmp_hdr)) {
                                memcpy(tmp_hdr + pos, exp_hdr.items[k].text.data, exp_hdr.items[k].text.len);
                                pos += exp_hdr.items[k].text.len;
                            }
                        }
                        tmp_hdr[pos] = '\0';
                        if (pos >= 3U && ((tmp_hdr[0] == '"' && tmp_hdr[pos - 1U] == '"') ||
                                          (tmp_hdr[0] == '<' && tmp_hdr[pos - 1U] == '>'))) {
                            utility_slice_t dup_h;
                            rc = utility_arena_dup_slice(&ctx->arena, utility_slice_from_cstr(tmp_hdr), &dup_h);
                            if (rc == UTILITY_SUCCESS) {
                                hdr_tok.kind = PP_TOK_HEADER_NAME;
                                hdr_tok.text = dup_h;
                                have_hdr = 1;
                            }
                        }
                    }
                    ccc_pp_tokvec_destroy(&exp_hdr);
                    if (rc != UTILITY_SUCCESS) break;
                }

                if (!have_hdr || hdr_tok.text.len < 3U) {
                    (void)utility_diag_bag_emit(
                        &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1223U,
                        logical_file_id, log_line, dir_tok.col, 7U,
                        UTILITY_DIAG_NO_PARENT, "expected \"file\" or <file> after #include", NULL
                    );
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                is_angled = (hdr_tok.text.data[0] == '<') ? 1 : 0;
                if (hdr_tok.text.len - 2U >= sizeof(hdr_name)) {
                    rc = UTILITY_ERROR_BUFFER_OVERFLOW;
                    break;
                }
                memcpy(hdr_name, hdr_tok.text.data + 1U, hdr_tok.text.len - 2U);
                hdr_name[hdr_tok.text.len - 2U] = '\0';

                rc = pp_resolve_include_path(ctx, phys_path, hdr_name, is_angled, resolved, sizeof(resolved));
                if (rc != UTILITY_SUCCESS) {
                    (void)utility_diag_bag_emit(
                        &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1224U,
                        logical_file_id, log_line, dir_tok.col, 7U,
                        UTILITY_DIAG_NO_PARENT, "included header file not found", NULL
                    );
                    break;
                }
                {
                    utility_slice_t inc_src;
                    rc = pp_read_entire_file(&ctx->arena, resolved, &inc_src);
                    if (rc != UTILITY_SUCCESS) break;
                    rc = pp_process_buffer(ctx, resolved, inc_src, include_depth + 1U);
                    if (rc != UTILITY_SUCCESS) break;
                }
            } else if (utility_slice_eq_cstr(dir_tok.text, "line")) {
                ccc_pp_tokvec_t exp_line;
                pp_ival_t lval;
                ccc_pp_tokvec_init(&exp_line);
                rc = ccc_pp_macros_expand_stream(
                    &ctx->macros, toks.items + dpos + 1U, line_end - (dpos + 1U),
                    logical_file_id, log_line, 0, &exp_line
                );
                if (rc == UTILITY_SUCCESS) {
                    if (exp_line.count < 1U || exp_line.items[0].kind != PP_TOK_PP_NUMBER ||
                        !pp_decode_int_lit(exp_line.items[0].text, &lval) || lval.val == 0U) {
                        (void)utility_diag_bag_emit(
                            &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1225U,
                            logical_file_id, log_line, dir_tok.col, 4U,
                            UTILITY_DIAG_NO_PARENT, "invalid #line number", NULL
                        );
                        rc = UTILITY_ERROR_INVALID_INPUT;
                    } else {
                        /* Next physical line becomes lval.val */
                        line_delta = (utility_i64_t)lval.val - (utility_i64_t)(phys_line + 1U);
                        if (exp_line.count >= 2U && exp_line.items[1].kind == PP_TOK_STR_LIT &&
                            exp_line.items[1].text.len >= 2U) {
                            utility_slice_t fn_slice;
                            fn_slice.data = exp_line.items[1].text.data + 1U;
                            fn_slice.len = exp_line.items[1].text.len - 2U;
                            rc = utility_intern_slice(&ctx->intern, fn_slice, &logical_file_id);
                        }
                    }
                }
                ccc_pp_tokvec_destroy(&exp_line);
                if (rc != UTILITY_SUCCESS) break;
            } else if (utility_slice_eq_cstr(dir_tok.text, "error")) {
                (void)utility_diag_bag_emit(
                    &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1226U,
                    logical_file_id, log_line, dir_tok.col, 5U,
                    UTILITY_DIAG_NO_PARENT, "#error directive triggered", NULL
                );
                rc = UTILITY_ERROR_INVALID_INPUT;
                break;
            } else if (utility_slice_eq_cstr(dir_tok.text, "pragma")) {
                /* C89 3.8.6: unrecognized #pragma is ignored cleanly */
            } else {
                (void)utility_diag_bag_emit(
                    &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1227U,
                    logical_file_id, log_line, dir_tok.col, (utility_u32_t)dir_tok.text.len,
                    UTILITY_DIAG_NO_PARENT, "unknown preprocessing directive", NULL
                );
                rc = UTILITY_ERROR_INVALID_INPUT;
                break;
            }

            i = (line_end < toks.count && toks.items[line_end].kind == PP_TOK_NEWLINE)
                ? (line_end + 1U) : line_end;
            continue;
        }

        /* Non-directive line: collect into pending expansion stream if active */
        if (active) {
            size_t k;
            for (k = line_start; k < line_end; k++) {
                ccc_pp_tok_t t = toks.items[k];
                t.file_id = logical_file_id;
                t.line = (utility_u32_t)((utility_i64_t)t.line + line_delta);
                rc = ccc_pp_tokvec_push(&pending, &t);
                if (rc != UTILITY_SUCCESS) break;
            }
            if (rc != UTILITY_SUCCESS) break;
            if (line_end < toks.count && toks.items[line_end].kind == PP_TOK_NEWLINE) {
                ccc_pp_tok_t nl = toks.items[line_end];
                nl.file_id = logical_file_id;
                nl.line = log_line;
                rc = ccc_pp_tokvec_push(&pending, &nl);
                if (rc != UTILITY_SUCCESS) break;
            }
        }

        i = (line_end < toks.count && toks.items[line_end].kind == PP_TOK_NEWLINE)
            ? (line_end + 1U) : line_end;
    }

    if (rc == UTILITY_SUCCESS) {
        rc = pp_flush_pending(ctx, &pending, logical_file_id);
    }

    if (rc == UTILITY_SUCCESS && if_depth > 0U) {
        (void)utility_diag_bag_emit(
            &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1228U,
            logical_file_id, if_stack[if_depth - 1U].start_line, 1U, 1U,
            UTILITY_DIAG_NO_PARENT, "unterminated #if/#ifdef/#ifndef conditional", NULL
        );
        rc = UTILITY_ERROR_INVALID_INPUT;
    }

    ccc_pp_tokvec_destroy(&pending);
    ccc_pp_tokvec_destroy(&toks);
    return rc;
}

utility_error_t ccc_pp_run_mem(
    ccc_pp_ctx_t *ctx,
    const char *logical_name,
    utility_slice_t src
) {
    utility_error_t rc;
    ccc_pp_tok_t eof_tok;
    if (!ctx || !ctx->initialized) return UTILITY_ERROR_NULL_POINTER;

    ccc_pp_tokvec_clear(&ctx->output);
    ctx->macros.emitted_tokens = 0U;

    rc = pp_process_buffer(ctx, logical_name ? logical_name : "<memory>", src, 0U);
    if (rc != UTILITY_SUCCESS) return rc;

    /* Strip PP_TOK_NEWLINE at Phase 4 exit and append single PP_TOK_EOF */
    {
        size_t rd;
        size_t wr = 0U;
        for (rd = 0U; rd < ctx->output.count; rd++) {
            if (ctx->output.items[rd].kind == PP_TOK_NEWLINE) {
                if (rd + 1U < ctx->output.count) {
                    ctx->output.items[rd + 1U].flags |= CCC_PP_TOK_FLAG_HAS_SPACE;
                }
                continue;
            }
            ctx->output.items[wr++] = ctx->output.items[rd];
        }
        ctx->output.count = wr;
    }

    memset(&eof_tok, 0, sizeof(eof_tok));
    eof_tok.kind = PP_TOK_EOF;
    eof_tok.text = utility_slice_empty();
    eof_tok.sym_id = UTILITY_SYM_INVALID;
    return ccc_pp_tokvec_push(&ctx->output, &eof_tok);
}

utility_error_t ccc_pp_run_file(ccc_pp_ctx_t *ctx, const char *path) {
    utility_slice_t src;
    utility_error_t rc;
    if (!ctx || !path) return UTILITY_ERROR_NULL_POINTER;
    rc = pp_read_entire_file(&ctx->arena, path, &src);
    if (rc != UTILITY_SUCCESS) {
        utility_sym_id_t fid = UTILITY_SYM_INVALID;
        (void)utility_intern_cstr(&ctx->intern, path, &fid);
        (void)utility_diag_bag_emit(
            &ctx->diag, UTILITY_DIAG_SEV_ERROR, 1229U,
            fid, 1U, 1U, 1U, UTILITY_DIAG_NO_PARENT,
            "cannot open input file", NULL
        );
        return rc;
    }
    return ccc_pp_run_mem(ctx, path, src);
}

utility_error_t ccc_pp_emit_text(ccc_pp_ctx_t *ctx, utility_slice_t *out_text) {
    size_t cap = 64U;
    size_t i;
    size_t pos = 0U;
    char *buf;
    void *mem = NULL;
    utility_error_t rc;
    utility_u32_t last_line = 0U;

    if (!ctx || !out_text) return UTILITY_ERROR_NULL_POINTER;
    for (i = 0U; i < ctx->output.count; i++) {
        if (ctx->output.items[i].kind == PP_TOK_EOF) break;
        cap += ctx->output.items[i].text.len + 2U;
    }
    rc = utility_arena_alloc(&ctx->arena, cap + 4U, &mem);
    if (rc != UTILITY_SUCCESS) return rc;
    buf = (char *)mem;

    for (i = 0U; i < ctx->output.count; i++) {
        const ccc_pp_tok_t *t = &ctx->output.items[i];
        if (t->kind == PP_TOK_EOF) break;
        if (last_line != 0U && t->line != last_line) {
            buf[pos++] = '\n';
        } else if (i > 0U && (t->flags & CCC_PP_TOK_FLAG_HAS_SPACE) != 0U) {
            buf[pos++] = ' ';
        }
        if (t->text.len > 0U) {
            memcpy(buf + pos, t->text.data, t->text.len);
            pos += t->text.len;
        }
        last_line = t->line;
    }
    if (pos > 0U && buf[pos - 1U] != '\n') {
        buf[pos++] = '\n';
    }
    buf[pos] = '\0';
    out_text->data = buf;
    out_text->len = pos;
    return UTILITY_SUCCESS;
}

int ccc_pp_cmd_main(int argc, char **argv) {
    ccc_pp_cfg_t cfg = ccc_pp_cfg_default();
    ccc_pp_ctx_t ctx;
    const char *input_path = NULL;
    const char *out_path = NULL;
    const char *inc_list[CCC_PP_MAX_INC_DIRS];
    size_t inc_n = 0U;
    const char *def_list[64];
    size_t def_n = 0U;
    const char *undef_list[64];
    size_t undef_n = 0U;
    int i;
    utility_error_t rc;
    utility_slice_t out_txt;

    for (i = 0; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            fprintf(stdout, "Usage: ccc_pp [-I<dir>] [-D<name>[=val]] [-U<name>] [-trigraphs] [-o <out>] <file>\n");
            return 0;
        } else if (strcmp(a, "-trigraphs") == 0) {
            cfg.flags |= CCC_PP_FLAG_TRIGRAPHS;
        } else if (strncmp(a, "-I", 2U) == 0) {
            const char *d = (a[2] != '\0') ? (a + 2) : ((i + 1 < argc) ? argv[++i] : NULL);
            if (!d || inc_n >= CCC_PP_MAX_INC_DIRS) return 1;
            inc_list[inc_n++] = d;
        } else if (strncmp(a, "-D", 2U) == 0) {
            const char *d = (a[2] != '\0') ? (a + 2) : ((i + 1 < argc) ? argv[++i] : NULL);
            if (!d || def_n >= 64U) return 1;
            def_list[def_n++] = d;
        } else if (strncmp(a, "-U", 2U) == 0) {
            const char *u = (a[2] != '\0') ? (a + 2) : ((i + 1 < argc) ? argv[++i] : NULL);
            if (!u || undef_n >= 64U) return 1;
            undef_list[undef_n++] = u;
        } else if (strcmp(a, "-o") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else if (a[0] != '-') {
            input_path = a;
        } else {
            fprintf(stderr, "ccc_pp: unknown option '%s'\n", a);
            return 1;
        }
    }

    if (!input_path) {
        fprintf(stderr, "ccc_pp: missing input file\n");
        return 1;
    }

    rc = ccc_pp_init(&ctx, &cfg);
    if (rc != UTILITY_SUCCESS) return 1;

    for (i = 0; i < (int)inc_n; i++) {
        (void)ccc_pp_add_include_dir(&ctx, inc_list[i]);
    }
    for (i = 0; i < (int)def_n; i++) {
        const char *eq = strchr(def_list[i], '=');
        if (eq) {
            char nbuf[128];
            size_t nlen = (size_t)(eq - def_list[i]);
            if (nlen < sizeof(nbuf)) {
                memcpy(nbuf, def_list[i], nlen);
                nbuf[nlen] = '\0';
                (void)ccc_pp_define(&ctx, nbuf, eq + 1);
            }
        } else {
            (void)ccc_pp_define(&ctx, def_list[i], "1");
        }
    }
    for (i = 0; i < (int)undef_n; i++) {
        (void)ccc_pp_undef(&ctx, undef_list[i]);
    }

    rc = ccc_pp_run_file(&ctx, input_path);
    if (rc != UTILITY_SUCCESS || utility_diag_bag_has_errors(&ctx.diag)) {
        utility_u32_t di;
        for (di = 0U; di < ctx.diag.count; di++) {
            char linebuf[512];
            if (utility_diag_bag_format_line(&ctx.diag, di, linebuf, sizeof(linebuf), NULL) == UTILITY_SUCCESS) {
                fprintf(stderr, "%s\n", linebuf);
            }
        }
        ccc_pp_destroy(&ctx);
        return 1;
    }

    rc = ccc_pp_emit_text(&ctx, &out_txt);
    if (rc == UTILITY_SUCCESS) {
        if (out_path) {
            FILE *fp = fopen(out_path, "wb");
            if (!fp) {
                ccc_pp_destroy(&ctx);
                return 1;
            }
            if (out_txt.len > 0U) (void)fwrite(out_txt.data, 1U, out_txt.len, fp);
            fclose(fp);
        } else if (out_txt.len > 0U) {
            (void)fwrite(out_txt.data, 1U, out_txt.len, stdout);
        }
    }
    ccc_pp_destroy(&ctx);
    return (rc == UTILITY_SUCCESS) ? 0 : 1;
}
