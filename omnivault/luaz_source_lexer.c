/******************************************************************************
- Filename:    luaz_source_lexer.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Clean-Room Lua Source Lexer for `luaz` (Pure ANSI C89,
               Zero <ctype.h>, Zero External Libs, Binary-Safe Escape Strings,
               Long Bracket Strings [[...]] / [=[...]=], Hex/Float Numbers).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "luaz_source_lexer.h"
#include <stdlib.h>
#include <string.h>

static int lz_is_alpha(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int lz_is_digit(unsigned char c) {
    return (c >= '0' && c <= '9');
}

static int lz_is_xdigit(unsigned char c) {
    return lz_is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static int lz_hex_val(unsigned char c) {
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a') + 10;
    if (c >= 'A' && c <= 'F') return (int)(c - 'A') + 10;
    return 0;
}

static int lz_is_alnum(unsigned char c) {
    return lz_is_alpha(c) || lz_is_digit(c);
}

static int lz_is_ws(unsigned char c) {
    return (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v');
}

void luaz_lexer_init(luaz_lexer_t *lex, const char *src, size_t len) {
    if (!lex) return;
    lex->src = src ? src : "";
    lex->len = src ? len : 0U;
    lex->pos = 0U;
    lex->line = 1U;
    /* Skip optional POSIX shebang on line 1 */
    if (lex->len >= 2U && lex->src[0] == '#' && lex->src[1] == '!') {
        while (lex->pos < lex->len && lex->src[lex->pos] != '\n') lex->pos++;
    }
}

void luaz_tok_free(luaz_tok_t *tok) {
    if (!tok) return;
    if (tok->str) {
        free(tok->str);
        tok->str = NULL;
    }
    tok->len = 0U;
}

static char *lz_dup_bytes(const char *s, size_t len) {
    char *p = (char *)malloc(len + 1U);
    if (!p) return NULL;
    if (len > 0U && s) memcpy(p, s, len);
    p[len] = '\0';
    return p;
}

static void lz_set_err_tok(luaz_tok_t *out, utility_u32_t line, const char *msg) {
    out->kind = LZ_TK_ERROR;
    out->line = line;
    out->str = lz_dup_bytes(msg, strlen(msg));
    out->len = strlen(msg);
}

static int lz_match_long_open(luaz_lexer_t *lex, size_t *out_eqs) {
    size_t p = lex->pos;
    size_t eqs = 0U;
    if (p >= lex->len || lex->src[p] != '[') return 0;
    p++;
    while (p < lex->len && lex->src[p] == '=') {
        eqs++;
        p++;
    }
    if (p < lex->len && lex->src[p] == '[') {
        lex->pos = p + 1U;
        *out_eqs = eqs;
        return 1;
    }
    return 0;
}

static int lz_read_long_body(luaz_lexer_t *lex, size_t eqs, char **out_s, size_t *out_len) {
    size_t start;
    if (lex->pos < lex->len && lex->src[lex->pos] == '\n') {
        lex->pos++;
        lex->line++;
    } else if (lex->pos + 1U < lex->len && lex->src[lex->pos] == '\r' && lex->src[lex->pos + 1U] == '\n') {
        lex->pos += 2U;
        lex->line++;
    }
    start = lex->pos;
    while (lex->pos < lex->len) {
        char c = lex->src[lex->pos];
        if (c == '\n') lex->line++;
        if (c == ']') {
            size_t p = lex->pos + 1U;
            size_t k = 0U;
            while (k < eqs && p < lex->len && lex->src[p] == '=') {
                k++;
                p++;
            }
            if (k == eqs && p < lex->len && lex->src[p] == ']') {
                size_t blen = lex->pos - start;
                if (out_s) *out_s = lz_dup_bytes(lex->src + start, blen);
                if (out_len) *out_len = blen;
                lex->pos = p + 1U;
                return 1;
            }
        }
        lex->pos++;
    }
    return 0;
}

