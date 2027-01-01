/******************************************************************************
- Filename:    utility_preproc_scanner.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room ANSI C89 Preprocessor Scanner (Translation
               Phases 1-3: trigraphs, backslash-newline splicing, comment-to-
               space replacement, pp-token lexing).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_preproc_scanner.h"

int ccc_pp_is_alpha(unsigned char c) {
    return (c >= (unsigned char)'a' && c <= (unsigned char)'z') ||
           (c >= (unsigned char)'A' && c <= (unsigned char)'Z');
}

int ccc_pp_is_digit(unsigned char c) {
    return (c >= (unsigned char)'0' && c <= (unsigned char)'9');
}

int ccc_pp_is_xdigit(unsigned char c) {
    return ccc_pp_is_digit(c) ||
           (c >= (unsigned char)'a' && c <= (unsigned char)'f') ||
           (c >= (unsigned char)'A' && c <= (unsigned char)'F');
}

int ccc_pp_is_odigit(unsigned char c) {
    return (c >= (unsigned char)'0' && c <= (unsigned char)'7');
}

int ccc_pp_is_ident_start(unsigned char c) {
    return ccc_pp_is_alpha(c) || c == (unsigned char)'_';
}

int ccc_pp_is_ident_cont(unsigned char c) {
    return ccc_pp_is_alpha(c) || ccc_pp_is_digit(c) || c == (unsigned char)'_';
}

int ccc_pp_is_hspace(unsigned char c) {
    return c == (unsigned char)' ' || c == (unsigned char)'\t' ||
           c == (unsigned char)'\v' || c == (unsigned char)'\f';
}

void ccc_pp_tokvec_init(ccc_pp_tokvec_t *v) {
    if (!v) return;
    v->items = NULL;
    v->count = 0U;
    v->cap = 0U;
}

void ccc_pp_tokvec_destroy(ccc_pp_tokvec_t *v) {
    if (!v) return;
    if (v->items) {
        free(v->items);
        v->items = NULL;
    }
    v->count = 0U;
    v->cap = 0U;
}

void ccc_pp_tokvec_clear(ccc_pp_tokvec_t *v) {
    if (!v) return;
    v->count = 0U;
}

utility_error_t ccc_pp_tokvec_reserve(ccc_pp_tokvec_t *v, size_t need) {
    size_t new_cap;
    ccc_pp_tok_t *new_items;
    if (!v) return UTILITY_ERROR_NULL_POINTER;
    if (need <= v->cap) return UTILITY_SUCCESS;
    new_cap = (v->cap == 0U) ? 64U : v->cap;
    while (new_cap < need) {
        if (new_cap > (SIZE_MAX / 2U) / sizeof(ccc_pp_tok_t)) {
            return UTILITY_ERROR_SIZE_LIMIT;
        }
        new_cap *= 2U;
    }
    new_items = (ccc_pp_tok_t *)realloc(v->items, new_cap * sizeof(ccc_pp_tok_t));
    if (!new_items) return UTILITY_ERROR_MEMORY_ALLOCATION;
    v->items = new_items;
    v->cap = new_cap;
    return UTILITY_SUCCESS;
}

utility_error_t ccc_pp_tokvec_push(ccc_pp_tokvec_t *v, const ccc_pp_tok_t *tok) {
    utility_error_t rc;
    if (!v || !tok) return UTILITY_ERROR_NULL_POINTER;
    if (v->count >= v->cap) {
        rc = ccc_pp_tokvec_reserve(v, v->count + 1U);
        if (rc != UTILITY_SUCCESS) return rc;
    }
    v->items[v->count++] = *tok;
    return UTILITY_SUCCESS;
}

static unsigned char pp_map_trigraph(unsigned char c) {
    switch (c) {
        case '=':  return (unsigned char)'#';
        case '/':  return (unsigned char)'\\';
        case '\'': return (unsigned char)'^';
        case '(':  return (unsigned char)'[';
        case ')':  return (unsigned char)']';
        case '!':  return (unsigned char)'|';
        case '<':  return (unsigned char)'{';
        case '>':  return (unsigned char)'}';
        case '-':  return (unsigned char)'~';
        default:   return 0U;
    }
}

/*
 * Phase 1 & 2 physical normalization:
 *   - Converts CRLF / CR to LF.
 *   - Applies ANSI C89 trigraphs when CCC_PP_FLAG_TRIGRAPHS is enabled.
 *   - Removes backslash-newline line splices while storing exact original
 *     1-based physical line and column for every remaining byte.
 */
