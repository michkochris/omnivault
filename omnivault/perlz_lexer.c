/******************************************************************************
 * Filename:    perlz_lexer.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 2 — Dual-Stage perlz Lexer:
 *              - Stage A: Layer 0 structural tokenizer (`utility_lexer`)
 *              - Stage B: Parser-guided quote-like & regex sub-lexer
 *                (`perlz_lex_quotelike`) supporting nested paired delimiters.
 *              - X-ray `--dump-tokens` emitter for `arch-utils a-de-regt stream`.
 *              Pure ANSI C89, zero <ctype.h>, zero getenv(), zero external libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_lexer.h"

static int pz_lx_is_space(unsigned char c) {
    return (c == (unsigned char)' '  || c == (unsigned char)'\t' ||
            c == (unsigned char)'\n' || c == (unsigned char)'\r') ? 1 : 0;
}

static int pz_lx_is_ident_start(unsigned char c) {
    return ((c >= (unsigned char)'a' && c <= (unsigned char)'z') ||
            (c >= (unsigned char)'A' && c <= (unsigned char)'Z') ||
            c == (unsigned char)'_') ? 1 : 0;
}

static int pz_lx_is_ident_cont(unsigned char c) {
    return (pz_lx_is_ident_start(c) ||
            (c >= (unsigned char)'0' && c <= (unsigned char)'9')) ? 1 : 0;
}

static char pz_lx_close_delim(char open_d, int *out_paired) {
    if (open_d == '{') { *out_paired = 1; return '}'; }
    if (open_d == '(') { *out_paired = 1; return ')'; }
    if (open_d == '[') { *out_paired = 1; return ']'; }
    if (open_d == '<') { *out_paired = 1; return '>'; }
    *out_paired = 0;
    return open_d;
}

utility_lexer_cfg_t perlz_lexer_cfg(void) {
    utility_lexer_cfg_t cfg = utility_lexer_cfg_c89();
    cfg.flags |= UTILITY_LEX_FLAG_HASH_COMMENTS;
    return cfg;
}

void perlz_ql_result_free(perlz_ql_result_t *r) {
    if (r == NULL) {
        return;
    }
    perlz_strbuf_free(&r->part1);
    perlz_strbuf_free(&r->part2);
}

static void pz_lx_step_char(char c, size_t *line, size_t *col) {
    if (c == '\n') {
        (*line)++;
        *col = 1U;
    } else {
        (*col)++;
    }
}

static int pz_lx_scan_delim_body(const char *src,
                                 size_t slen,
                                 size_t *io_pos,
                                 size_t *io_line,
                                 size_t *io_col,
                                 char open_d,
                                 char close_d,
                                 int paired,
                                 int unescape_basic,
                                 perlz_strbuf_t *dst,
                                 size_t max_len) {
    size_t pos  = *io_pos;
    size_t line = *io_line;
    size_t col  = *io_col;
    int depth   = 1;

    while (pos < slen) {
        char ch = src[pos];
        if (ch == '\\' && pos + 1U < slen) {
            char nxt = src[pos + 1U];
            pz_lx_step_char(ch, &line, &col);
            pz_lx_step_char(nxt, &line, &col);
            if (!paired && nxt == close_d) {
                (void)perlz_strbuf_append(dst, &nxt, 1U, max_len);
            } else if (unescape_basic && paired && (nxt == close_d || nxt == open_d)) {
                (void)perlz_strbuf_append(dst, &nxt, 1U, max_len);
            } else if (unescape_basic) {
                if (nxt == 'n') { char nl = '\n'; (void)perlz_strbuf_append(dst, &nl, 1U, max_len); }
                else if (nxt == 't') { char tb = '\t'; (void)perlz_strbuf_append(dst, &tb, 1U, max_len); }
                else if (nxt == 'r') { char cr = '\r'; (void)perlz_strbuf_append(dst, &cr, 1U, max_len); }
                else if (nxt == '\\') { char bs = '\\'; (void)perlz_strbuf_append(dst, &bs, 1U, max_len); }
                else { (void)perlz_strbuf_append(dst, src + pos, 2U, max_len); }
            } else {
                (void)perlz_strbuf_append(dst, src + pos, 2U, max_len);
            }
            pos += 2U;
            continue;
        }
        if (paired && ch == open_d) {
            depth++;
            (void)perlz_strbuf_append(dst, &ch, 1U, max_len);
            pz_lx_step_char(ch, &line, &col);
            pos++;
            continue;
        }
        if (ch == close_d) {
            depth--;
            pz_lx_step_char(ch, &line, &col);
            pos++;
            if (depth == 0) {
                *io_pos  = pos;
                *io_line = line;
                *io_col  = col;
                return 0;
            }
            (void)perlz_strbuf_append(dst, &ch, 1U, max_len);
            continue;
        }
        (void)perlz_strbuf_append(dst, &ch, 1U, max_len);
        pz_lx_step_char(ch, &line, &col);
        pos++;
    }

    return -1;
}

int perlz_lex_quotelike(utility_lexer_t *lex,
                        size_t start_pos,
                        int allow_bare_slash,
                        perlz_ql_result_t *out,
                        const char **out_err) {
    const char *src;
    size_t slen;
    size_t pos;
    size_t line;
    size_t col;
    char open_d;
    char close_d;
    int paired = 0;
    int two_part = 0;

    if (lex == NULL || out == NULL || lex->input.data == NULL) {
        if (out_err) *out_err = "invalid lexer state";
        return -1;
    }

    memset(out, 0, sizeof(*out));
    perlz_strbuf_init(&out->part1);
    perlz_strbuf_init(&out->part2);

    src  = lex->input.data;
    slen = lex->input.len;
    pos  = start_pos;
    line = lex->line;
    col  = lex->col;

    while (pos < slen && pz_lx_is_space((unsigned char)src[pos])) {
        pz_lx_step_char(src[pos], &line, &col);
        pos++;
    }
    if (pos >= slen) {
        if (out_err) *out_err = "unexpected EOF expecting quote-like or regex literal";
        return -1;
    }

    if (src[pos] == '/' && allow_bare_slash) {
        out->kind = PERLZ_QL_MATCH;
    } else if (pos + 2U <= slen && src[pos] == 'q' && src[pos + 1U] == 'q' &&
               (pos + 2U == slen || !pz_lx_is_ident_cont((unsigned char)src[pos + 2U]))) {
        out->kind = PERLZ_QL_QQ;
        pos += 2U; col += 2U;
    } else if (pos + 2U <= slen && src[pos] == 'q' && src[pos + 1U] == 'w' &&
               (pos + 2U == slen || !pz_lx_is_ident_cont((unsigned char)src[pos + 2U]))) {
        out->kind = PERLZ_QL_QW;
        pos += 2U; col += 2U;
    } else if (pos + 2U <= slen && src[pos] == 'q' && src[pos + 1U] == 'r' &&
               (pos + 2U == slen || !pz_lx_is_ident_cont((unsigned char)src[pos + 2U]))) {
        out->kind = PERLZ_QL_QR;
        pos += 2U; col += 2U;
    } else if (pos + 2U <= slen && src[pos] == 't' && src[pos + 1U] == 'r' &&
               (pos + 2U == slen || !pz_lx_is_ident_cont((unsigned char)src[pos + 2U]))) {
        out->kind = PERLZ_QL_TR;
        two_part = 1;
        pos += 2U; col += 2U;
    } else if (src[pos] == 'q' && (pos + 1U == slen || !pz_lx_is_ident_cont((unsigned char)src[pos + 1U]))) {
        out->kind = PERLZ_QL_Q;
        pos++; col++;
    } else if (src[pos] == 'm' && (pos + 1U == slen || !pz_lx_is_ident_cont((unsigned char)src[pos + 1U]))) {
        out->kind = PERLZ_QL_MATCH;
        pos++; col++;
    } else if (src[pos] == 's' && (pos + 1U == slen || !pz_lx_is_ident_cont((unsigned char)src[pos + 1U]))) {
        out->kind = PERLZ_QL_SUBST;
        two_part = 1;
        pos++; col++;
    } else {
        if (out_err) *out_err = "expected quote-like or regex operator";
        return -1;
    }

    while (pos < slen && (src[pos] == ' ' || src[pos] == '\t')) {
        pos++; col++;
    }
    if (pos >= slen) {
        if (out_err) *out_err = "unterminated quote-like delimiter";
        return -1;
    }

    open_d  = src[pos++];
    col++;
    close_d = pz_lx_close_delim(open_d, &paired);

    if (pz_lx_scan_delim_body(src, slen, &pos, &line, &col,
                              open_d, close_d, paired,
                              (out->kind == PERLZ_QL_Q) ? 0 : 0,
                              &out->part1, UTILITY_REGEX_MAX_PATTERN_LEN) != 0) {
        perlz_ql_result_free(out);
        if (out_err) *out_err = "unterminated quote-like or regex body";
        return -1;
    }

    if (two_part) {
        char open2 = open_d;
        char close2 = close_d;
        int paired2 = paired;
        if (paired) {
            while (pos < slen && pz_lx_is_space((unsigned char)src[pos])) {
                pz_lx_step_char(src[pos], &line, &col);
                pos++;
            }
            if (pos >= slen) {
                perlz_ql_result_free(out);
                if (out_err) *out_err = "expected second delimiter for s{}{} / tr{}{}";
                return -1;
            }
            open2  = src[pos++];
            col++;
            close2 = pz_lx_close_delim(open2, &paired2);
        }
        if (pz_lx_scan_delim_body(src, slen, &pos, &line, &col,
                                  open2, close2, paired2, 1,
                                  &out->part2, 65536U) != 0) {
            perlz_ql_result_free(out);
            if (out_err) *out_err = "unterminated replacement in s/a/b/ or tr/a/b/";
            return -1;
        }
    }

    /* Trailing regex / transliteration flags */
    if (out->kind == PERLZ_QL_MATCH || out->kind == PERLZ_QL_SUBST ||
        out->kind == PERLZ_QL_QR || out->kind == PERLZ_QL_TR) {
        while (pos < slen && pz_lx_is_ident_start((unsigned char)src[pos])) {
            char f = src[pos++];
            col++;
            if (f == 'i') out->re_flags |= UTILITY_REGEX_ICASE;
            else if (f == 'm') out->re_flags |= UTILITY_REGEX_MULTILINE;
            else if (f == 's') out->re_flags |= UTILITY_REGEX_DOTALL;
            else if (f == 'g') out->is_global = 1;
            else if (f == 'x' || f == 'c' || f == 'd') {
                /* Accepted modifier */
            } else {
                perlz_ql_result_free(out);
                if (out_err) *out_err = "unknown regex/quote-like flag";
                return -1;
            }
        }
    }

    out->end_pos  = pos;
    out->end_line = line;
    out->end_col  = col;

    lex->pos      = pos;
    lex->line     = line;
    lex->col      = col;
    lex->has_peek = 0;
    return 0;
}