static void lz_skip_ws_and_comments(luaz_lexer_t *lex) {
    while (lex->pos < lex->len) {
        unsigned char c = (unsigned char)lex->src[lex->pos];
        if (lz_is_ws(c)) {
            if (c == '\n') lex->line++;
            lex->pos++;
            continue;
        }
        if (c == '-' && lex->pos + 1U < lex->len && lex->src[lex->pos + 1U] == '-') {
            lex->pos += 2U;
            if (lex->pos < lex->len && lex->src[lex->pos] == '[') {
                size_t eqs = 0U;
                if (lz_match_long_open(lex, &eqs)) {
                    (void)lz_read_long_body(lex, eqs, NULL, NULL);
                    continue;
                }
            }
            while (lex->pos < lex->len && lex->src[lex->pos] != '\n') lex->pos++;
            continue;
        }
        break;
    }
}

static luaz_tok_kind_t lz_check_kw(const char *s, size_t len) {
    if (len == 2U) {
        if (memcmp(s, "do", 2U) == 0) return LZ_TK_DO;
        if (memcmp(s, "if", 2U) == 0) return LZ_TK_IF;
        if (memcmp(s, "in", 2U) == 0) return LZ_TK_IN;
        if (memcmp(s, "or", 2U) == 0) return LZ_TK_OR;
    } else if (len == 3U) {
        if (memcmp(s, "and", 3U) == 0) return LZ_TK_AND;
        if (memcmp(s, "end", 3U) == 0) return LZ_TK_END;
        if (memcmp(s, "for", 3U) == 0) return LZ_TK_FOR;
        if (memcmp(s, "nil", 3U) == 0) return LZ_TK_NIL;
        if (memcmp(s, "not", 3U) == 0) return LZ_TK_NOT;
    } else if (len == 4U) {
        if (memcmp(s, "else", 4U) == 0) return LZ_TK_ELSE;
        if (memcmp(s, "then", 4U) == 0) return LZ_TK_THEN;
        if (memcmp(s, "true", 4U) == 0) return LZ_TK_TRUE;
    } else if (len == 5U) {
        if (memcmp(s, "break", 5U) == 0) return LZ_TK_BREAK;
        if (memcmp(s, "false", 5U) == 0) return LZ_TK_FALSE;
        if (memcmp(s, "local", 5U) == 0) return LZ_TK_LOCAL;
        if (memcmp(s, "until", 5U) == 0) return LZ_TK_UNTIL;
        if (memcmp(s, "while", 5U) == 0) return LZ_TK_WHILE;
    } else if (len == 6U) {
        if (memcmp(s, "elseif", 6U) == 0) return LZ_TK_ELSEIF;
        if (memcmp(s, "repeat", 6U) == 0) return LZ_TK_REPEAT;
        if (memcmp(s, "return", 6U) == 0) return LZ_TK_RETURN;
    } else if (len == 8U) {
        if (memcmp(s, "function", 8U) == 0) return LZ_TK_FUNCTION;
    }
    return LZ_TK_IDENT;
}