typedef struct {
    char          *buf;
    utility_u32_t *lines;
    utility_u32_t *cols;
    size_t         len;
} pp_norm_buf_t;

static utility_error_t pp_normalize_phase12(
    utility_arena_t *arena,
    utility_diag_bag_t *diag,
    utility_sym_id_t file_id,
    utility_slice_t src,
    utility_u32_t flags,
    pp_norm_buf_t *out
) {
    char *p1_buf = NULL;
    utility_u32_t *p1_lines = NULL;
    utility_u32_t *p1_cols = NULL;
    size_t p1_len = 0U;
    size_t i = 0U;
    utility_u32_t cur_line = 1U;
    utility_u32_t cur_col = 1U;
    void *raw_ptr = NULL;
    utility_error_t rc;
    int ended_with_nl = 0;

    if (!arena || !out) return UTILITY_ERROR_NULL_POINTER;
    out->buf = NULL;
    out->lines = NULL;
    out->cols = NULL;
    out->len = 0U;

    /* Allocate phase-1 buffer (bounded by src.len + 1) */
    rc = utility_arena_alloc(arena, src.len + 1U, &raw_ptr);
    if (rc != UTILITY_SUCCESS) return rc;
    p1_buf = (char *)raw_ptr;

    rc = utility_arena_alloc(arena, (src.len + 1U) * sizeof(utility_u32_t), &raw_ptr);
    if (rc != UTILITY_SUCCESS) return rc;
    p1_lines = (utility_u32_t *)raw_ptr;

    rc = utility_arena_alloc(arena, (src.len + 1U) * sizeof(utility_u32_t), &raw_ptr);
    if (rc != UTILITY_SUCCESS) return rc;
    p1_cols = (utility_u32_t *)raw_ptr;

    /* Phase 1: newline normalization + optional trigraphs */
    while (i < src.len) {
        unsigned char ch = (unsigned char)src.data[i];
        if ((flags & CCC_PP_FLAG_TRIGRAPHS) != 0U &&
            ch == (unsigned char)'?' && i + 2U < src.len &&
            (unsigned char)src.data[i + 1U] == (unsigned char)'?') {
            unsigned char mapped = pp_map_trigraph((unsigned char)src.data[i + 2U]);
            if (mapped != 0U) {
                p1_buf[p1_len] = (char)mapped;
                p1_lines[p1_len] = cur_line;
                p1_cols[p1_len] = cur_col;
                p1_len++;
                i += 3U;
                cur_col += 3U;
                continue;
            }
        }
        if (ch == (unsigned char)'\r') {
            p1_buf[p1_len] = '\n';
            p1_lines[p1_len] = cur_line;
            p1_cols[p1_len] = cur_col;
            p1_len++;
            if (i + 1U < src.len && (unsigned char)src.data[i + 1U] == (unsigned char)'\n') {
                i += 2U;
            } else {
                i += 1U;
            }
            cur_line++;
            cur_col = 1U;
            continue;
        }
        p1_buf[p1_len] = (char)ch;
        p1_lines[p1_len] = cur_line;
        p1_cols[p1_len] = cur_col;
        p1_len++;
        i++;
        if (ch == (unsigned char)'\n') {
            cur_line++;
            cur_col = 1U;
        } else {
            cur_col++;
        }
    }
    p1_buf[p1_len] = '\0';

    if (p1_len > 0U) {
        ended_with_nl = (p1_buf[p1_len - 1U] == '\n') ? 1 : 0;
        if (!ended_with_nl && diag && (flags & CCC_PP_FLAG_PEDANTIC_EOF_NL) != 0U) {
            (void)utility_diag_bag_emit(
                diag,
                UTILITY_DIAG_SEV_WARN,
                1001U,
                file_id,
                p1_lines[p1_len - 1U],
                p1_cols[p1_len - 1U],
                1U,
                UTILITY_DIAG_NO_PARENT,
                "no newline at end of file",
                NULL
            );
        }
    }

    /* Phase 2: backslash-newline line splicing in place */
    {
        size_t rd = 0U;
        size_t wr = 0U;
        while (rd < p1_len) {
            if (p1_buf[rd] == '\\' && rd + 1U < p1_len && p1_buf[rd + 1U] == '\n') {
                rd += 2U;
                continue;
            }
            p1_buf[wr] = p1_buf[rd];
            p1_lines[wr] = p1_lines[rd];
            p1_cols[wr] = p1_cols[rd];
            wr++;
            rd++;
        }
        p1_buf[wr] = '\0';
        p1_lines[wr] = cur_line;
        p1_cols[wr] = cur_col;
        out->buf = p1_buf;
        out->lines = p1_lines;
        out->cols = p1_cols;
        out->len = wr;
    }

    return UTILITY_SUCCESS;
}