static const char *pz_tok_kind_name(utility_token_kind_t k) {
    switch (k) {
        case UTILITY_TOK_IDENT:    return "IDENT";
        case UTILITY_TOK_NUMBER:   return "NUMBER";
        case UTILITY_TOK_STRING:   return "STRING";
        case UTILITY_TOK_CHAR:     return "CHAR";
        case UTILITY_TOK_QUOTED:   return "QUOTED";
        case UTILITY_TOK_OP:       return "OP";
        case UTILITY_TOK_LPAREN:   return "LPAREN";
        case UTILITY_TOK_RPAREN:   return "RPAREN";
        case UTILITY_TOK_LBRACKET: return "LBRACKET";
        case UTILITY_TOK_RBRACKET: return "RBRACKET";
        case UTILITY_TOK_LBRACE:   return "LBRACE";
        case UTILITY_TOK_RBRACE:   return "RBRACE";
        case UTILITY_TOK_PUNCT:    return "PUNCT";
        default:                   return "TOK";
    }
}

static int pz_dump_sl_eq(utility_slice_t s, const char *lit) {
    size_t n = strlen(lit);
    return (s.len == n && (n == 0U || memcmp(s.data, lit, n) == 0)) ? 1 : 0;
}

static int pz_dump_is_qop_ident(utility_slice_t s) {
    return (pz_dump_sl_eq(s, "q")  || pz_dump_sl_eq(s, "qq") ||
            pz_dump_sl_eq(s, "qw") || pz_dump_sl_eq(s, "qr") ||
            pz_dump_sl_eq(s, "m")  || pz_dump_sl_eq(s, "s")  ||
            pz_dump_sl_eq(s, "tr")) ? 1 : 0;
}