static void lz_lex_string(luaz_lexer_t *lex, char quote, utility_u32_t line, luaz_tok_t *out) {
    size_t cap = 64U;
    size_t len = 0U;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        lz_set_err_tok(out, line, "out of memory");
        return;
    }
    lex->pos++; /* skip opening quote */
    while (lex->pos < lex->len) {
        char c = lex->src[lex->pos++];
        if (c == quote) {
            buf[len] = '\0';
            out->kind = LZ_TK_STRING;
            out->line = line;
            out->str = buf;
            out->len = len;
            return;
        }
        if (c == '\n') {
            free(buf);
            lz_set_err_tok(out, line, "unterminated string literal");
            return;
        }
        if (len + 4U >= cap) {
            char *nb;
            cap *= 2U;
            nb = (char *)realloc(buf, cap);
            if (!nb) {
                free(buf);
                lz_set_err_tok(out, line, "out of memory");
                return;
            }
            buf = nb;
        }
        if (c == '\\') {
            char e;
            if (lex->pos >= lex->len) {
                free(buf);
                lz_set_err_tok(out, line, "unterminated escape in string");
                return;
            }
            e = lex->src[lex->pos++];
            switch (e) {
                case 'n':  buf[len++] = '\n'; break;
                case 'r':  buf[len++] = '\r'; break;
                case 't':  buf[len++] = '\t'; break;
                case 'a':  buf[len++] = '\a'; break;
                case 'b':  buf[len++] = '\b'; break;
                case 'f':  buf[len++] = '\f'; break;
                case 'v':  buf[len++] = '\v'; break;
                case '\\': buf[len++] = '\\'; break;
                case '\'': buf[len++] = '\''; break;
                case '"':  buf[len++] = '"';  break;
                case '\n': lex->line++; buf[len++] = '\n'; break;
                case 'x': {
                    if (lex->pos + 1U < lex->len &&
                        lz_is_xdigit((unsigned char)lex->src[lex->pos]) &&
                        lz_is_xdigit((unsigned char)lex->src[lex->pos + 1U])) {
                        int v = (lz_hex_val((unsigned char)lex->src[lex->pos]) << 4) |
                                lz_hex_val((unsigned char)lex->src[lex->pos + 1U]);
                        lex->pos += 2U;
                        buf[len++] = (char)(unsigned char)v;
                    } else {
                        free(buf);
                        lz_set_err_tok(out, line, "invalid \\x escape");
                        return;
                    }
                    break;
                }
                default:
                    if (lz_is_digit((unsigned char)e)) {
                        int v = (int)(e - '0');
                        int k;
                        for (k = 0; k < 2 && lex->pos < lex->len && lz_is_digit((unsigned char)lex->src[lex->pos]); k++) {
                            v = v * 10 + (int)(lex->src[lex->pos++] - '0');
                        }
                        buf[len++] = (char)(unsigned char)(v & 0xFF);
                    } else {
                        buf[len++] = e;
                    }
                    break;
            }
        } else {
            buf[len++] = c;
        }
    }
    free(buf);
    lz_set_err_tok(out, line, "unterminated string literal");
}

static void lz_lex_number(luaz_lexer_t *lex, utility_u32_t line, luaz_tok_t *out) {
    size_t start = lex->pos;
    int is_hex = 0;
    int is_float = 0;
    char tmp[128];
    size_t nlen;

    if (lex->src[lex->pos] == '0' && lex->pos + 1U < lex->len &&
        (lex->src[lex->pos + 1U] == 'x' || lex->src[lex->pos + 1U] == 'X')) {
        is_hex = 1;
        lex->pos += 2U;
        while (lex->pos < lex->len && lz_is_xdigit((unsigned char)lex->src[lex->pos])) {
            lex->pos++;
        }
    } else {
        while (lex->pos < lex->len && lz_is_digit((unsigned char)lex->src[lex->pos])) {
            lex->pos++;
        }
        if (lex->pos < lex->len && lex->src[lex->pos] == '.' &&
            !(lex->pos + 1U < lex->len && lex->src[lex->pos + 1U] == '.')) {
            is_float = 1;
            lex->pos++;
            while (lex->pos < lex->len && lz_is_digit((unsigned char)lex->src[lex->pos])) {
                lex->pos++;
            }
        }
        if (lex->pos < lex->len && (lex->src[lex->pos] == 'e' || lex->src[lex->pos] == 'E')) {
            is_float = 1;
            lex->pos++;
            if (lex->pos < lex->len && (lex->src[lex->pos] == '+' || lex->src[lex->pos] == '-')) {
                lex->pos++;
            }
            while (lex->pos < lex->len && lz_is_digit((unsigned char)lex->src[lex->pos])) {
                lex->pos++;
            }
        }
    }

    nlen = lex->pos - start;
    if (nlen >= sizeof(tmp)) nlen = sizeof(tmp) - 1U;
    memcpy(tmp, lex->src + start, nlen);
    tmp[nlen] = '\0';

    out->line = line;
    if (is_float) {
        out->kind = LZ_TK_FLOAT;
        out->fval = strtod(tmp, NULL);
    } else {
        out->kind = LZ_TK_INT;
        out->ival = (utility_i64_t)(is_hex ? (long)strtoul(tmp, NULL, 16) : strtol(tmp, NULL, 10));
    }
}