static size_t pp_match_punct(const char *s, size_t rem) {
    if (rem >= 3U) {
        if ((s[0] == '.' && s[1] == '.' && s[2] == '.') ||
            (s[0] == '<' && s[1] == '<' && s[2] == '=') ||
            (s[0] == '>' && s[1] == '>' && s[2] == '=')) {
            return 3U;
        }
    }
    if (rem >= 2U) {
        char a = s[0];
        char b = s[1];
        if ((a == '#' && b == '#') ||
            (a == '-' && b == '>') ||
            (a == '+' && b == '+') ||
            (a == '-' && b == '-') ||
            (a == '<' && b == '<') ||
            (a == '>' && b == '>') ||
            (a == '<' && b == '=') ||
            (a == '>' && b == '=') ||
            (a == '=' && b == '=') ||
            (a == '!' && b == '=') ||
            (a == '&' && b == '&') ||
            (a == '|' && b == '|') ||
            (a == '+' && b == '=') ||
            (a == '-' && b == '=') ||
            (a == '*' && b == '=') ||
            (a == '/' && b == '=') ||
            (a == '%' && b == '=') ||
            (a == '&' && b == '=') ||
            (a == '^' && b == '=') ||
            (a == '|' && b == '=')) {
            return 2U;
        }
    }
    if (rem >= 1U) {
        switch (s[0]) {
            case '[': case ']': case '(': case ')': case '{': case '}':
            case '.': case '&': case '*': case '+': case '-': case '~':
            case '!': case '/': case '%': case '<': case '>': case '^':
            case '|': case '?': case ':': case ';': case '=': case ',':
            case '#':
                return 1U;
            default:
                break;
        }
    }
    return 0U;
}

