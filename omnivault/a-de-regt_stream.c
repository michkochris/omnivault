/******************************************************************************
 * Filename:    a-de-regt_stream.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 3 — Zero-PTY File & Live `stdin` Stream Colorizer
 *              supporting `.c`, `.h`, `.pl`, `.pm`, `.lua`, `.sh`, `diff`,
 *              `log`, `tokens`, and `--strip-ansi`.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "a-de-regt_stream.h"
#include "a-de-regt_regex.h"

static char adr_st_lower(char c) {
    if (c >= 'A' && c <= 'Z') return (char)(c + ('a' - 'A'));
    return c;
}

static int adr_st_eq_ci(utility_slice_t s, const char *lit) {
    size_t len = strlen(lit);
    size_t i;
    if (s.len != len) return 0;
    for (i = 0U; i < len; ++i) {
        if (adr_st_lower(s.data[i]) != adr_st_lower(lit[i])) return 0;
    }
    return 1;
}

void adr_stream_init(adr_stream_t *st, adr_lang_id_t lang, int use_color, int strip_ansi) {
    if (st == NULL) return;
    st->lang            = lang;
    st->use_color       = use_color;
    st->strip_ansi      = strip_ansi;
    st->lines_processed = 0UL;
}

void adr_stream_colorize_chunk(adr_stream_t *st, FILE *out, utility_slice_t chunk) {
    const adr_palette_t *pal;
    char clean_buf[4096];
    utility_slice_t clean;
    utility_lexer_t lex;
    utility_token_t tok;
    int prev_sigil = 0;

    if (st == NULL || out == NULL || chunk.data == NULL || chunk.len == 0U) {
        return;
    }

    if (st->strip_ansi || !st->use_color) {
        if (st->strip_ansi) {
            size_t n = adr_color_strip_csi(chunk.data, chunk.len, clean_buf, sizeof(clean_buf));
            (void)fwrite(clean_buf, 1U, n, out);
        } else {
            (void)fwrite(chunk.data, 1U, chunk.len, out);
        }
        return;
    }

    pal = adr_palette_get(1);
    clean.len  = adr_color_strip_csi(chunk.data, chunk.len, clean_buf, sizeof(clean_buf));
    clean.data = clean_buf;
    if (clean.len == 0U) {
        return;
    }

    if (st->lang == ADR_LANG_REGEX) {
        (void)adr_regex_highlight_pattern(out, clean, 1);
        return;
    }

    if (st->lang == ADR_LANG_DIFF) {
        if (clean.data[0] == '+') {
            (void)adr_color_emit(out, pal->cyan, pal->reset, clean.data, clean.len);
            return;
        }
        if (clean.data[0] == '-') {
            (void)adr_color_emit(out, pal->red, pal->reset, clean.data, clean.len);
            return;
        }
        if (clean.data[0] == '@') {
            (void)adr_color_emit(out, pal->purple, pal->reset, clean.data, clean.len);
            return;
        }
    }

    if (adr_lexer_init(&lex, clean, st->lang, 1) != UTILITY_SUCCESS) {
        (void)fwrite(clean.data, 1U, clean.len, out);
        return;
    }

    for (;;) {
        utility_error_t err = utility_lexer_next(&lex, &tok, NULL);
        const char *col = NULL;

        if (err != UTILITY_SUCCESS || tok.kind == UTILITY_TOK_EOF) {
            break;
        }
        if (tok.lexeme.data == NULL || tok.lexeme.len == 0U) {
            continue;
        }

        if (tok.lexeme.len == 1U &&
            (tok.lexeme.data[0] == '$' || tok.lexeme.data[0] == '@' || tok.lexeme.data[0] == '%')) {
            col = pal->cyan;
            prev_sigil = 1;
        } else if (prev_sigil && tok.kind == UTILITY_TOK_IDENT) {
            col = pal->cyan;
            prev_sigil = 0;
        } else {
            prev_sigil = 0;
            switch (tok.kind) {
                case UTILITY_TOK_COMMENT:
                    col = pal->blue;
                    break;
                case UTILITY_TOK_STRING:
                case UTILITY_TOK_CHAR:
                case UTILITY_TOK_QUOTED:
                    col = pal->cyan;
                    break;
                case UTILITY_TOK_NUMBER:
                    col = pal->purple;
                    break;
                case UTILITY_TOK_OP:
                    col = pal->blue;
                    break;
                case UTILITY_TOK_IDENT:
                    if (adr_st_eq_ci(tok.lexeme, "error") ||
                        adr_st_eq_ci(tok.lexeme, "fail") ||
                        adr_st_eq_ci(tok.lexeme, "failed") ||
                        adr_st_eq_ci(tok.lexeme, "fatal")) {
                        col = pal->red;
                    } else if (adr_st_eq_ci(tok.lexeme, "warning") ||
                               adr_st_eq_ci(tok.lexeme, "warn")) {
                        col = pal->purple;
                    } else if (adr_st_eq_ci(tok.lexeme, "pass") ||
                               adr_st_eq_ci(tok.lexeme, "ok") ||
                               adr_st_eq_ci(tok.lexeme, "note") ||
                               adr_st_eq_ci(tok.lexeme, "regex") ||
                               adr_st_eq_ci(tok.lexeme, "quotelike")) {
                        col = pal->cyan;
                    } else if (adr_overkill_is_keyword(st->lang, tok.lexeme)) {
                        col = pal->blue;
                    } else {
                        col = pal->white;
                    }
                    break;
                default:
                    break;
            }
        }

        (void)adr_color_emit(out, col, pal->reset, tok.lexeme.data, tok.lexeme.len);
    }
}

int adr_stream_run_file(adr_stream_t *st, FILE *in, FILE *out) {
    char line_buf[4096];

    if (st == NULL || in == NULL || out == NULL) {
        return -1;
    }

    while (fgets(line_buf, (int)sizeof(line_buf), in) != NULL) {
        utility_slice_t sl;
        sl.data = line_buf;
        sl.len  = strlen(line_buf);
        if (st->lines_processed == 0UL && st->lang == ADR_LANG_AUTO) {
            st->lang = adr_overkill_detect_lang(NULL, sl);
        }
        adr_stream_colorize_chunk(st, out, sl);
        st->lines_processed++;
    }
    fflush(out);
    return 0;
}

int adr_stream_path(const char *path, adr_lang_id_t lang, int use_color, int strip_ansi, FILE *out) {
    adr_stream_t st;
    FILE *fp = stdin;
    int is_file = 0;
    utility_slice_t empty_sl;
    int rc;

    empty_sl.data = "";
    empty_sl.len  = 0U;

    if (path != NULL && strcmp(path, "-") != 0) {
        fp = fopen(path, "rb");
        if (fp == NULL) {
            fprintf(stderr, "a-de-regt stream: cannot open '%s'\n", path);
            return 1;
        }
        is_file = 1;
    }

    if (lang == ADR_LANG_AUTO && is_file) {
        lang = adr_overkill_detect_lang(path, empty_sl);
    }

    adr_stream_init(&st, lang, use_color, strip_ansi);
    rc = adr_stream_run_file(&st, fp, out);
    if (is_file) {
        fclose(fp);
    }
    return (rc == 0) ? 0 : 1;
}
