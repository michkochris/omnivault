/******************************************************************************
- Filename:    utility_lexer.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Zero-Heap Pull Tokenizer / Scanner Implementation
               (Pure ANSI C89, Zero I/O, Zero <ctype.h>, Zero Heap).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_lexer.h"

/* ============================================================================
 * Pure ASCII Classifiers (Zero <ctype.h>, Safe for 0x80..0xFF)
 * ============================================================================ */

static int lex_is_alpha(unsigned char c) {
    return ((c >= (unsigned char)'A' && c <= (unsigned char)'Z') ||
            (c >= (unsigned char)'a' && c <= (unsigned char)'z') ||
            c == (unsigned char)'_') ? 1 : 0;
}

static int lex_is_digit(unsigned char c) {
    return (c >= (unsigned char)'0' && c <= (unsigned char)'9') ? 1 : 0;
}

static int lex_is_alnum(unsigned char c) {
    return (lex_is_alpha(c) || lex_is_digit(c)) ? 1 : 0;
}

static int lex_is_xdigit(unsigned char c) {
    return (lex_is_digit(c) ||
            (c >= (unsigned char)'a' && c <= (unsigned char)'f') ||
            (c >= (unsigned char)'A' && c <= (unsigned char)'F')) ? 1 : 0;
}

/*
 * Horizontal whitespace ONLY (never '\n'; bare '\r' not followed by '\n' is
 * handled explicitly by lex_is_horiz_ws_at so EMIT_WS and EMIT_NEWLINE stay
 * completely independent).
 */
static int lex_is_horiz_ws_at(const utility_lexer_t *lex, size_t pos) {
    unsigned char c;
    if (pos >= lex->input.len) {
        return 0;
    }
    c = (unsigned char)lex->input.data[pos];
    if (c == (unsigned char)' '  ||
        c == (unsigned char)'\t' ||
        c == (unsigned char)'\v' ||
        c == (unsigned char)'\f') {
        return 1;
    }
    if (c == (unsigned char)'\r') {
        if (pos + 1U < lex->input.len &&
            (unsigned char)lex->input.data[pos + 1U] == (unsigned char)'\n') {
            return 0; /* CRLF is a newline, not horizontal whitespace */
        }
        return 1; /* Bare CR is horizontal whitespace (no line increment) */
    }
    return 0;
}

static int lex_is_newline_at(const utility_lexer_t *lex, size_t pos) {
    unsigned char c;
    if (pos >= lex->input.len) {
        return 0;
    }
    c = (unsigned char)lex->input.data[pos];
    if (c == (unsigned char)'\n') {
        return 1;
    }
    if (c == (unsigned char)'\r' &&
        pos + 1U < lex->input.len &&
        (unsigned char)lex->input.data[pos + 1U] == (unsigned char)'\n') {
        return 1;
    }
    return 0;
}

static int lex_match_slice_at(const utility_lexer_t *lex, size_t pos, utility_slice_t pat) {
    if (pat.len == 0U || pat.data == NULL) {
        return 0;
    }
    if (pos > lex->input.len || pat.len > lex->input.len - pos) {
        return 0;
    }
    return (memcmp(lex->input.data + pos, pat.data, pat.len) == 0) ? 1 : 0;
}

static int lex_match_cstr_at(const utility_lexer_t *lex, size_t pos, const char *lit, size_t len) {
    if (pos > lex->input.len || len > lex->input.len - pos) {
        return 0;
    }
    return (memcmp(lex->input.data + pos, lit, len) == 0) ? 1 : 0;
}

/* Advance cursor by one logical unit (CRLF counts as one newline increment). */
static void lex_advance_one(utility_lexer_t *lex, utility_u32_t *tok_flags) {
    unsigned char c;
    if (lex->pos >= lex->input.len) {
        return;
    }
    c = (unsigned char)lex->input.data[lex->pos];
    if (c == (unsigned char)'\r' &&
        lex->pos + 1U < lex->input.len &&
        (unsigned char)lex->input.data[lex->pos + 1U] == (unsigned char)'\n') {
        lex->pos += 2U;
        lex->line += 1U;
        lex->col = 1U;
        if (tok_flags != NULL) {
            *tok_flags |= UTILITY_TOK_FLAG_HAS_NEWLINE;
        }
        return;
    }
    if (c == (unsigned char)'\n') {
        lex->pos += 1U;
        lex->line += 1U;
        lex->col = 1U;
        if (tok_flags != NULL) {
            *tok_flags |= UTILITY_TOK_FLAG_HAS_NEWLINE;
        }
        return;
    }
    lex->pos += 1U;
    lex->col += 1U;
}

/* Advance cursor across exactly `count` bytes with accurate CRLF line/col tracking. */
static void lex_advance_n(utility_lexer_t *lex, size_t count, utility_u32_t *tok_flags) {
    size_t target;
    if (count == 0U || lex->pos >= lex->input.len) {
        return;
    }
    if (count > lex->input.len - lex->pos) {
        target = lex->input.len;
    } else {
        target = lex->pos + count;
    }
    while (lex->pos < target) {
        if ((unsigned char)lex->input.data[lex->pos] == (unsigned char)'\r' &&
            lex->pos + 1U < target &&
            (unsigned char)lex->input.data[lex->pos + 1U] == (unsigned char)'\n') {
            lex->pos += 2U;
            lex->line += 1U;
            lex->col = 1U;
            if (tok_flags != NULL) {
                *tok_flags |= UTILITY_TOK_FLAG_HAS_NEWLINE;
            }
        } else {
            lex_advance_one(lex, tok_flags);
        }
    }
}

static utility_slice_t lex_make_slice(const utility_lexer_t *lex, size_t start, size_t end) {
    utility_slice_t s;
    if (end <= start || lex->input.data == NULL || start >= lex->input.len) {
        return utility_slice_empty();
    }
    s.data = lex->input.data + start;
    s.len = end - start;
    return s;
}

static void lex_token_zero(utility_token_t *tok, size_t line, size_t col, size_t offset) {
    tok->kind = UTILITY_TOK_EOF;
    tok->flags = UTILITY_TOK_FLAG_NONE;
    tok->lexeme = utility_slice_empty();
    tok->payload = utility_slice_empty();
    tok->sym_id = UTILITY_SYM_INVALID;
    tok->line = line;
    tok->col = col;
    tok->offset = offset;
}