void luaz_lexer_next(luaz_lexer_t *lex, luaz_tok_t *out) {
    unsigned char c;
    utility_u32_t line;
    memset(out, 0, sizeof(*out));
    lz_skip_ws_and_comments(lex);
    line = lex->line;
    out->line = line;
    if (lex->pos >= lex->len) {
        out->kind = LZ_TK_EOF;
        return;
    }

    c = (unsigned char)lex->src[lex->pos];

    if (lz_is_alpha(c)) {
        size_t start = lex->pos;
        size_t idlen;
        luaz_tok_kind_t kw;
        while (lex->pos < lex->len && lz_is_alnum((unsigned char)lex->src[lex->pos])) {
            lex->pos++;
        }
        idlen = lex->pos - start;
        kw = lz_check_kw(lex->src + start, idlen);
        out->kind = kw;
        if (kw == LZ_TK_IDENT) {
            out->str = lz_dup_bytes(lex->src + start, idlen);
            out->len = idlen;
        }
        return;
    }

    if (lz_is_digit(c) || (c == '.' && lex->pos + 1U < lex->len && lz_is_digit((unsigned char)lex->src[lex->pos + 1U]))) {
        lz_lex_number(lex, line, out);
        return;
    }

    if (c == '\'' || c == '"') {
        lz_lex_string(lex, (char)c, line, out);
        return;
    }

    if (c == '[') {
        size_t eqs = 0U;
        if (lex->pos + 1U < lex->len && (lex->src[lex->pos + 1U] == '[' || lex->src[lex->pos + 1U] == '=')) {
            if (lz_match_long_open(lex, &eqs)) {
                char *s = NULL;
                size_t slen = 0U;
                if (!lz_read_long_body(lex, eqs, &s, &slen)) {
                    lz_set_err_tok(out, line, "unterminated long string");
                    return;
                }
                out->kind = LZ_TK_STRING;
                out->str = s;
                out->len = slen;
                return;
            }
        }
        lex->pos++;
        out->kind = LZ_TK_LBRACK;
        return;
    }

    lex->pos++;
    switch (c) {
        case '+': out->kind = LZ_TK_PLUS; return;
        case '-': out->kind = LZ_TK_MINUS; return;
        case '*': out->kind = LZ_TK_STAR; return;
        case '/':
            if (lex->pos < lex->len && lex->src[lex->pos] == '/') {
                lex->pos++;
                out->kind = LZ_TK_IDIV;
            } else {
                out->kind = LZ_TK_SLASH;
            }
            return;
        case '%': out->kind = LZ_TK_PERCENT; return;
        case '^': out->kind = LZ_TK_CARET; return;
        case '#': out->kind = LZ_TK_HASH; return;
        case '(': out->kind = LZ_TK_LPAREN; return;
        case ')': out->kind = LZ_TK_RPAREN; return;
        case '{': out->kind = LZ_TK_LBRACE; return;
        case '}': out->kind = LZ_TK_RBRACE; return;
        case ']': out->kind = LZ_TK_RBRACK; return;
        case ';': out->kind = LZ_TK_SEMI; return;
        case ':': out->kind = LZ_TK_COLON; return;
        case ',': out->kind = LZ_TK_COMMA; return;
        case '=':
            if (lex->pos < lex->len && lex->src[lex->pos] == '=') {
                lex->pos++;
                out->kind = LZ_TK_EQ;
            } else {
                out->kind = LZ_TK_ASSIGN;
            }
            return;
        case '~':
            if (lex->pos < lex->len && lex->src[lex->pos] == '=') {
                lex->pos++;
                out->kind = LZ_TK_NE;
                return;
            }
            lz_set_err_tok(out, line, "unexpected '~'");
            return;
        case '<':
            if (lex->pos < lex->len && lex->src[lex->pos] == '=') {
                lex->pos++;
                out->kind = LZ_TK_LE;
            } else {
                out->kind = LZ_TK_LT;
            }
            return;
        case '>':
            if (lex->pos < lex->len && lex->src[lex->pos] == '=') {
                lex->pos++;
                out->kind = LZ_TK_GE;
            } else {
                out->kind = LZ_TK_GT;
            }
            return;
        case '.':
            if (lex->pos < lex->len && lex->src[lex->pos] == '.') {
                lex->pos++;
                if (lex->pos < lex->len && lex->src[lex->pos] == '.') {
                    lex->pos++;
                    out->kind = LZ_TK_DOTS;
                } else {
                    out->kind = LZ_TK_CONCAT;
                }
            } else {
                out->kind = LZ_TK_DOT;
            }
            return;
        default:
            lz_set_err_tok(out, line, "unexpected character");
            return;
    }
}