utility_error_t ccc_pp_scan_source(
    utility_arena_t *arena,
    utility_intern_t *intern,
    utility_diag_bag_t *diag,
    utility_sym_id_t file_id,
    utility_slice_t src,
    utility_u32_t flags,
    int header_mode_hint,
    ccc_pp_tokvec_t *out_tokens
) {
    pp_norm_buf_t nb;
    size_t pos = 0U;
    int at_bol = 1;
    int had_space = 0;
    int expect_include_header = header_mode_hint ? 1 : 0;
    int line_has_hash = 0;
    utility_error_t rc;
    ccc_pp_tok_t tok;

    if (!arena || !intern || !out_tokens) return UTILITY_ERROR_NULL_POINTER;

    rc = pp_normalize_phase12(arena, diag, file_id, src, flags, &nb);
    if (rc != UTILITY_SUCCESS) return rc;

    while (pos < nb.len) {
        unsigned char c = (unsigned char)nb.buf[pos];
        size_t start;
        utility_u32_t tok_line;
        utility_u32_t tok_col;

        /* Horizontal whitespace */
        if (ccc_pp_is_hspace(c)) {
            had_space = 1;
            pos++;
            continue;
        }

        /* Newline */
        if (c == (unsigned char)'\n') {
            memset(&tok, 0, sizeof(tok));
            tok.kind = PP_TOK_NEWLINE;
            tok.flags = (at_bol ? CCC_PP_TOK_FLAG_BOL : 0U) |
                        (had_space ? CCC_PP_TOK_FLAG_HAS_SPACE : 0U);
            tok.text.data = nb.buf + pos;
            tok.text.len = 1U;
            tok.sym_id = UTILITY_SYM_INVALID;
            tok.file_id = file_id;
            tok.line = nb.lines[pos];
            tok.col = nb.cols[pos];
            rc = ccc_pp_tokvec_push(out_tokens, &tok);
            if (rc != UTILITY_SUCCESS) return rc;
            pos++;
            at_bol = 1;
            had_space = 0;
            line_has_hash = 0;
            expect_include_header = header_mode_hint ? 1 : 0;
            continue;
        }

        /* Block comment: replaced by a single logical space */
        if (c == (unsigned char)'/' && pos + 1U < nb.len &&
            nb.buf[pos + 1U] == '*') {
            utility_u32_t c_line = nb.lines[pos];
            utility_u32_t c_col = nb.cols[pos];
            int closed = 0;
            pos += 2U;
            while (pos + 1U < nb.len) {
                if (nb.buf[pos] == '*' && nb.buf[pos + 1U] == '/') {
                    pos += 2U;
                    closed = 1;
                    break;
                }
                pos++;
            }
            if (!closed) {
                if (diag) {
                    (void)utility_diag_bag_emit(
                        diag,
                        UTILITY_DIAG_SEV_ERROR,
                        1002U,
                        file_id,
                        c_line,
                        c_col,
                        2U,
                        UTILITY_DIAG_NO_PARENT,
                        "unterminated block comment",
                        NULL
                    );
                }
                return UTILITY_ERROR_INVALID_INPUT;
            }
            had_space = 1;
            continue;
        }

        /* Optional C99 line comment (DISABLED in strict C89 mode!) */
        if ((flags & CCC_PP_FLAG_C99_LINE_COMMENTS) != 0U &&
            c == (unsigned char)'/' && pos + 1U < nb.len &&
            nb.buf[pos + 1U] == '/') {
            pos += 2U;
            while (pos < nb.len && nb.buf[pos] != '\n') {
                pos++;
            }
            had_space = 1;
            continue;
        }

        start = pos;
        tok_line = nb.lines[pos];
        tok_col = nb.cols[pos];

        memset(&tok, 0, sizeof(tok));
        tok.flags = (at_bol ? CCC_PP_TOK_FLAG_BOL : 0U) |
                    (had_space ? CCC_PP_TOK_FLAG_HAS_SPACE : 0U);
        tok.sym_id = UTILITY_SYM_INVALID;
        tok.file_id = file_id;
        tok.line = tok_line;
        tok.col = tok_col;

        /* Header name (<...> or "...") ONLY inside #include directive */
        if (expect_include_header && (c == (unsigned char)'<' || c == (unsigned char)'"')) {
            unsigned char close_ch = (c == (unsigned char)'<') ? (unsigned char)'>' : (unsigned char)'"';
            pos++;
            while (pos < nb.len && (unsigned char)nb.buf[pos] != close_ch &&
                   nb.buf[pos] != '\n') {
                pos++;
            }
            if (pos >= nb.len || (unsigned char)nb.buf[pos] != close_ch) {
                if (diag) {
                    (void)utility_diag_bag_emit(
                        diag,
                        UTILITY_DIAG_SEV_ERROR,
                        1003U,
                        file_id,
                        tok_line,
                        tok_col,
                        1U,
                        UTILITY_DIAG_NO_PARENT,
                        "unterminated header name in #include",
                        NULL
                    );
                }
                return UTILITY_ERROR_INVALID_INPUT;
            }
            pos++;
            tok.kind = PP_TOK_HEADER_NAME;
            tok.text.data = nb.buf + start;
            tok.text.len = pos - start;
            rc = ccc_pp_tokvec_push(out_tokens, &tok);
            if (rc != UTILITY_SUCCESS) return rc;
            at_bol = 0;
            had_space = 0;
            expect_include_header = 0;
            continue;
        }

        /* Wide string or char literal: L"..." or L'...' */
        if (c == (unsigned char)'L' && pos + 1U < nb.len &&
            (nb.buf[pos + 1U] == '"' || nb.buf[pos + 1U] == '\'')) {
            char quote = nb.buf[pos + 1U];
            pos += 2U;
            while (pos < nb.len && nb.buf[pos] != quote && nb.buf[pos] != '\n') {
                if (nb.buf[pos] == '\\' && pos + 1U < nb.len && nb.buf[pos + 1U] != '\n') {
                    pos += 2U;
                } else {
                    pos++;
                }
            }
            if (pos >= nb.len || nb.buf[pos] != quote) {
                if (diag) {
                    (void)utility_diag_bag_emit(
                        diag, UTILITY_DIAG_SEV_ERROR, 1004U, file_id,
                        tok_line, tok_col, 2U, UTILITY_DIAG_NO_PARENT,
                        "unterminated wide string or character literal", NULL
                    );
                }
                return UTILITY_ERROR_INVALID_INPUT;
            }
            pos++;
            tok.kind = (quote == '"') ? PP_TOK_STR_LIT : PP_TOK_CHAR_CONST;
            tok.text.data = nb.buf + start;
            tok.text.len = pos - start;
            rc = ccc_pp_tokvec_push(out_tokens, &tok);
            if (rc != UTILITY_SUCCESS) return rc;
            at_bol = 0;
            had_space = 0;
            expect_include_header = 0;
            continue;
        }

        /* String literal or character constant */
        if (c == (unsigned char)'"' || c == (unsigned char)'\'') {
            char quote = (char)c;
            pos++;
            while (pos < nb.len && nb.buf[pos] != quote && nb.buf[pos] != '\n') {
                if (nb.buf[pos] == '\\' && pos + 1U < nb.len && nb.buf[pos + 1U] != '\n') {
                    pos += 2U;
                } else {
                    pos++;
                }
            }
            if (pos >= nb.len || nb.buf[pos] != quote) {
                if (diag) {
                    (void)utility_diag_bag_emit(
                        diag, UTILITY_DIAG_SEV_ERROR, 1005U, file_id,
                        tok_line, tok_col, 1U, UTILITY_DIAG_NO_PARENT,
                        (quote == '"') ? "unterminated string literal" : "unterminated character constant",
                        NULL
                    );
                }
                return UTILITY_ERROR_INVALID_INPUT;
            }
            pos++;
            tok.kind = (quote == '"') ? PP_TOK_STR_LIT : PP_TOK_CHAR_CONST;
            tok.text.data = nb.buf + start;
            tok.text.len = pos - start;
            rc = ccc_pp_tokvec_push(out_tokens, &tok);
            if (rc != UTILITY_SUCCESS) return rc;
            at_bol = 0;
            had_space = 0;
            expect_include_header = 0;
            continue;
        }

        /* Identifier */
        if (ccc_pp_is_ident_start(c)) {
            utility_sym_id_t sid = UTILITY_SYM_INVALID;
            pos++;
            while (pos < nb.len && ccc_pp_is_ident_cont((unsigned char)nb.buf[pos])) {
                pos++;
            }
            tok.kind = PP_TOK_IDENT;
            tok.text.data = nb.buf + start;
            tok.text.len = pos - start;
            rc = utility_intern_slice(intern, tok.text, &sid);
            if (rc != UTILITY_SUCCESS) return rc;
            tok.sym_id = sid;
            rc = ccc_pp_tokvec_push(out_tokens, &tok);
            if (rc != UTILITY_SUCCESS) return rc;

            if (line_has_hash == 1 && utility_slice_eq_cstr(tok.text, "include")) {
                expect_include_header = 1;
            } else {
                expect_include_header = 0;
            }
            line_has_hash = 0;
            at_bol = 0;
            had_space = 0;
            continue;
        }

        /* pp-number: digit or '.' followed by digit */
        if (ccc_pp_is_digit(c) ||
            (c == (unsigned char)'.' && pos + 1U < nb.len &&
             ccc_pp_is_digit((unsigned char)nb.buf[pos + 1U]))) {
            pos++;
            while (pos < nb.len) {
                unsigned char nc = (unsigned char)nb.buf[pos];
                if ((nc == (unsigned char)'e' || nc == (unsigned char)'E') &&
                    pos + 1U < nb.len &&
                    (nb.buf[pos + 1U] == '+' || nb.buf[pos + 1U] == '-')) {
                    pos += 2U;
                    continue;
                }
                if (ccc_pp_is_ident_cont(nc) || nc == (unsigned char)'.') {
                    pos++;
                    continue;
                }
                break;
            }
            tok.kind = PP_TOK_PP_NUMBER;
            tok.text.data = nb.buf + start;
            tok.text.len = pos - start;
            rc = ccc_pp_tokvec_push(out_tokens, &tok);
            if (rc != UTILITY_SUCCESS) return rc;
            at_bol = 0;
            had_space = 0;
            line_has_hash = 0;
            expect_include_header = 0;
            continue;
        }

        /* Punctuator */
        {
            size_t plen = pp_match_punct(nb.buf + pos, nb.len - pos);
            if (plen > 0U) {
                tok.kind = PP_TOK_PUNCT;
                tok.text.data = nb.buf + start;
                tok.text.len = plen;
                pos += plen;
                rc = ccc_pp_tokvec_push(out_tokens, &tok);
                if (rc != UTILITY_SUCCESS) return rc;
                if (at_bol && plen == 1U && tok.text.data[0] == '#') {
                    line_has_hash = 1;
                } else {
                    line_has_hash = 0;
                }
                at_bol = 0;
                had_space = 0;
                expect_include_header = 0;
                continue;
            }
        }

        /* Stray single character (PP_TOK_OTHER) */
        tok.kind = PP_TOK_OTHER;
        tok.text.data = nb.buf + start;
        tok.text.len = 1U;
        pos++;
        rc = ccc_pp_tokvec_push(out_tokens, &tok);
        if (rc != UTILITY_SUCCESS) return rc;
        at_bol = 0;
        had_space = 0;
        line_has_hash = 0;
        expect_include_header = 0;
    }

    /* Emit EOF sentinel */
    memset(&tok, 0, sizeof(tok));
    tok.kind = PP_TOK_EOF;
    tok.flags = at_bol ? CCC_PP_TOK_FLAG_BOL : 0U;
    tok.text = utility_slice_empty();
    tok.sym_id = UTILITY_SYM_INVALID;
    tok.file_id = file_id;
    tok.line = (nb.len > 0U) ? nb.lines[nb.len - 1U] : 1U;
    tok.col = (nb.len > 0U) ? nb.cols[nb.len - 1U] : 1U;
    return ccc_pp_tokvec_push(out_tokens, &tok);
}

