/******************************************************************************
- Filename:    utility_c89_tokens.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room ANSI C89 Translation Phases 5-6 Token
               Converter (pp-token -> c-token).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_c89_tokens.h"

static const char *const s_c89_keywords[32] = {
    "auto", "break", "case", "char", "const", "continue", "default", "do",
    "double", "else", "enum", "extern", "float", "for", "goto", "if",
    "int", "long", "register", "return", "short", "signed", "sizeof",
    "static", "struct", "switch", "typedef", "union", "unsigned", "void",
    "volatile", "while"
};

void ccc_c89_tokvec_init(ccc_c89_tokvec_t *v) {
    if (!v) return;
    v->items = NULL;
    v->count = 0U;
    v->cap = 0U;
}

void ccc_c89_tokvec_destroy(ccc_c89_tokvec_t *v) {
    if (!v) return;
    if (v->items) {
        free(v->items);
        v->items = NULL;
    }
    v->count = 0U;
    v->cap = 0U;
}

utility_error_t ccc_c89_tokvec_push(ccc_c89_tokvec_t *v, const ccc_c89_tok_t *tok) {
    if (!v || !tok) return UTILITY_ERROR_NULL_POINTER;
    if (v->count >= v->cap) {
        size_t ncap = (v->cap == 0U) ? 64U : (v->cap * 2U);
        ccc_c89_tok_t *ni = (ccc_c89_tok_t *)realloc(v->items, ncap * sizeof(ccc_c89_tok_t));
        if (!ni) return UTILITY_ERROR_MEMORY_ALLOCATION;
        v->items = ni;
        v->cap = ncap;
    }
    v->items[v->count++] = *tok;
    return UTILITY_SUCCESS;
}

utility_error_t ccc_c89_kw_init(ccc_c89_kw_table_t *kt, utility_intern_t *intern) {
    if (!kt || !intern) return UTILITY_ERROR_NULL_POINTER;
    return utility_intern_seed_table(intern, s_c89_keywords, 32U, kt->kw_ids);
}

ccc_c89_tok_kind_t ccc_c89_kw_lookup(const ccc_c89_kw_table_t *kt, utility_sym_id_t sym_id) {
    size_t i;
    if (!kt || sym_id == UTILITY_SYM_INVALID) return C89_TOK_IDENT;
    for (i = 0U; i < 32U; i++) {
        if (kt->kw_ids[i] == sym_id) {
            return (ccc_c89_tok_kind_t)((int)C89_KW_AUTO + (int)i);
        }
    }
    return C89_TOK_IDENT;
}

static int c89_decode_one_escape(const char *s, size_t len, size_t *io_pos, unsigned char *out_byte) {
    unsigned char c;
    if (*io_pos >= len) return 0;
    c = (unsigned char)s[(*io_pos)++];
    switch (c) {
        case '\'': *out_byte = (unsigned char)'\''; return 1;
        case '"':  *out_byte = (unsigned char)'"'; return 1;
        case '?':  *out_byte = (unsigned char)'?'; return 1;
        case '\\': *out_byte = (unsigned char)'\\'; return 1;
        case 'a':  *out_byte = 7U; return 1;
        case 'b':  *out_byte = 8U; return 1;
        case 'f':  *out_byte = 12U; return 1;
        case 'n':  *out_byte = 10U; return 1;
        case 'r':  *out_byte = 13U; return 1;
        case 't':  *out_byte = 9U; return 1;
        case 'v':  *out_byte = 11U; return 1;
        case 'x': {
            unsigned long v = 0UL;
            int cnt = 0;
            while (*io_pos < len && ccc_pp_is_xdigit((unsigned char)s[*io_pos])) {
                unsigned char d = (unsigned char)s[(*io_pos)++];
                unsigned long dv;
                if (d >= '0' && d <= '9') dv = (unsigned long)(d - '0');
                else if (d >= 'a' && d <= 'f') dv = (unsigned long)(10 + (d - 'a'));
                else dv = (unsigned long)(10 + (d - 'A'));
                v = (v << 4) | dv;
                cnt++;
            }
            if (cnt == 0) return 0;
            *out_byte = (unsigned char)(v & 0xFFUL);
            return 1;
        }
        default:
            if (ccc_pp_is_odigit(c)) {
                unsigned long v = (unsigned long)(c - '0');
                int cnt = 1;
                while (cnt < 3 && *io_pos < len && ccc_pp_is_odigit((unsigned char)s[*io_pos])) {
                    v = (v << 3) | (unsigned long)(s[(*io_pos)++] - '0');
                    cnt++;
                }
                *out_byte = (unsigned char)(v & 0xFFUL);
                return 1;
            }
            return 0;
    }
}

static int c89_parse_char_literal(const ccc_pp_tok_t *pt, ccc_c89_tok_t *out) {
    size_t i = 0U;
    size_t end;
    unsigned char ch = 0U;

    out->kind = C89_TOK_CHAR_LIT;
    out->is_wide = 0;
    if (pt->text.len < 3U) return 0;
    if (pt->text.data[0] == 'L') {
        out->is_wide = 1;
        i = 1U;
    }
    if (i + 2U > pt->text.len || pt->text.data[i] != '\'') return 0;
    if (pt->text.data[pt->text.len - 1U] != '\'') return 0;
    i++;
    end = pt->text.len - 1U;
    if (i >= end) return 0;

    if (pt->text.data[i] == '\\') {
        i++;
        if (!c89_decode_one_escape(pt->text.data, end, &i, &ch)) return 0;
    } else {
        ch = (unsigned char)pt->text.data[i++];
    }
    if (i != end) return 0;

    out->uval = (utility_u64_t)(utility_i64_t)(signed char)ch;
    out->int_rank = C89_INT_INT;
    return 1;
}

static int c89_parse_pp_number(const ccc_pp_tok_t *pt, ccc_c89_tok_t *out) {
    const char *s = pt->text.data;
    size_t len = pt->text.len;
    size_t i = 0U;
    int is_float = 0;
    int is_hex = 0;

    if (len == 0U) return 0;

    if (len >= 2U && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        is_hex = 1;
    }
    if (!is_hex) {
        size_t k;
        for (k = 0U; k < len; k++) {
            if (s[k] == '.' || s[k] == 'e' || s[k] == 'E') {
                is_float = 1;
                break;
            }
        }
    }

    if (is_float) {
        size_t num_end = len;
        ccc_c89_flt_rank_t rank = C89_FLT_DOUBLE;
        char tmp[128];
        char *endp = NULL;
        int has_dot = 0;
        int has_exp = 0;
        int digits_before = 0;
        int digits_after = 0;

        if (len > 0U && (s[len - 1U] == 'f' || s[len - 1U] == 'F')) {
            rank = C89_FLT_FLOAT;
            num_end = len - 1U;
        } else if (len > 0U && (s[len - 1U] == 'l' || s[len - 1U] == 'L')) {
            rank = C89_FLT_LDOUBLE;
            num_end = len - 1U;
        }

        i = 0U;
        while (i < num_end && ccc_pp_is_digit((unsigned char)s[i])) {
            digits_before++;
            i++;
        }
        if (i < num_end && s[i] == '.') {
            has_dot = 1;
            i++;
            while (i < num_end && ccc_pp_is_digit((unsigned char)s[i])) {
                digits_after++;
                i++;
            }
        }
        if (digits_before == 0 && digits_after == 0) return 0;
        if (i < num_end && (s[i] == 'e' || s[i] == 'E')) {
            int exp_digits = 0;
            has_exp = 1;
            i++;
            if (i < num_end && (s[i] == '+' || s[i] == '-')) i++;
            while (i < num_end && ccc_pp_is_digit((unsigned char)s[i])) {
                exp_digits++;
                i++;
            }
            if (exp_digits == 0) return 0;
        }
        if (i != num_end || (!has_dot && !has_exp)) return 0;
        if (num_end >= sizeof(tmp)) return 0;
        memcpy(tmp, s, num_end);
        tmp[num_end] = '\0';
        out->kind = C89_TOK_FLOAT_LIT;
        out->fval = strtod(tmp, &endp);
        out->flt_rank = rank;
        return 1;
    }

    /* Integer constant (strict C89: decimal, octal, hex; rejects 09, 0x, ll/ULL) */
    {
        int base = 10;
        utility_u64_t val = 0U;
        int any_digit = 0;
        int has_u = 0;
        int has_l = 0;

        if (is_hex) {
            base = 16;
            i = 2U;
        } else if (s[0] == '0') {
            base = 8;
            i = 0U;
        } else {
            base = 10;
            i = 0U;
        }

        while (i < len) {
            unsigned char c = (unsigned char)s[i];
            utility_u64_t d;
            if (base == 16 && ccc_pp_is_xdigit(c)) {
                if (c >= '0' && c <= '9') d = (utility_u64_t)(c - '0');
                else if (c >= 'a' && c <= 'f') d = (utility_u64_t)(10 + (c - 'a'));
                else d = (utility_u64_t)(10 + (c - 'A'));
                val = val * 16U + d;
                any_digit = 1;
                i++;
            } else if (base == 8 && ccc_pp_is_odigit(c)) {
                val = val * 8U + (utility_u64_t)(c - '0');
                any_digit = 1;
                i++;
            } else if (base == 10 && ccc_pp_is_digit(c)) {
                val = val * 10U + (utility_u64_t)(c - '0');
                any_digit = 1;
                i++;
            } else {
                break;
            }
        }
        if (!any_digit) return 0;

        while (i < len) {
            unsigned char c = (unsigned char)s[i];
            if ((c == 'u' || c == 'U') && !has_u) {
                has_u = 1;
                i++;
            } else if ((c == 'l' || c == 'L') && !has_l) {
                has_l = 1;
                i++;
            } else {
                /* Rejects '8'/'9' in octal (e.g. 09), 'll'/'ULL', '123abc' */
                return 0;
            }
        }

        out->kind = C89_TOK_INT_LIT;
        out->uval = val;
        if (has_u && has_l) {
            out->int_rank = C89_INT_ULONG;
        } else if (has_u) {
            out->int_rank = (val <= 0xFFFFFFFFUL) ? C89_INT_UINT : C89_INT_ULONG;
        } else if (has_l) {
            if (val <= 0x7FFFFFFFFFFFFFFFUL) out->int_rank = C89_INT_LONG;
            else out->int_rank = C89_INT_ULONG;
        } else if (base == 10) {
            if (val <= 0x7FFFFFFFUL) out->int_rank = C89_INT_INT;
            else if (val <= 0x7FFFFFFFFFFFFFFFUL) out->int_rank = C89_INT_LONG;
            else out->int_rank = C89_INT_ULONG;
        } else {
            if (val <= 0x7FFFFFFFUL) out->int_rank = C89_INT_INT;
            else if (val <= 0xFFFFFFFFUL) out->int_rank = C89_INT_UINT;
            else if (val <= 0x7FFFFFFFFFFFFFFFUL) out->int_rank = C89_INT_LONG;
            else out->int_rank = C89_INT_ULONG;
        }
        return 1;
    }
}