static utility_error_t lex_fail(
    utility_token_t *out,
    utility_diag_t *diag,
    utility_error_t code,
    size_t line,
    size_t col,
    size_t offset,
    const char *msg
) {
    lex_token_zero(out, line, col, offset);
    out->kind = UTILITY_TOK_ERROR;
    utility_diag_set(diag, code, line, col, offset, msg);
    return code;
}

/* ============================================================================
 * Presets & Initialization
 * ============================================================================ */

utility_lexer_cfg_t utility_lexer_cfg_default(void) {
    utility_lexer_cfg_t cfg;
    cfg.lquote = utility_slice_empty();
    cfg.rquote = utility_slice_empty();
    cfg.comment_start = utility_slice_empty();
    cfg.comment_end = utility_slice_empty();
    cfg.flags = UTILITY_LEX_FLAG_NUMBERS |
                UTILITY_LEX_FLAG_C_STRINGS |
                UTILITY_LEX_FLAG_C_OPS;
    return cfg;
}

utility_lexer_cfg_t utility_lexer_cfg_config(void) {
    utility_lexer_cfg_t cfg;
    cfg.lquote = utility_slice_empty();
    cfg.rquote = utility_slice_empty();
    cfg.comment_start = utility_slice_empty();
    cfg.comment_end = utility_slice_empty();
    cfg.flags = UTILITY_LEX_FLAG_HASH_COMMENTS |
                UTILITY_LEX_FLAG_C_STRINGS |
                UTILITY_LEX_FLAG_NUMBERS |
                UTILITY_LEX_FLAG_EMIT_NEWLINE;
    return cfg;
}

utility_lexer_cfg_t utility_lexer_cfg_m4(void) {
    utility_lexer_cfg_t cfg;
    cfg.lquote = utility_slice_from_cstr("`");
    cfg.rquote = utility_slice_from_cstr("'");
    cfg.comment_start = utility_slice_from_cstr("#");
    cfg.comment_end = utility_slice_empty();
    cfg.flags = UTILITY_LEX_FLAG_EMIT_WS |
                UTILITY_LEX_FLAG_EMIT_NEWLINE |
                UTILITY_LEX_FLAG_EMIT_COMMENTS |
                UTILITY_LEX_FLAG_NESTED_QUOTES |
                UTILITY_LEX_FLAG_NUMBERS;
    return cfg;
}

utility_lexer_cfg_t utility_lexer_cfg_shell(void) {
    utility_lexer_cfg_t cfg;
    cfg.lquote = utility_slice_empty();
    cfg.rquote = utility_slice_empty();
    cfg.comment_start = utility_slice_empty();
    cfg.comment_end = utility_slice_empty();
    /* Note: C_STRINGS is intentionally OFF so omniash drives SQUOTE/DQUOTE modes. */
    cfg.flags = UTILITY_LEX_FLAG_HASH_COMMENTS |
                UTILITY_LEX_FLAG_EMIT_NEWLINE |
                UTILITY_LEX_FLAG_NUMBERS |
                UTILITY_LEX_FLAG_SHELL_OPS;
    return cfg;
}

utility_lexer_cfg_t utility_lexer_cfg_c89(void) {
    utility_lexer_cfg_t cfg;
    cfg.lquote = utility_slice_empty();
    cfg.rquote = utility_slice_empty();
    cfg.comment_start = utility_slice_empty();
    cfg.comment_end = utility_slice_empty();
    cfg.flags = UTILITY_LEX_FLAG_C_COMMENTS |
                UTILITY_LEX_FLAG_C_STRINGS |
                UTILITY_LEX_FLAG_NUMBERS |
                UTILITY_LEX_FLAG_PP_NUMBERS |
                UTILITY_LEX_FLAG_C_OPS;
    return cfg;
}