int perlz_lexer_dump_tokens(const char *src, size_t len, FILE *out) {
    utility_lexer_cfg_t cfg = perlz_lexer_cfg();
    utility_lexer_t lex;
    utility_slice_t input;
    utility_token_t tok;
    utility_diag_t diag;
    int expect_term = 1;
    unsigned long count = 0UL;

    if (src == NULL || out == NULL) {
        return -1;
    }

    input.data = src;
    input.len  = len;
    if (utility_lexer_init(&lex, input, &cfg, NULL) != UTILITY_SUCCESS) {
        return -1;
    }

    for (;;) {
        if (utility_lexer_next(&lex, &tok, &diag) != UTILITY_SUCCESS) {
            fprintf(out, "ERROR %lu:%lu %s\n",
                    (unsigned long)diag.line, (unsigned long)diag.col,
                    diag.msg ? diag.msg : "lexer error");
            return -1;
        }
        if (tok.kind == UTILITY_TOK_EOF) {
            break;
        }
        if (tok.kind == UTILITY_TOK_WHITESPACE ||
            tok.kind == UTILITY_TOK_NEWLINE ||
            tok.kind == UTILITY_TOK_COMMENT) {
            continue;
        }

        /* Stage B handoff in term position: bare /pat/ or q/qq/qw/qr/m/s/tr */
        if (expect_term &&
            ((tok.lexeme.len == 1U && tok.lexeme.data[0] == '/') ||
             (tok.kind == UTILITY_TOK_IDENT && pz_dump_is_qop_ident(tok.lexeme)))) {
            size_t look = tok.offset + tok.lexeme.len;
            int trigger = 1;
            if (tok.kind == UTILITY_TOK_IDENT) {
                while (look < len && (src[look] == ' ' || src[look] == '\t')) look++;
                if (look >= len || src[look] == '=' || src[look] == ';' ||
                    src[look] == ',' || src[look] == ')' || src[look] == ']' ||
                    src[look] == '}' || src[look] == '\n' ||
                    pz_lx_is_ident_cont((unsigned char)src[look])) {
                    trigger = 0;
                }
            }
            if (trigger) {
                perlz_ql_result_t ql;
                const char *qerr = NULL;
                if (perlz_lex_quotelike(&lex, tok.offset, 1, &ql, &qerr) == 0) {
                    const char *tag = (ql.kind == PERLZ_QL_MATCH || ql.kind == PERLZ_QL_SUBST ||
                                       ql.kind == PERLZ_QL_QR) ? "REGEX" : "QUOTELIKE";
                    fprintf(out, "TOK %lu:%lu %-10s ",
                            (unsigned long)tok.line, (unsigned long)tok.col, tag);
                    (void)fwrite(ql.part1.data ? ql.part1.data : "", 1U, ql.part1.len, out);
                    if (ql.kind == PERLZ_QL_SUBST || ql.kind == PERLZ_QL_TR) {
                        fputs(" => ", out);
                        (void)fwrite(ql.part2.data ? ql.part2.data : "", 1U, ql.part2.len, out);
                    }
                    fputc('\n', out);
                    perlz_ql_result_free(&ql);
                    count++;
                    expect_term = 0;
                    continue;
                }
            }
        }

        fprintf(out, "TOK %lu:%lu %-10s ",
                (unsigned long)tok.line, (unsigned long)tok.col,
                pz_tok_kind_name(tok.kind));
        (void)fwrite(tok.lexeme.data ? tok.lexeme.data : "", 1U, tok.lexeme.len, out);
        fputc('\n', out);
        count++;

        /* Update term-position expectation for Stage B disambiguation */
        if (tok.kind == UTILITY_TOK_OP || tok.kind == UTILITY_TOK_LPAREN ||
            tok.kind == UTILITY_TOK_LBRACKET || tok.kind == UTILITY_TOK_LBRACE) {
            expect_term = 1;
        } else if (tok.kind == UTILITY_TOK_PUNCT) {
            if (pz_dump_sl_eq(tok.lexeme, ";") || pz_dump_sl_eq(tok.lexeme, ",") ||
                pz_dump_sl_eq(tok.lexeme, "=") || pz_dump_sl_eq(tok.lexeme, ":") ||
                pz_dump_sl_eq(tok.lexeme, "?") || pz_dump_sl_eq(tok.lexeme, "~")) {
                expect_term = 1;
            } else {
                expect_term = 0;
            }
        } else if (tok.kind == UTILITY_TOK_IDENT &&
                   (pz_dump_sl_eq(tok.lexeme, "return") || pz_dump_sl_eq(tok.lexeme, "if") ||
                    pz_dump_sl_eq(tok.lexeme, "unless") || pz_dump_sl_eq(tok.lexeme, "while") ||
                    pz_dump_sl_eq(tok.lexeme, "print") || pz_dump_sl_eq(tok.lexeme, "push") ||
                    pz_dump_sl_eq(tok.lexeme, "or") || pz_dump_sl_eq(tok.lexeme, "and") ||
                    pz_dump_sl_eq(tok.lexeme, "not") || pz_dump_sl_eq(tok.lexeme, "split") ||
                    pz_dump_sl_eq(tok.lexeme, "grep") || pz_dump_sl_eq(tok.lexeme, "map"))) {
            expect_term = 1;
        } else {
            expect_term = 0;
        }
    }

    fprintf(out, "SUMMARY tokens=%lu\n", count);
    return 0;
}
