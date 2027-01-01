/******************************************************************************
 * Filename:    utility_aderegt_lens.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Layer 0 Dual-Purpose `a-de-regt` Structural Scanner (brace,
 *              bracket, paren, quote/delimiter balance + anomaly reporting)
 *              and Live stdout / `perlz --dump-tokens` Color Lens
 *              (Pure ANSI C89, Zero getenv(), Zero ncurses, Zero <ctype.h>).
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_aderegt_lens.h"
#include "utility_lexer.h"

typedef struct {
    char          open_ch;
    char          close_ch;
    utility_u32_t line;
    utility_u32_t col;
} ade_delim_frame_t;

static char ade_ascii_lower(char c) {
    if (c >= 'A' && c <= 'Z') {
        return (char)(c + ('a' - 'A'));
    }
    return c;
}

static int ade_is_ident_start(char c) {
    return ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') ? 1 : 0;
}

static int ade_is_ident_cont(char c) {
    return (ade_is_ident_start(c) || (c >= '0' && c <= '9')) ? 1 : 0;
}

static int ade_is_space(char c) {
    return (c == ' ' || c == '\t' || c == '\r' || c == '\n') ? 1 : 0;
}

static char ade_matching_close(char open_ch) {
    if (open_ch == '(') return ')';
    if (open_ch == '[') return ']';
    if (open_ch == '{') return '}';
    if (open_ch == '<') return '>';
    return open_ch;
}

static void ade_record_anomaly(ade_lens_scan_report_t *rep,
                               ade_lens_anomaly_kind_t kind,
                               utility_u32_t line,
                               utility_u32_t col,
                               char expected,
                               char found,
                               const char *msg) {
    rep->anomaly_count++;
    if (rep->first_anomaly.kind == ADE_ANOMALY_NONE) {
        rep->first_anomaly.kind     = (utility_u32_t)kind;
        rep->first_anomaly.line     = line;
        rep->first_anomaly.col      = col;
        rep->first_anomaly.expected = expected;
        rep->first_anomaly.found    = found;
        if (msg != NULL) {
            size_t n = strlen(msg);
            if (n >= sizeof(rep->first_anomaly.message)) {
                n = sizeof(rep->first_anomaly.message) - 1U;
            }
            memcpy(rep->first_anomaly.message, msg, n);
            rep->first_anomaly.message[n] = '\0';
        }
    }
}

/* Skip a paired or identical Perl quote-like body starting at opening delim `d` */
static size_t ade_skip_perl_delim(const char *s, size_t len, size_t pos,
                                  utility_u32_t *line, utility_u32_t *col,
                                  int *out_ok) {
    char open_d;
    char close_d;
    int paired;
    int depth;

    *out_ok = 0;
    if (pos >= len) {
        return pos;
    }
    open_d  = s[pos++];
    (*col)++;
    close_d = ade_matching_close(open_d);
    paired  = (close_d != open_d) ? 1 : 0;
    depth   = 1;

    while (pos < len) {
        char c = s[pos++];
        if (c == '\n') {
            (*line)++;
            *col = 1U;
        } else {
            (*col)++;
        }
        if (c == '\\' && pos < len) {
            char nxt = s[pos++];
            if (nxt == '\n') {
                (*line)++;
                *col = 1U;
            } else {
                (*col)++;
            }
            continue;
        }
        if (paired && c == open_d) {
            depth++;
        } else if (c == close_d) {
            depth--;
            if (depth == 0) {
                *out_ok = 1;
                return pos;
            }
        }
    }
    return pos;
}

static int ade_match_perl_qop(const char *s, size_t len, size_t pos,
                              size_t *out_op_len, int *out_two_part) {
    size_t k = 0U;
    char prev = (pos > 0U) ? s[pos - 1U] : '\0';

    /* Do not trigger on method calls `$x->q(...)` or identifiers `foo_q(...)` */
    if (ade_is_ident_cont(prev) || prev == '$' || prev == '@' || prev == '%' || prev == '>') {
        return 0;
    }

    if (pos + 2U < len &&
        ((s[pos] == 'q' && (s[pos + 1U] == 'q' || s[pos + 1U] == 'w' || s[pos + 1U] == 'r')) ||
         (s[pos] == 't' && s[pos + 1U] == 'r'))) {
        if (!ade_is_ident_cont(s[pos + 2U])) {
            k = 2U;
            *out_two_part = (s[pos] == 't' && s[pos + 1U] == 'r') ? 1 : 0;
        }
    } else if (pos + 1U < len && (s[pos] == 'q' || s[pos] == 'm' || s[pos] == 's')) {
        if (!ade_is_ident_cont(s[pos + 1U])) {
            k = 1U;
            *out_two_part = (s[pos] == 's') ? 1 : 0;
        }
    }

    if (k == 0U) {
        return 0;
    }

    /* Next non-space char must be a valid delimiter (not `=>` fat comma or `=` or `;`) */
    {
        size_t j = pos + k;
        while (j < len && (s[j] == ' ' || s[j] == '\t')) {
            ++j;
        }
        if (j >= len) {
            return 0;
        }
        if (s[j] == '=' || s[j] == ';' || s[j] == ',' || s[j] == ')' ||
            s[j] == ']' || s[j] == '}' || s[j] == '\n' || s[j] == '\r' ||
            ade_is_ident_cont(s[j])) {
            return 0;
        }
    }

    *out_op_len = k;
    return 1;
}