static utility_error_t lex_validate_cfg(const utility_lexer_cfg_t *cfg) {
    if (!utility_slice_is_valid(cfg->lquote) ||
        !utility_slice_is_valid(cfg->rquote) ||
        !utility_slice_is_valid(cfg->comment_start) ||
        !utility_slice_is_valid(cfg->comment_end)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    /* Reject one-sided empty quote delimiters */
    if ((cfg->lquote.len == 0U) != (cfg->rquote.len == 0U)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    /* Reject comment_end without comment_start */
    if (cfg->comment_start.len == 0U && cfg->comment_end.len > 0U) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    return UTILITY_SUCCESS;
}

utility_error_t utility_lexer_init(
    utility_lexer_t *lex,
    utility_slice_t input,
    const utility_lexer_cfg_t *cfg,
    utility_intern_t *intern
) {
    utility_lexer_cfg_t effective;
    utility_error_t err;

    if (lex == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(input)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    effective = (cfg != NULL) ? *cfg : utility_lexer_cfg_default();
    err = lex_validate_cfg(&effective);
    if (err != UTILITY_SUCCESS) {
        return err;
    }

    memset(lex, 0, sizeof(*lex));
    lex->input = input;
    lex->pos = 0U;
    lex->line = 1U;
    lex->col = 1U;
    lex->cfg = effective;
    lex->modes[0] = (unsigned char)UTILITY_LEX_MODE_NORMAL;
    lex->mode_depth = 1U;
    lex->heredoc_delim = utility_slice_empty();
    lex->heredoc_strip_tabs = 0;
    lex->intern = intern;
    lex->has_peek = 0;
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * Mode Stack & Runtime Delimiter Mutators
 * ============================================================================ */

utility_error_t utility_lexer_push_mode(
    utility_lexer_t *lex,
    utility_lexer_mode_t mode,
    utility_diag_t *diag
) {
    utility_diag_clear(diag);
    if (lex == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if ((int)mode < (int)UTILITY_LEX_MODE_NORMAL ||
        (int)mode > (int)UTILITY_LEX_MODE_HEREDOC) {
        utility_diag_set(diag, UTILITY_ERROR_INVALID_INPUT,
                         lex->line, lex->col, lex->pos,
                         "invalid lexer mode");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (lex->mode_depth >= UTILITY_LEX_MAX_MODE_DEPTH) {
        utility_diag_set(diag, UTILITY_ERR_SEC_BOMB_CAP,
                         lex->line, lex->col, lex->pos,
                         "lexer mode stack depth cap exceeded");
        return UTILITY_ERR_SEC_BOMB_CAP;
    }
    lex->modes[lex->mode_depth++] = (unsigned char)mode;
    lex->has_peek = 0;
    return UTILITY_SUCCESS;
}

utility_error_t utility_lexer_pop_mode(
    utility_lexer_t *lex,
    utility_lexer_mode_t *out_prev,
    utility_diag_t *diag
) {
    utility_lexer_mode_t prev;
    utility_diag_clear(diag);
    if (lex == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (lex->mode_depth <= 1U) {
        utility_diag_set(diag, UTILITY_ERROR_INVALID_INPUT,
                         lex->line, lex->col, lex->pos,
                         "cannot pop base lexer mode");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    prev = (utility_lexer_mode_t)lex->modes[--lex->mode_depth];
    if (out_prev != NULL) {
        *out_prev = prev;
    }
    lex->has_peek = 0;
    return UTILITY_SUCCESS;
}

utility_lexer_mode_t utility_lexer_current_mode(const utility_lexer_t *lex) {
    if (lex == NULL || lex->mode_depth == 0U) {
        return UTILITY_LEX_MODE_NORMAL;
    }
    return (utility_lexer_mode_t)lex->modes[lex->mode_depth - 1U];
}

size_t utility_lexer_mode_depth(const utility_lexer_t *lex) {
    if (lex == NULL) {
        return 0U;
    }
    return lex->mode_depth;
}

utility_error_t utility_lexer_set_quotes(
    utility_lexer_t *lex,
    utility_slice_t lquote,
    utility_slice_t rquote
) {
    if (lex == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(lquote) || !utility_slice_is_valid(rquote)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if ((lquote.len == 0U) != (rquote.len == 0U)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    lex->cfg.lquote = lquote;
    lex->cfg.rquote = rquote;
    lex->has_peek = 0;
    return UTILITY_SUCCESS;
}

utility_error_t utility_lexer_set_comments(
    utility_lexer_t *lex,
    utility_slice_t comment_start,
    utility_slice_t comment_end
) {
    if (lex == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(comment_start) || !utility_slice_is_valid(comment_end)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (comment_start.len == 0U && comment_end.len > 0U) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    lex->cfg.comment_start = comment_start;
    lex->cfg.comment_end = comment_end;
    lex->has_peek = 0;
    return UTILITY_SUCCESS;
}

utility_error_t utility_lexer_set_heredoc(
    utility_lexer_t *lex,
    utility_slice_t delim,
    int strip_tabs
) {
    if (lex == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(delim) || delim.len == 0U) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    lex->heredoc_delim = delim;
    lex->heredoc_strip_tabs = (strip_tabs != 0) ? 1 : 0;
    lex->has_peek = 0;
    return UTILITY_SUCCESS;
}

utility_error_t utility_lexer_position(
    const utility_lexer_t *lex,
    size_t *out_line,
    size_t *out_col,
    size_t *out_offset
) {
    if (lex == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (out_line != NULL) {
        *out_line = lex->line;
    }
    if (out_col != NULL) {
        *out_col = lex->col;
    }
    if (out_offset != NULL) {
        *out_offset = lex->pos;
    }
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * Specialized Mode Scanners (SQUOTE, DQUOTE, HEREDOC, ARITH)
 * ============================================================================ */

static utility_error_t lex_scan_squote(
    utility_lexer_t *lex,
    utility_token_t *out,
    utility_diag_t *diag
) {
    size_t start_pos = lex->pos;
    size_t start_line = lex->line;
    size_t start_col = lex->col;
    utility_u32_t tflags = UTILITY_TOK_FLAG_NONE;

    if (lex->pos >= lex->input.len) {
        lex_token_zero(out, start_line, start_col, start_pos);
        return UTILITY_SUCCESS;
    }
    if ((unsigned char)lex->input.data[lex->pos] == (unsigned char)'\'') {
        lex_advance_one(lex, NULL);
        lex_token_zero(out, start_line, start_col, start_pos);
        out->kind = UTILITY_TOK_PUNCT;
        out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
        out->payload = out->lexeme;
        return UTILITY_SUCCESS;
    }

    /* Literal text up to closing '\'' with ZERO backslash escaping */
    while (lex->pos < lex->input.len &&
           (unsigned char)lex->input.data[lex->pos] != (unsigned char)'\'') {
        lex_advance_one(lex, &tflags);
    }

    if (lex->pos >= lex->input.len) {
        return lex_fail(out, diag, UTILITY_ERR_TRUNCATED,
                        start_line, start_col, start_pos,
                        "unterminated single-quoted string");
    }

    lex_token_zero(out, start_line, start_col, start_pos);
    out->kind = UTILITY_TOK_WORD;
    out->flags = tflags;
    out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
    out->payload = out->lexeme;
    return UTILITY_SUCCESS;
}

static utility_error_t lex_scan_dquote(
    utility_lexer_t *lex,
    utility_token_t *out,
    utility_diag_t *diag
) {
    size_t start_pos = lex->pos;
    size_t start_line = lex->line;
    size_t start_col = lex->col;
    utility_u32_t tflags = UTILITY_TOK_FLAG_NONE;
    unsigned char c;

    if (lex->pos >= lex->input.len) {
        lex_token_zero(out, start_line, start_col, start_pos);
        return UTILITY_SUCCESS;
    }

    c = (unsigned char)lex->input.data[lex->pos];
    if (c == (unsigned char)'"' || c == (unsigned char)'$' || c == (unsigned char)'`') {
        lex_advance_one(lex, NULL);
        lex_token_zero(out, start_line, start_col, start_pos);
        out->kind = UTILITY_TOK_PUNCT;
        out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
        out->payload = out->lexeme;
        return UTILITY_SUCCESS;
    }

    while (lex->pos < lex->input.len) {
        c = (unsigned char)lex->input.data[lex->pos];
        if (c == (unsigned char)'"' || c == (unsigned char)'$' || c == (unsigned char)'`') {
            break;
        }
        if (c == (unsigned char)'\\' && lex->pos + 1U < lex->input.len) {
            unsigned char nxt = (unsigned char)lex->input.data[lex->pos + 1U];
            if (nxt == (unsigned char)'"'  ||
                nxt == (unsigned char)'\\' ||
                nxt == (unsigned char)'$'  ||
                nxt == (unsigned char)'`') {
                lex_advance_one(lex, &tflags);
                lex_advance_one(lex, &tflags);
                tflags |= UTILITY_TOK_FLAG_ESCAPED;
                continue;
            }
            if (lex_is_newline_at(lex, lex->pos + 1U)) {
                lex_advance_one(lex, &tflags); /* '\' */
                lex_advance_one(lex, &tflags); /* '\n' or '\r\n' */
                tflags |= UTILITY_TOK_FLAG_ESCAPED;
                continue;
            }
        }
        lex_advance_one(lex, &tflags);
    }

    if (lex->pos >= lex->input.len) {
        return lex_fail(out, diag, UTILITY_ERR_TRUNCATED,
                        start_line, start_col, start_pos,
                        "unterminated double-quoted string");
    }

    lex_token_zero(out, start_line, start_col, start_pos);
    out->kind = UTILITY_TOK_WORD;
    out->flags = tflags;
    out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
    out->payload = out->lexeme;
    return UTILITY_SUCCESS;
}

static utility_error_t lex_scan_heredoc(
    utility_lexer_t *lex,
    utility_token_t *out,
    utility_diag_t *diag
) {
    size_t start_pos = lex->pos;
    size_t start_line = lex->line;
    size_t start_col = lex->col;
    utility_u32_t tflags = UTILITY_TOK_FLAG_NONE;

    if (lex->heredoc_delim.len == 0U || lex->heredoc_delim.data == NULL) {
        return lex_fail(out, diag, UTILITY_ERROR_INVALID_INPUT,
                        start_line, start_col, start_pos,
                        "heredoc delimiter not configured");
    }

    while (lex->pos < lex->input.len) {
        size_t line_start = lex->pos;
        if (lex->pos == 0U || lex->col == 1U) {
            size_t check_pos = lex->pos;
            if (lex->heredoc_strip_tabs != 0) {
                /* POSIX <<- strips leading '\t' ONLY (never spaces) */
                while (check_pos < lex->input.len &&
                       (unsigned char)lex->input.data[check_pos] == (unsigned char)'\t') {
                    check_pos += 1U;
                }
            }
            if (lex_match_slice_at(lex, check_pos, lex->heredoc_delim)) {
                size_t after_delim = check_pos + lex->heredoc_delim.len;
                if (after_delim == lex->input.len || lex_is_newline_at(lex, after_delim)) {
                    /* Consume delimiter line including optional newline */
                    lex_advance_n(lex, after_delim - lex->pos, &tflags);
                    if (lex->pos < lex->input.len && lex_is_newline_at(lex, lex->pos)) {
                        lex_advance_one(lex, &tflags);
                    }
                    lex_token_zero(out, start_line, start_col, start_pos);
                    out->kind = UTILITY_TOK_WORD;
                    out->flags = tflags;
                    out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
                    out->payload = lex_make_slice(lex, start_pos, line_start);
                    return UTILITY_SUCCESS;
                }
            }
        }

        /* Consume rest of non-matching line */
        while (lex->pos < lex->input.len && !lex_is_newline_at(lex, lex->pos)) {
            lex_advance_one(lex, &tflags);
        }
        if (lex->pos < lex->input.len && lex_is_newline_at(lex, lex->pos)) {
            lex_advance_one(lex, &tflags);
        }
    }

    return lex_fail(out, diag, UTILITY_ERR_TRUNCATED,
                    start_line, start_col, start_pos,
                    "unterminated heredoc");
}

/* ============================================================================
 * Shared Token Scanners (Ident, Number, C String/Char, Runtime Quote, Ops)
 * ============================================================================ */

static utility_error_t lex_scan_ident(
    utility_lexer_t *lex,
    utility_token_t *out,
    utility_diag_t *diag
) {
    size_t start_pos = lex->pos;
    size_t start_line = lex->line;
    size_t start_col = lex->col;

    while (lex->pos < lex->input.len &&
           lex_is_alnum((unsigned char)lex->input.data[lex->pos])) {
        lex_advance_one(lex, NULL);
    }

    lex_token_zero(out, start_line, start_col, start_pos);
    out->kind = UTILITY_TOK_IDENT;
    out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
    out->payload = out->lexeme;

    if (lex->intern != NULL && (lex->cfg.flags & UTILITY_LEX_FLAG_INTERN_IDENTS) != 0U) {
        utility_sym_id_t sid = UTILITY_SYM_INVALID;
        utility_error_t ierr = utility_intern_put(lex->intern, out->lexeme, &sid, NULL);
        if (ierr != UTILITY_SUCCESS) {
            return lex_fail(out, diag, ierr,
                            start_line, start_col, start_pos,
                            "identifier interning failed");
        }
        out->sym_id = sid;
    }
    return UTILITY_SUCCESS;
}

static utility_error_t lex_scan_number(
    utility_lexer_t *lex,
    utility_token_t *out
) {
    size_t start_pos = lex->pos;
    size_t start_line = lex->line;
    size_t start_col = lex->col;

    if ((lex->cfg.flags & UTILITY_LEX_FLAG_PP_NUMBERS) != 0U) {
        /* C89 pp-number: [.]? digit (digit | nondigit | [eE][+-] | '.')* */
        if ((unsigned char)lex->input.data[lex->pos] == (unsigned char)'.') {
            lex_advance_one(lex, NULL);
        }
        lex_advance_one(lex, NULL); /* initial digit */
        while (lex->pos < lex->input.len) {
            unsigned char c = (unsigned char)lex->input.data[lex->pos];
            if ((c == (unsigned char)'e' || c == (unsigned char)'E') &&
                lex->pos + 1U < lex->input.len) {
                unsigned char nxt = (unsigned char)lex->input.data[lex->pos + 1U];
                if (nxt == (unsigned char)'+' || nxt == (unsigned char)'-') {
                    lex_advance_one(lex, NULL);
                    lex_advance_one(lex, NULL);
                    continue;
                }
            }
            if (lex_is_alnum(c) || c == (unsigned char)'.') {
                lex_advance_one(lex, NULL);
                continue;
            }
            break;
        }
    } else {
        /* Standard integer / hex / float literal */
        if ((unsigned char)lex->input.data[lex->pos] == (unsigned char)'0' &&
            lex->pos + 1U < lex->input.len &&
            ((unsigned char)lex->input.data[lex->pos + 1U] == (unsigned char)'x' ||
             (unsigned char)lex->input.data[lex->pos + 1U] == (unsigned char)'X')) {
            lex_advance_one(lex, NULL);
            lex_advance_one(lex, NULL);
            while (lex->pos < lex->input.len &&
                   lex_is_xdigit((unsigned char)lex->input.data[lex->pos])) {
                lex_advance_one(lex, NULL);
            }
        } else {
            while (lex->pos < lex->input.len &&
                   lex_is_digit((unsigned char)lex->input.data[lex->pos])) {
                lex_advance_one(lex, NULL);
            }
            if (lex->pos + 1U < lex->input.len &&
                (unsigned char)lex->input.data[lex->pos] == (unsigned char)'.' &&
                lex_is_digit((unsigned char)lex->input.data[lex->pos + 1U])) {
                lex_advance_one(lex, NULL);
                while (lex->pos < lex->input.len &&
                       lex_is_digit((unsigned char)lex->input.data[lex->pos])) {
                    lex_advance_one(lex, NULL);
                }
            }
            if (lex->pos < lex->input.len &&
                ((unsigned char)lex->input.data[lex->pos] == (unsigned char)'e' ||
                 (unsigned char)lex->input.data[lex->pos] == (unsigned char)'E')) {
                size_t exp_pos = lex->pos + 1U;
                if (exp_pos < lex->input.len &&
                    ((unsigned char)lex->input.data[exp_pos] == (unsigned char)'+' ||
                     (unsigned char)lex->input.data[exp_pos] == (unsigned char)'-')) {
                    exp_pos += 1U;
                }
                if (exp_pos < lex->input.len &&
                    lex_is_digit((unsigned char)lex->input.data[exp_pos])) {
                    lex_advance_n(lex, exp_pos - lex->pos, NULL);
                    while (lex->pos < lex->input.len &&
                           lex_is_digit((unsigned char)lex->input.data[lex->pos])) {
                        lex_advance_one(lex, NULL);
                    }
                }
            }
        }
        /* Optional C89 suffixes u/U/l/L/f/F */
        while (lex->pos < lex->input.len) {
            unsigned char s = (unsigned char)lex->input.data[lex->pos];
            if (s == (unsigned char)'u' || s == (unsigned char)'U' ||
                s == (unsigned char)'l' || s == (unsigned char)'L' ||
                s == (unsigned char)'f' || s == (unsigned char)'F') {
                lex_advance_one(lex, NULL);
            } else {
                break;
            }
        }
    }

    lex_token_zero(out, start_line, start_col, start_pos);
    out->kind = UTILITY_TOK_NUMBER;
    out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
    out->payload = out->lexeme;
    return UTILITY_SUCCESS;
}

static utility_error_t lex_scan_c_string(
    utility_lexer_t *lex,
    unsigned char quote_ch,
    utility_token_t *out,
    utility_diag_t *diag
) {
    size_t start_pos = lex->pos;
    size_t start_line = lex->line;
    size_t start_col = lex->col;
    size_t payload_start;
    size_t payload_end;
    utility_u32_t tflags = UTILITY_TOK_FLAG_NONE;

    lex_advance_one(lex, NULL); /* opening quote */
    payload_start = lex->pos;

    while (lex->pos < lex->input.len) {
        unsigned char c = (unsigned char)lex->input.data[lex->pos];
        if (c == quote_ch) {
            payload_end = lex->pos;
            lex_advance_one(lex, NULL); /* closing quote */
            lex_token_zero(out, start_line, start_col, start_pos);
            out->kind = (quote_ch == (unsigned char)'"') ? UTILITY_TOK_STRING : UTILITY_TOK_CHAR;
            out->flags = tflags;
            out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
            out->payload = lex_make_slice(lex, payload_start, payload_end);
            return UTILITY_SUCCESS;
        }
        if (lex_is_newline_at(lex, lex->pos)) {
            return lex_fail(out, diag, UTILITY_ERR_TRUNCATED,
                            start_line, start_col, start_pos,
                            "unterminated string or character literal");
        }
        if (c == (unsigned char)'\\') {
            tflags |= UTILITY_TOK_FLAG_ESCAPED;
            lex_advance_one(lex, &tflags);
            if (lex->pos >= lex->input.len) {
                return lex_fail(out, diag, UTILITY_ERR_TRUNCATED,
                                start_line, start_col, start_pos,
                                "unterminated escape in string or character literal");
            }
            lex_advance_one(lex, &tflags);
            continue;
        }
        lex_advance_one(lex, &tflags);
    }

    return lex_fail(out, diag, UTILITY_ERR_TRUNCATED,
                    start_line, start_col, start_pos,
                    "unterminated string or character literal");
}

static utility_error_t lex_scan_runtime_quote(
    utility_lexer_t *lex,
    utility_token_t *out,
    utility_diag_t *diag
) {
    size_t start_pos = lex->pos;
    size_t start_line = lex->line;
    size_t start_col = lex->col;
    size_t payload_start;
    size_t payload_end;
    size_t depth = 1U;
    int allow_nest;
    utility_u32_t tflags = UTILITY_TOK_FLAG_NONE;

    /* Auto-disable nesting if lquote == rquote to prevent infinite nesting */
    allow_nest = ((lex->cfg.flags & UTILITY_LEX_FLAG_NESTED_QUOTES) != 0U &&
                  !utility_slice_eq(lex->cfg.lquote, lex->cfg.rquote)) ? 1 : 0;

    lex_advance_n(lex, lex->cfg.lquote.len, &tflags);
    payload_start = lex->pos;

    while (lex->pos < lex->input.len) {
        if (allow_nest && lex_match_slice_at(lex, lex->pos, lex->cfg.lquote)) {
            if (depth >= UTILITY_LEX_MAX_QUOTE_DEPTH) {
                return lex_fail(out, diag, UTILITY_ERR_SEC_BOMB_CAP,
                                start_line, start_col, start_pos,
                                "nested quote depth cap exceeded");
            }
            depth += 1U;
            tflags |= UTILITY_TOK_FLAG_NESTED;
            lex_advance_n(lex, lex->cfg.lquote.len, &tflags);
            continue;
        }
        if (lex_match_slice_at(lex, lex->pos, lex->cfg.rquote)) {
            depth -= 1U;
            if (depth == 0U) {
                payload_end = lex->pos;
                lex_advance_n(lex, lex->cfg.rquote.len, &tflags);
                lex_token_zero(out, start_line, start_col, start_pos);
                out->kind = UTILITY_TOK_QUOTED;
                out->flags = tflags;
                out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
                out->payload = lex_make_slice(lex, payload_start, payload_end);
                return UTILITY_SUCCESS;
            }
            lex_advance_n(lex, lex->cfg.rquote.len, &tflags);
            continue;
        }
        lex_advance_one(lex, &tflags);
    }

    return lex_fail(out, diag, UTILITY_ERR_TRUNCATED,
                    start_line, start_col, start_pos,
                    "unterminated quoted block");
}

static size_t lex_match_arith_op(const utility_lexer_t *lex) {
    static const char *const ops3[] = { "<<=", ">>=" };
    static const char *const ops2[] = {
        "**", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||",
        "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^="
    };
    size_t i;
    unsigned char c;

    for (i = 0U; i < sizeof(ops3) / sizeof(ops3[0]); ++i) {
        if (lex_match_cstr_at(lex, lex->pos, ops3[i], 3U)) {
            return 3U;
        }
    }
    for (i = 0U; i < sizeof(ops2) / sizeof(ops2[0]); ++i) {
        if (lex_match_cstr_at(lex, lex->pos, ops2[i], 2U)) {
            return 2U;
        }
    }
    c = (unsigned char)lex->input.data[lex->pos];
    if (c == (unsigned char)'+' || c == (unsigned char)'-' ||
        c == (unsigned char)'*' || c == (unsigned char)'/' ||
        c == (unsigned char)'%' || c == (unsigned char)'<' ||
        c == (unsigned char)'>' || c == (unsigned char)'=' ||
        c == (unsigned char)'&' || c == (unsigned char)'|' ||
        c == (unsigned char)'^' || c == (unsigned char)'~' ||
        c == (unsigned char)'!' || c == (unsigned char)'?' ||
        c == (unsigned char)':') {
        return 1U;
    }
    return 0U;
}

static size_t lex_match_normal_op(const utility_lexer_t *lex) {
    size_t i;
    unsigned char c;

    if ((lex->cfg.flags & UTILITY_LEX_FLAG_SHELL_OPS) != 0U) {
        /* Longest match: <<- before << before <; ** intentionally excluded here */
        static const char *const sh2[] = {
            "&&", "||", ";;", "<<", ">>", ">&", "<&", "|&"
        };
        if (lex_match_cstr_at(lex, lex->pos, "<<-", 3U)) {
            return 3U;
        }
        for (i = 0U; i < sizeof(sh2) / sizeof(sh2[0]); ++i) {
            if (lex_match_cstr_at(lex, lex->pos, sh2[i], 2U)) {
                return 2U;
            }
        }
        c = (unsigned char)lex->input.data[lex->pos];
        if (c == (unsigned char)'|' || c == (unsigned char)'&' ||
            c == (unsigned char)'<' || c == (unsigned char)'>' ||
            c == (unsigned char)';') {
            return 1U;
        }
    }

    if ((lex->cfg.flags & UTILITY_LEX_FLAG_C_OPS) != 0U) {
        static const char *const c3[] = { "<<=", ">>=", "..." };
        static const char *const c2[] = {
            "&&", "||", "==", "!=", "<=", ">=", "<<", ">>", "->",
            "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "##"
        };
        for (i = 0U; i < sizeof(c3) / sizeof(c3[0]); ++i) {
            if (lex_match_cstr_at(lex, lex->pos, c3[i], 3U)) {
                return 3U;
            }
        }
        for (i = 0U; i < sizeof(c2) / sizeof(c2[0]); ++i) {
            if (lex_match_cstr_at(lex, lex->pos, c2[i], 2U)) {
                return 2U;
            }
        }
        c = (unsigned char)lex->input.data[lex->pos];
        if (c == (unsigned char)'+' || c == (unsigned char)'-' ||
            c == (unsigned char)'*' || c == (unsigned char)'/' ||
            c == (unsigned char)'%' || c == (unsigned char)'<' ||
            c == (unsigned char)'>' || c == (unsigned char)'=' ||
            c == (unsigned char)'&' || c == (unsigned char)'|' ||
            c == (unsigned char)'^' || c == (unsigned char)'~' ||
            c == (unsigned char)'!') {
            return 1U;
        }
    }

    return 0U;
}

static int lex_try_delim(unsigned char c, utility_token_kind_t *out_kind) {
    if (c == (unsigned char)'(') { *out_kind = UTILITY_TOK_LPAREN;   return 1; }
    if (c == (unsigned char)')') { *out_kind = UTILITY_TOK_RPAREN;   return 1; }
    if (c == (unsigned char)'[') { *out_kind = UTILITY_TOK_LBRACKET; return 1; }
    if (c == (unsigned char)']') { *out_kind = UTILITY_TOK_RBRACKET; return 1; }
    if (c == (unsigned char)'{') { *out_kind = UTILITY_TOK_LBRACE;   return 1; }
    if (c == (unsigned char)'}') { *out_kind = UTILITY_TOK_RBRACE;   return 1; }
    return 0;
}

static utility_error_t lex_scan_arith(
    utility_lexer_t *lex,
    utility_token_t *out,
    utility_diag_t *diag
) {
    for (;;) {
        size_t start_pos = lex->pos;
        size_t start_line = lex->line;
        size_t start_col = lex->col;
        unsigned char c;
        size_t op_len;
        utility_token_kind_t dkind;

        if (lex->pos >= lex->input.len) {
            lex_token_zero(out, start_line, start_col, start_pos);
            return UTILITY_SUCCESS;
        }

        if (lex_is_horiz_ws_at(lex, lex->pos)) {
            while (lex->pos < lex->input.len && lex_is_horiz_ws_at(lex, lex->pos)) {
                lex_advance_one(lex, NULL);
            }
            if ((lex->cfg.flags & UTILITY_LEX_FLAG_EMIT_WS) != 0U) {
                lex_token_zero(out, start_line, start_col, start_pos);
                out->kind = UTILITY_TOK_WHITESPACE;
                out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
                out->payload = out->lexeme;
                return UTILITY_SUCCESS;
            }
            continue;
        }

        if (lex_is_newline_at(lex, lex->pos)) {
            utility_u32_t tflags = UTILITY_TOK_FLAG_NONE;
            lex_advance_one(lex, &tflags);
            if ((lex->cfg.flags & UTILITY_LEX_FLAG_EMIT_NEWLINE) != 0U) {
                lex_token_zero(out, start_line, start_col, start_pos);
                out->kind = UTILITY_TOK_NEWLINE;
                out->flags = tflags;
                out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
                out->payload = out->lexeme;
                return UTILITY_SUCCESS;
            }
            continue;
        }

        c = (unsigned char)lex->input.data[lex->pos];
        if (lex_is_alpha(c)) {
            return lex_scan_ident(lex, out, diag);
        }
        if (lex_is_digit(c)) {
            return lex_scan_number(lex, out);
        }
        if (lex_try_delim(c, &dkind)) {
            lex_advance_one(lex, NULL);
            lex_token_zero(out, start_line, start_col, start_pos);
            out->kind = dkind;
            out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
            out->payload = out->lexeme;
            return UTILITY_SUCCESS;
        }
        op_len = lex_match_arith_op(lex);
        if (op_len > 0U) {
            lex_advance_n(lex, op_len, NULL);
            lex_token_zero(out, start_line, start_col, start_pos);
            out->kind = UTILITY_TOK_OP;
            out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
            out->payload = out->lexeme;
            return UTILITY_SUCCESS;
        }
        if (c >= 0x80U) {
            while (lex->pos < lex->input.len &&
                   (unsigned char)lex->input.data[lex->pos] >= 0x80U) {
                lex_advance_one(lex, NULL);
            }
            lex_token_zero(out, start_line, start_col, start_pos);
            out->kind = UTILITY_TOK_WORD;
            out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
            out->payload = out->lexeme;
            return UTILITY_SUCCESS;
        }

        lex_advance_one(lex, NULL);
        lex_token_zero(out, start_line, start_col, start_pos);
        out->kind = UTILITY_TOK_PUNCT;
        out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
        out->payload = out->lexeme;
        return UTILITY_SUCCESS;
    }
}

/* ============================================================================
 * Main Pull Scanner (NORMAL / CMD_SUBST / BACKTICK + Mode Dispatch)
 * ============================================================================ */

static utility_error_t lex_scan_normal(
    utility_lexer_t *lex,
    utility_token_t *out,
    utility_diag_t *diag
) {
    for (;;) {
        size_t start_pos = lex->pos;
        size_t start_line = lex->line;
        size_t start_col = lex->col;
        unsigned char c;
        size_t op_len;
        utility_token_kind_t dkind;

        if (lex->pos >= lex->input.len) {
            lex_token_zero(out, start_line, start_col, start_pos);
            return UTILITY_SUCCESS;
        }

        /* 0a. Horizontal whitespace */
        if (lex_is_horiz_ws_at(lex, lex->pos)) {
            while (lex->pos < lex->input.len && lex_is_horiz_ws_at(lex, lex->pos)) {
                lex_advance_one(lex, NULL);
            }
            if ((lex->cfg.flags & UTILITY_LEX_FLAG_EMIT_WS) != 0U) {
                lex_token_zero(out, start_line, start_col, start_pos);
                out->kind = UTILITY_TOK_WHITESPACE;
                out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
                out->payload = out->lexeme;
                return UTILITY_SUCCESS;
            }
            continue;
        }

        /* 0b. Newlines (\r\n or \n) */
        if (lex_is_newline_at(lex, lex->pos)) {
            utility_u32_t tflags = UTILITY_TOK_FLAG_NONE;
            lex_advance_one(lex, &tflags);
            if ((lex->cfg.flags & UTILITY_LEX_FLAG_EMIT_NEWLINE) != 0U) {
                lex_token_zero(out, start_line, start_col, start_pos);
                out->kind = UTILITY_TOK_NEWLINE;
                out->flags = tflags;
                out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
                out->payload = out->lexeme;
                return UTILITY_SUCCESS;
            }
            continue;
        }

        /* 1. Comments (Precedence #1: custom -> C -> hash) */
        if (lex->cfg.comment_start.len > 0U &&
            lex_match_slice_at(lex, lex->pos, lex->cfg.comment_start)) {
            utility_u32_t tflags = UTILITY_TOK_FLAG_NONE;
            size_t payload_start;
            size_t payload_end;

            lex_advance_n(lex, lex->cfg.comment_start.len, &tflags);
            payload_start = lex->pos;

            if (lex->cfg.comment_end.len == 0U) {
                while (lex->pos < lex->input.len && !lex_is_newline_at(lex, lex->pos)) {
                    lex_advance_one(lex, &tflags);
                }
                payload_end = lex->pos;
            } else {
                int closed = 0;
                while (lex->pos < lex->input.len) {
                    if (lex_match_slice_at(lex, lex->pos, lex->cfg.comment_end)) {
                        payload_end = lex->pos;
                        lex_advance_n(lex, lex->cfg.comment_end.len, &tflags);
                        closed = 1;
                        break;
                    }
                    lex_advance_one(lex, &tflags);
                }
                if (!closed) {
                    return lex_fail(out, diag, UTILITY_ERR_TRUNCATED,
                                    start_line, start_col, start_pos,
                                    "unterminated block comment");
                }
            }

            if ((lex->cfg.flags & UTILITY_LEX_FLAG_EMIT_COMMENTS) != 0U) {
                lex_token_zero(out, start_line, start_col, start_pos);
                out->kind = UTILITY_TOK_COMMENT;
                out->flags = tflags;
                out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
                out->payload = lex_make_slice(lex, payload_start, payload_end);
                return UTILITY_SUCCESS;
            }
            continue;
        }

        if ((lex->cfg.flags & UTILITY_LEX_FLAG_C_COMMENTS) != 0U) {
            if (lex_match_cstr_at(lex, lex->pos, "//", 2U)) {
                size_t payload_start;
                lex_advance_n(lex, 2U, NULL);
                payload_start = lex->pos;
                while (lex->pos < lex->input.len && !lex_is_newline_at(lex, lex->pos)) {
                    lex_advance_one(lex, NULL);
                }
                if ((lex->cfg.flags & UTILITY_LEX_FLAG_EMIT_COMMENTS) != 0U) {
                    lex_token_zero(out, start_line, start_col, start_pos);
                    out->kind = UTILITY_TOK_COMMENT;
                    out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
                    out->payload = lex_make_slice(lex, payload_start, lex->pos);
                    return UTILITY_SUCCESS;
                }
                continue;
            }
            if (lex_match_cstr_at(lex, lex->pos, "/*", 2U)) {
                utility_u32_t tflags = UTILITY_TOK_FLAG_NONE;
                size_t payload_start;
                size_t payload_end = 0U;
                int closed = 0;

                lex_advance_n(lex, 2U, &tflags);
                payload_start = lex->pos;
                while (lex->pos < lex->input.len) {
                    if (lex_match_cstr_at(lex, lex->pos, "*/", 2U)) {
                        payload_end = lex->pos;
                        lex_advance_n(lex, 2U, &tflags);
                        closed = 1;
                        break;
                    }
                    lex_advance_one(lex, &tflags);
                }
                if (!closed) {
                    return lex_fail(out, diag, UTILITY_ERR_TRUNCATED,
                                    start_line, start_col, start_pos,
                                    "unterminated C block comment");
                }
                if ((lex->cfg.flags & UTILITY_LEX_FLAG_EMIT_COMMENTS) != 0U) {
                    lex_token_zero(out, start_line, start_col, start_pos);
                    out->kind = UTILITY_TOK_COMMENT;
                    out->flags = tflags;
                    out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
                    out->payload = lex_make_slice(lex, payload_start, payload_end);
                    return UTILITY_SUCCESS;
                }
                continue;
            }
        }

        c = (unsigned char)lex->input.data[lex->pos];

        if ((lex->cfg.flags & UTILITY_LEX_FLAG_HASH_COMMENTS) != 0U &&
            c == (unsigned char)'#') {
            size_t payload_start;
            lex_advance_one(lex, NULL);
            payload_start = lex->pos;
            while (lex->pos < lex->input.len && !lex_is_newline_at(lex, lex->pos)) {
                lex_advance_one(lex, NULL);
            }
            if ((lex->cfg.flags & UTILITY_LEX_FLAG_EMIT_COMMENTS) != 0U) {
                lex_token_zero(out, start_line, start_col, start_pos);
                out->kind = UTILITY_TOK_COMMENT;
                out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
                out->payload = lex_make_slice(lex, payload_start, lex->pos);
                return UTILITY_SUCCESS;
            }
            continue;
        }

        /* 2. Runtime quotes (Precedence #2) */
        if (lex->cfg.lquote.len > 0U &&
            lex_match_slice_at(lex, lex->pos, lex->cfg.lquote)) {
            return lex_scan_runtime_quote(lex, out, diag);
        }

        /* 3. C strings & character literals (Precedence #3) */
        if ((lex->cfg.flags & UTILITY_LEX_FLAG_C_STRINGS) != 0U &&
            (c == (unsigned char)'"' || c == (unsigned char)'\'')) {
            return lex_scan_c_string(lex, c, out, diag);
        }

        /* 4a. Identifiers (Precedence #4) */
        if (lex_is_alpha(c)) {
            return lex_scan_ident(lex, out, diag);
        }

        /* 4b. Numbers & C89 pp-numbers */
        if ((lex->cfg.flags & UTILITY_LEX_FLAG_NUMBERS) != 0U) {
            if (lex_is_digit(c)) {
                return lex_scan_number(lex, out);
            }
            if ((lex->cfg.flags & UTILITY_LEX_FLAG_PP_NUMBERS) != 0U &&
                c == (unsigned char)'.' &&
                lex->pos + 1U < lex->input.len &&
                lex_is_digit((unsigned char)lex->input.data[lex->pos + 1U])) {
                return lex_scan_number(lex, out);
            }
        }

        /* 5. Longest-match operators (Precedence #5) */
        op_len = lex_match_normal_op(lex);
        if (op_len > 0U) {
            lex_advance_n(lex, op_len, NULL);
            lex_token_zero(out, start_line, start_col, start_pos);
            out->kind = UTILITY_TOK_OP;
            out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
            out->payload = out->lexeme;
            return UTILITY_SUCCESS;
        }

        /* 6. Delimiters ()[]{} */
        if (lex_try_delim(c, &dkind)) {
            lex_advance_one(lex, NULL);
            lex_token_zero(out, start_line, start_col, start_pos);
            out->kind = dkind;
            out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
            out->payload = out->lexeme;
            return UTILITY_SUCCESS;
        }

        /* 7. High-bit bytes (0x80..0xFF): emit UTILITY_TOK_WORD without stalling */
        if (c >= 0x80U) {
            while (lex->pos < lex->input.len &&
                   (unsigned char)lex->input.data[lex->pos] >= 0x80U) {
                lex_advance_one(lex, NULL);
            }
            lex_token_zero(out, start_line, start_col, start_pos);
            out->kind = UTILITY_TOK_WORD;
            out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
            out->payload = out->lexeme;
            return UTILITY_SUCCESS;
        }

        /* 8. Fallback single-byte punctuation */
        lex_advance_one(lex, NULL);
        lex_token_zero(out, start_line, start_col, start_pos);
        out->kind = UTILITY_TOK_PUNCT;
        out->lexeme = lex_make_slice(lex, start_pos, lex->pos);
        out->payload = out->lexeme;
        return UTILITY_SUCCESS;
    }
}

static utility_error_t lex_scan_one(
    utility_lexer_t *lex,
    utility_token_t *out,
    utility_diag_t *diag
) {
    utility_lexer_mode_t mode = utility_lexer_current_mode(lex);
    utility_diag_clear(diag);

    switch (mode) {
        case UTILITY_LEX_MODE_SQUOTE:
            return lex_scan_squote(lex, out, diag);
        case UTILITY_LEX_MODE_DQUOTE:
            return lex_scan_dquote(lex, out, diag);
        case UTILITY_LEX_MODE_HEREDOC:
            return lex_scan_heredoc(lex, out, diag);
        case UTILITY_LEX_MODE_ARITH:
            return lex_scan_arith(lex, out, diag);
        case UTILITY_LEX_MODE_NORMAL:
        case UTILITY_LEX_MODE_BACKTICK:
        case UTILITY_LEX_MODE_CMD_SUBST:
        default:
            return lex_scan_normal(lex, out, diag);
    }
}

utility_error_t utility_lexer_next(
    utility_lexer_t *lex,
    utility_token_t *out,
    utility_diag_t *diag
) {
    utility_diag_clear(diag);
    if (lex == NULL || out == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (lex->has_peek != 0) {
        *out = lex->peek_tok;
        lex->pos = lex->peek_after_pos;
        lex->line = lex->peek_after_line;
        lex->col = lex->peek_after_col;
        lex->has_peek = 0;
        return UTILITY_SUCCESS;
    }
    return lex_scan_one(lex, out, diag);
}

utility_error_t utility_lexer_peek(
    utility_lexer_t *lex,
    utility_token_t *out,
    utility_diag_t *diag
) {
    size_t saved_pos;
    size_t saved_line;
    size_t saved_col;
    utility_token_t tok;
    utility_error_t err;

    utility_diag_clear(diag);
    if (lex == NULL || out == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (lex->has_peek != 0) {
        *out = lex->peek_tok;
        return UTILITY_SUCCESS;
    }

    saved_pos = lex->pos;
    saved_line = lex->line;
    saved_col = lex->col;

    err = lex_scan_one(lex, &tok, diag);
    if (err != UTILITY_SUCCESS) {
        /* Never cache error results in has_peek; restore exact start cursor */
        lex->pos = saved_pos;
        lex->line = saved_line;
        lex->col = saved_col;
        *out = tok;
        return err;
    }

    lex->peek_after_pos = lex->pos;
    lex->peek_after_line = lex->line;
    lex->peek_after_col = lex->col;
    lex->pos = saved_pos;
    lex->line = saved_line;
    lex->col = saved_col;
    lex->peek_tok = tok;
    lex->has_peek = 1;
    *out = tok;
    return UTILITY_SUCCESS;
}