utility_error_t ccc_pp_lex_single_pasted(
    utility_arena_t *arena,
    utility_intern_t *intern,
    utility_slice_t pasted_text,
    utility_u32_t flags,
    ccc_pp_tok_t *out_tok
) {
    ccc_pp_tokvec_t tv;
    utility_error_t rc;
    size_t i;
    size_t real_count = 0U;
    ccc_pp_tok_t single;

    if (!arena || !intern || !out_tok) return UTILITY_ERROR_NULL_POINTER;
    memset(&single, 0, sizeof(single));
    ccc_pp_tokvec_init(&tv);

    rc = ccc_pp_scan_source(
        arena,
        intern,
        NULL,
        UTILITY_SYM_INVALID,
        pasted_text,
        flags & (~CCC_PP_FLAG_PEDANTIC_EOF_NL),
        0,
        &tv
    );
    if (rc != UTILITY_SUCCESS) {
        ccc_pp_tokvec_destroy(&tv);
        return UTILITY_ERROR_INVALID_INPUT;
    }

    for (i = 0U; i < tv.count; i++) {
        if (tv.items[i].kind == PP_TOK_EOF) {
            break;
        }
        if (tv.items[i].kind == PP_TOK_NEWLINE) {
            ccc_pp_tokvec_destroy(&tv);
            return UTILITY_ERROR_INVALID_INPUT;
        }
        if (real_count == 0U) {
            single = tv.items[i];
        }
        real_count++;
    }
    ccc_pp_tokvec_destroy(&tv);

    if (real_count != 1U) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    *out_tok = single;
    return UTILITY_SUCCESS;
}