int ade_lens_scan_struct(utility_slice_t src,
                         int perl_mode,
                         ade_lens_scan_report_t *out) {
    ade_delim_frame_t stack[ADE_LENS_MAX_STACK_DEPTH];
    size_t sp = 0U;
    size_t i = 0U;
    utility_u32_t line = 1U;
    utility_u32_t col  = 1U;
    const char *s;
    size_t len;

    if (out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    s   = src.data;
    len = src.len;

    if (s == NULL || len == 0U) {
        out->lines    = 0U;
        out->balanced = 1U;
        return 0;
    }

    out->lines = 1U;

    while (i < len) {
        char c = s[i];

        if (c == '\n') {
            line++;
            col = 1U;
            out->lines = line;
            i++;
            continue;
        }

        /* Comments */
        if (perl_mode && c == '#') {
            /* `$#arr` is Perl last-index sigil, not a comment */
            if (i == 0U || s[i - 1U] != '$') {
                while (i < len && s[i] != '\n') {
                    i++;
                    col++;
                }
                continue;
            }
        }
        if (!perl_mode && c == '/' && i + 1U < len && s[i + 1U] == '*') {
            i += 2U;
            col += 2U;
            while (i + 1U < len && !(s[i] == '*' && s[i + 1U] == '/')) {
                if (s[i] == '\n') {
                    line++;
                    col = 1U;
                    out->lines = line;
                } else {
                    col++;
                }
                i++;
            }
            if (i + 1U < len) {
                i += 2U;
                col += 2U;
            } else {
                ade_record_anomaly(out, ADE_ANOMALY_UNTERMINATED_STRING,
                                   line, col, '*', '\0', "unterminated block comment");
                break;
            }
            continue;
        }

        /* Perl quote-like operators: q/qq/qw/qr/m/s/tr */
        if (perl_mode) {
            size_t op_len = 0U;
            int two_part = 0;
            if (ade_match_perl_qop(s, len, i, &op_len, &two_part)) {
                utility_u32_t start_line = line;
                utility_u32_t start_col  = col;
                char dch;
                int ok = 0;
                i   += op_len;
                col += (utility_u32_t)op_len;
                while (i < len && (s[i] == ' ' || s[i] == '\t')) {
                    i++;
                    col++;
                }
                dch = (i < len) ? s[i] : '\0';
                i = ade_skip_perl_delim(s, len, i, &line, &col, &ok);
                out->lines = line;
                if (!ok) {
                    ade_record_anomaly(out, ADE_ANOMALY_UNTERMINATED_STRING,
                                       start_line, start_col, ade_matching_close(dch), '\0',
                                       "unterminated Perl quote-like operator");
                    break;
                }
                if (two_part) {
                    int paired = (ade_matching_close(dch) != dch) ? 1 : 0;
                    if (paired) {
                        while (i < len && ade_is_space(s[i])) {
                            if (s[i] == '\n') { line++; col = 1U; out->lines = line; }
                            else { col++; }
                            i++;
                        }
                        if (i < len) {
                            char d2 = s[i];
                            i = ade_skip_perl_delim(s, len, i, &line, &col, &ok);
                            out->lines = line;
                            if (!ok) {
                                ade_record_anomaly(out, ADE_ANOMALY_UNTERMINATED_STRING,
                                                   start_line, start_col, ade_matching_close(d2), '\0',
                                                   "unterminated second part of s/a/b/ or tr/a/b/");
                                break;
                            }
                        }
                    } else {
                        /* Same-delimiter s/a/b/: scan until next unescaped dch */
                        ok = 0;
                        while (i < len) {
                            char sc = s[i++];
                            if (sc == '\n') { line++; col = 1U; out->lines = line; }
                            else { col++; }
                            if (sc == '\\' && i < len) {
                                if (s[i] == '\n') { line++; col = 1U; out->lines = line; }
                                else { col++; }
                                i++;
                                continue;
                            }
                            if (sc == dch) {
                                ok = 1;
                                break;
                            }
                        }
                        if (!ok) {
                            ade_record_anomaly(out, ADE_ANOMALY_UNTERMINATED_STRING,
                                               start_line, start_col, dch, '\0',
                                               "unterminated replacement in s/a/b/ or tr/a/b/");
                            break;
                        }
                    }
                }
                continue;
            }
        }

        /* Single / Double Quotes (skip Perl special vars $", $') */
        if ((c == '"' || c == '\'') && !(perl_mode && i > 0U && s[i - 1U] == '$')) {
            char q = c;
            utility_u32_t q_line = line;
            utility_u32_t q_col  = col;
            int closed = 0;
            i++;
            col++;
            while (i < len) {
                char sc = s[i++];
                if (sc == '\n') {
                    line++;
                    col = 1U;
                    out->lines = line;
                } else {
                    col++;
                }
                if (sc == '\\' && i < len) {
                    if (s[i] == '\n') {
                        line++;
                        col = 1U;
                        out->lines = line;
                    } else {
                        col++;
                    }
                    i++;
                    continue;
                }
                if (sc == q) {
                    closed = 1;
                    break;
                }
            }
            if (!closed) {
                ade_record_anomaly(out, ADE_ANOMALY_UNTERMINATED_STRING,
                                   q_line, q_col, q, '\0', "unterminated string literal");
                break;
            }
            continue;
        }

        /* Opening delimiters */
        if (c == '(' || c == '[' || c == '{') {
            if (c == '(') out->parens_count++;
            else if (c == '[') out->brackets_count++;
            else out->braces_count++;

            if (sp >= ADE_LENS_MAX_STACK_DEPTH) {
                ade_record_anomaly(out, ADE_ANOMALY_DEPTH_OVERFLOW,
                                   line, col, '\0', c, "delimiter nesting depth exceeded");
            } else {
                stack[sp].open_ch  = c;
                stack[sp].close_ch = ade_matching_close(c);
                stack[sp].line     = line;
                stack[sp].col      = col;
                sp++;
                if ((utility_u32_t)sp > out->max_depth) {
                    out->max_depth = (utility_u32_t)sp;
                }
            }
            i++;
            col++;
            continue;
        }

        /* Closing delimiters */
        if (c == ')' || c == ']' || c == '}') {
            if (sp == 0U) {
                ade_record_anomaly(out, ADE_ANOMALY_UNEXPECTED_CLOSE,
                                   line, col, '\0', c, "unexpected closing delimiter");
            } else if (stack[sp - 1U].close_ch != c) {
                ade_record_anomaly(out, ADE_ANOMALY_MISMATCHED_CLOSE,
                                   line, col, stack[sp - 1U].close_ch, c,
                                   "mismatched closing delimiter");
                sp--;
            } else {
                sp--;
            }
            i++;
            col++;
            continue;
        }

        i++;
        col++;
    }

    if (sp > 0U) {
        ade_delim_frame_t *top = &stack[sp - 1U];
        ade_record_anomaly(out, ADE_ANOMALY_UNCLOSED_DELIM,
                           top->line, top->col, top->close_ch, top->open_ch,
                           "unclosed opening delimiter");
    }

    out->balanced = (out->anomaly_count == 0U && sp == 0U) ? 1U : 0U;
    return 0;
}

static int ade_slice_eq_ci(utility_slice_t s, const char *lit) {
    size_t len = strlen(lit);
    size_t i;
    if (s.len != len) {
        return 0;
    }
    for (i = 0U; i < len; ++i) {
        if (ade_ascii_lower(s.data[i]) != ade_ascii_lower(lit[i])) {
            return 0;
        }
    }
    return 1;
}

void ade_lens_stream_line(FILE *out, utility_slice_t line, int use_color) {
    const ade_color_theme_t *th = ade_color_theme_get(use_color);
    char clean_buf[4096];
    utility_slice_t clean;
    utility_lexer_cfg_t cfg;
    utility_lexer_t lex;
    utility_token_t tok;
    int prev_sigil = 0;

    if (out == NULL || line.data == NULL || line.len == 0U) {
        return;
    }

    if (!use_color) {
        size_t n = ade_color_strip_csi(line.data, line.len, clean_buf, sizeof(clean_buf));
        (void)fwrite(clean_buf, 1U, n, out);
        return;
    }

    clean.len  = ade_color_strip_csi(line.data, line.len, clean_buf, sizeof(clean_buf));
    clean.data = clean_buf;

    cfg = utility_lexer_cfg_c89();
    cfg.flags |= UTILITY_LEX_FLAG_HASH_COMMENTS | UTILITY_LEX_FLAG_EMIT_WS |
                 UTILITY_LEX_FLAG_EMIT_NEWLINE | UTILITY_LEX_FLAG_EMIT_COMMENTS;

    if (utility_lexer_init(&lex, clean, &cfg, NULL) != UTILITY_SUCCESS) {
        (void)fwrite(clean.data, 1U, clean.len, out);
        return;
    }

    for (;;) {
        utility_error_t err = utility_lexer_next(&lex, &tok, NULL);
        const char *style = NULL;

        if (err != UTILITY_SUCCESS || tok.kind == UTILITY_TOK_EOF) {
            break;
        }
        if (tok.lexeme.data == NULL || tok.lexeme.len == 0U) {
            continue;
        }

        if (tok.lexeme.len == 1U &&
            (tok.lexeme.data[0] == '$' || tok.lexeme.data[0] == '@' || tok.lexeme.data[0] == '%')) {
            style = th->cyan_bold;
            prev_sigil = 1;
        } else if (prev_sigil && tok.kind == UTILITY_TOK_IDENT) {
            style = th->cyan_bold;
            prev_sigil = 0;
        } else {
            prev_sigil = 0;
            switch (tok.kind) {
                case UTILITY_TOK_COMMENT:
                    style = th->dim_cyan;
                    break;
                case UTILITY_TOK_STRING:
                case UTILITY_TOK_CHAR:
                case UTILITY_TOK_QUOTED:
                    style = th->green_bold;
                    break;
                case UTILITY_TOK_NUMBER:
                    style = th->magenta;
                    break;
                case UTILITY_TOK_OP:
                    style = th->blue_bold;
                    break;
                case UTILITY_TOK_IDENT:
                    if (ade_slice_eq_ci(tok.lexeme, "error") ||
                        ade_slice_eq_ci(tok.lexeme, "fail") ||
                        ade_slice_eq_ci(tok.lexeme, "failed") ||
                        ade_slice_eq_ci(tok.lexeme, "fatal")) {
                        style = th->red_bold;
                    } else if (ade_slice_eq_ci(tok.lexeme, "pass") ||
                               ade_slice_eq_ci(tok.lexeme, "passed") ||
                               ade_slice_eq_ci(tok.lexeme, "ok")) {
                        style = th->green_bold;
                    } else if (ade_slice_eq_ci(tok.lexeme, "warn") ||
                               ade_slice_eq_ci(tok.lexeme, "warning") ||
                               ade_slice_eq_ci(tok.lexeme, "regex") ||
                               ade_slice_eq_ci(tok.lexeme, "quotelike")) {
                        style = th->cyan_bold;
                    } else {
                        style = th->white_bold;
                    }
                    break;
                default:
                    break;
            }
        }

        (void)ade_color_write_styled(out, style, th->reset, tok.lexeme.data, tok.lexeme.len);
    }
}

void ade_lens_print_report(FILE *out,
                           const char *label,
                           const ade_lens_scan_report_t *rep,
                           int use_color) {
    const ade_color_theme_t *th = ade_color_theme_get(use_color);
    const char *status_col;
    const char *status_txt;

    if (out == NULL || rep == NULL) {
        return;
    }

    status_col = rep->balanced ? th->green_bold : th->red_bold;
    status_txt = rep->balanced ? "BALANCED" : "ANOMALY";

    fprintf(out, "%s[a-de-regt scan]%s %s%s%s : %s%s%s "
                 "(lines=%lu parens=%lu brackets=%lu braces=%lu max_depth=%lu anomalies=%lu)\n",
            th->cyan_bold, th->reset,
            th->white_bold, label ? label : "<stdin>", th->reset,
            status_col, status_txt, th->reset,
            (unsigned long)rep->lines,
            (unsigned long)rep->parens_count,
            (unsigned long)rep->brackets_count,
            (unsigned long)rep->braces_count,
            (unsigned long)rep->max_depth,
            (unsigned long)rep->anomaly_count);

    if (!rep->balanced && rep->first_anomaly.kind != ADE_ANOMALY_NONE) {
        fprintf(out, "  %sfirst anomaly%s at %lu:%lu: %s (expected='%c' found='%c')\n",
                th->red_bold, th->reset,
                (unsigned long)rep->first_anomaly.line,
                (unsigned long)rep->first_anomaly.col,
                rep->first_anomaly.message,
                rep->first_anomaly.expected ? rep->first_anomaly.expected : '?',
                rep->first_anomaly.found ? rep->first_anomaly.found : '?');
    }
}