utility_error_t ccc_c89_convert_pp_tokens(
    utility_arena_t *arena,
    utility_intern_t *intern,
    utility_diag_bag_t *diag,
    const ccc_c89_kw_table_t *kt,
    const ccc_pp_tok_t *pp_toks,
    size_t pp_count,
    ccc_c89_tokvec_t *out_toks
) {
    size_t i = 0U;
    utility_error_t rc;
    ccc_c89_tok_t tok;

    if (!arena || !intern || !kt || !out_toks) return UTILITY_ERROR_NULL_POINTER;

    while (i < pp_count) {
        const ccc_pp_tok_t *pt = &pp_toks[i];
        if (pt->kind == PP_TOK_EOF) break;
        if (pt->kind == PP_TOK_NEWLINE) {
            i++;
            continue;
        }

        memset(&tok, 0, sizeof(tok));
        tok.text = pt->text;
        tok.sym_id = pt->sym_id;
        tok.file_id = pt->file_id;
        tok.line = pt->line;
        tok.col = pt->col;

        if (pt->kind == PP_TOK_IDENT) {
            tok.kind = ccc_c89_kw_lookup(kt, pt->sym_id);
            rc = ccc_c89_tokvec_push(out_toks, &tok);
            if (rc != UTILITY_SUCCESS) return rc;
            i++;
            continue;
        }

        if (pt->kind == PP_TOK_PUNCT) {
            tok.kind = C89_TOK_PUNCT;
            rc = ccc_c89_tokvec_push(out_toks, &tok);
            if (rc != UTILITY_SUCCESS) return rc;
            i++;
            continue;
        }

        if (pt->kind == PP_TOK_PP_NUMBER) {
            if (!c89_parse_pp_number(pt, &tok)) {
                if (diag) {
                    (void)utility_diag_bag_emit(
                        diag, UTILITY_DIAG_SEV_ERROR, 2001U,
                        pt->file_id, pt->line, pt->col, (utility_u32_t)pt->text.len,
                        UTILITY_DIAG_NO_PARENT, "invalid C89 numeric constant", NULL
                    );
                }
                return UTILITY_ERROR_INVALID_INPUT;
            }
            rc = ccc_c89_tokvec_push(out_toks, &tok);
            if (rc != UTILITY_SUCCESS) return rc;
            i++;
            continue;
        }

        if (pt->kind == PP_TOK_CHAR_CONST) {
            if (!c89_parse_char_literal(pt, &tok)) {
                if (diag) {
                    (void)utility_diag_bag_emit(
                        diag, UTILITY_DIAG_SEV_ERROR, 2002U,
                        pt->file_id, pt->line, pt->col, (utility_u32_t)pt->text.len,
                        UTILITY_DIAG_NO_PARENT, "invalid C89 character constant", NULL
                    );
                }
                return UTILITY_ERROR_INVALID_INPUT;
            }
            rc = ccc_c89_tokvec_push(out_toks, &tok);
            if (rc != UTILITY_SUCCESS) return rc;
            i++;
            continue;
        }

        /* Phase 6: Adjacent string literal concatenation + escape decoding */
        if (pt->kind == PP_TOK_STR_LIT) {
            size_t j = i;
            size_t total_raw = 0U;
            int any_wide = 0;
            char *buf;
            void *mem = NULL;
            size_t out_len = 0U;

            while (j < pp_count && pp_toks[j].kind == PP_TOK_STR_LIT) {
                total_raw += pp_toks[j].text.len;
                if (pp_toks[j].text.len >= 3U && pp_toks[j].text.data[0] == 'L') {
                    any_wide = 1;
                }
                j++;
            }

            rc = utility_arena_alloc(arena, total_raw + 2U, &mem);
            if (rc != UTILITY_SUCCESS) return rc;
            buf = (char *)mem;

            while (i < j) {
                const ccc_pp_tok_t *sp = &pp_toks[i];
                size_t k = 0U;
                size_t end;
                if (sp->text.len < 2U) return UTILITY_ERROR_INVALID_INPUT;
                if (sp->text.data[0] == 'L') k = 1U;
                if (k >= sp->text.len || sp->text.data[k] != '"' ||
                    sp->text.data[sp->text.len - 1U] != '"') {
                    return UTILITY_ERROR_INVALID_INPUT;
                }
                k++;
                end = sp->text.len - 1U;
                while (k < end) {
                    if (sp->text.data[k] == '\\') {
                        unsigned char dec = 0U;
                        k++;
                        if (!c89_decode_one_escape(sp->text.data, end, &k, &dec)) {
                            if (diag) {
                                (void)utility_diag_bag_emit(
                                    diag, UTILITY_DIAG_SEV_ERROR, 2003U,
                                    sp->file_id, sp->line, sp->col, 2U,
                                    UTILITY_DIAG_NO_PARENT, "invalid escape sequence in string literal", NULL
                                );
                            }
                            return UTILITY_ERROR_INVALID_INPUT;
                        }
                        buf[out_len++] = (char)dec;
                    } else {
                        buf[out_len++] = sp->text.data[k++];
                    }
                }
                i++;
            }
            buf[out_len] = '\0';
            tok.kind = C89_TOK_STR_LIT;
            tok.text.data = buf;
            tok.text.len = out_len;
            tok.is_wide = any_wide;
            rc = ccc_c89_tokvec_push(out_toks, &tok);
            if (rc != UTILITY_SUCCESS) return rc;
            continue;
        }

        /* Stray token */
        if (diag) {
            (void)utility_diag_bag_emit(
                diag, UTILITY_DIAG_SEV_ERROR, 2004U,
                pt->file_id, pt->line, pt->col, 1U,
                UTILITY_DIAG_NO_PARENT, "stray character in C89 translation unit", NULL
            );
        }
        return UTILITY_ERROR_INVALID_INPUT;
    }

    memset(&tok, 0, sizeof(tok));
    tok.kind = C89_TOK_EOF;
    tok.text = utility_slice_empty();
    tok.sym_id = UTILITY_SYM_INVALID;
    return ccc_c89_tokvec_push(out_toks, &tok);
}
