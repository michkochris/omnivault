/******************************************************************************
- Filename:    utility_scanner.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Gen 2b Bounds-Checked Byte Cursor & Escape Decoder
               (Pure ANSI C89, Zero Direct Heap, Zero <stdio.h>, Zero <ctype.h>).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_scanner.h"
#include "utility_security.h"
#include <string.h>

static int scan_hex_val(unsigned char ch)
{
    if (ch >= (unsigned char)'0' && ch <= (unsigned char)'9') {
        return (int)(ch - (unsigned char)'0');
    }
    if (ch >= (unsigned char)'a' && ch <= (unsigned char)'f') {
        return 10 + (int)(ch - (unsigned char)'a');
    }
    if (ch >= (unsigned char)'A' && ch <= (unsigned char)'F') {
        return 10 + (int)(ch - (unsigned char)'A');
    }
    return -1;
}

static int scan_is_oct(unsigned char ch)
{
    return (ch >= (unsigned char)'0' && ch <= (unsigned char)'7') ? 1 : 0;
}

utility_error_t utility_scan_init(utility_scan_t *sc, utility_slice_t src)
{
    if (sc == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(src)) {
        memset(sc, 0, sizeof(*sc));
        return UTILITY_ERROR_INVALID_INPUT;
    }
    sc->data = src.data;
    sc->len  = src.len;
    sc->pos  = 0U;
    sc->line = 1U;
    sc->col  = 1U;
    return UTILITY_SUCCESS;
}

int utility_scan_eof(const utility_scan_t *sc)
{
    if (sc == NULL || sc->pos >= sc->len) {
        return 1;
    }
    return 0;
}

size_t utility_scan_remaining(const utility_scan_t *sc)
{
    if (sc == NULL || sc->pos >= sc->len) {
        return 0U;
    }
    return sc->len - sc->pos;
}

utility_scan_mark_t utility_scan_mark(const utility_scan_t *sc)
{
    utility_scan_mark_t m;
    if (sc == NULL) {
        m.pos  = 0U;
        m.line = 1U;
        m.col  = 1U;
        return m;
    }
    m.pos  = sc->pos;
    m.line = sc->line;
    m.col  = sc->col;
    return m;
}

void utility_scan_reset(utility_scan_t *sc, utility_scan_mark_t mark)
{
    if (sc == NULL || mark.pos > sc->len) {
        return;
    }
    sc->pos  = mark.pos;
    sc->line = mark.line;
    sc->col  = mark.col;
}

int utility_scan_peek(const utility_scan_t *sc, unsigned char *out_ch)
{
    if (sc == NULL || sc->pos >= sc->len) {
        return 0;
    }
    if (out_ch != NULL) {
        *out_ch = (unsigned char)sc->data[sc->pos];
    }
    return 1;
}

int utility_scan_peek_at(const utility_scan_t *sc, size_t delta, unsigned char *out_ch)
{
    if (sc == NULL || delta >= sc->len || sc->pos > sc->len - 1U - delta) {
        return 0;
    }
    if (out_ch != NULL) {
        *out_ch = (unsigned char)sc->data[sc->pos + delta];
    }
    return 1;
}

int utility_scan_next(utility_scan_t *sc, unsigned char *out_ch)
{
    unsigned char ch;

    if (sc == NULL || sc->pos >= sc->len) {
        return 0;
    }
    ch = (unsigned char)sc->data[sc->pos++];
    if (ch == (unsigned char)'\n') {
        sc->line++;
        sc->col = 1U;
    } else if (ch == (unsigned char)'\r') {
        /* If followed by '\n', let '\n' increment line; bare '\r' increments line. */
        if (sc->pos >= sc->len || (unsigned char)sc->data[sc->pos] != (unsigned char)'\n') {
            sc->line++;
            sc->col = 1U;
        }
    } else {
        sc->col++;
    }
    if (out_ch != NULL) {
        *out_ch = ch;
    }
    return 1;
}

int utility_scan_match_byte(utility_scan_t *sc, unsigned char expected)
{
    unsigned char ch = 0U;

    if (!utility_scan_peek(sc, &ch) || ch != expected) {
        return 0;
    }
    (void)utility_scan_next(sc, NULL);
    return 1;
}

int utility_scan_match_cstr(utility_scan_t *sc, const char *literal)
{
    size_t n;
    size_t i;

    if (sc == NULL || literal == NULL) {
        return 0;
    }
    n = strlen(literal);
    if (n > utility_scan_remaining(sc)) {
        return 0;
    }
    if (n > 0U && memcmp(sc->data + sc->pos, literal, n) != 0) {
        return 0;
    }
    for (i = 0U; i < n; i++) {
        (void)utility_scan_next(sc, NULL);
    }
    return 1;
}

size_t utility_scan_skip_hspace(utility_scan_t *sc)
{
    size_t count = 0U;
    unsigned char ch = 0U;

    while (utility_scan_peek(sc, &ch) &&
           (ch == (unsigned char)' ' || ch == (unsigned char)'\t')) {
        (void)utility_scan_next(sc, NULL);
        count++;
    }
    return count;
}

size_t utility_scan_skip_ws(utility_scan_t *sc)
{
    size_t count = 0U;
    unsigned char ch = 0U;

    while (utility_scan_peek(sc, &ch) &&
           (ch == (unsigned char)' ' || ch == (unsigned char)'\t' ||
            ch == (unsigned char)'\r' || ch == (unsigned char)'\n')) {
        (void)utility_scan_next(sc, NULL);
        count++;
    }
    return count;
}

int utility_scan_skip_line_cont(utility_scan_t *sc)
{
    unsigned char c0 = 0U;
    unsigned char c1 = 0U;
    unsigned char c2 = 0U;

    if (!utility_scan_peek(sc, &c0) || c0 != (unsigned char)'\\') {
        return 0;
    }
    if (utility_scan_peek_at(sc, 1U, &c1) && c1 == (unsigned char)'\n') {
        (void)utility_scan_next(sc, NULL);
        (void)utility_scan_next(sc, NULL);
        return 1;
    }
    if (utility_scan_peek_at(sc, 1U, &c1) && c1 == (unsigned char)'\r' &&
        utility_scan_peek_at(sc, 2U, &c2) && c2 == (unsigned char)'\n') {
        (void)utility_scan_next(sc, NULL);
        (void)utility_scan_next(sc, NULL);
        (void)utility_scan_next(sc, NULL);
        return 1;
    }
    return 0;
}

utility_error_t utility_scan_take_until_byte(
    utility_scan_t *sc,
    unsigned char delim,
    utility_slice_t *out_slice
)
{
    size_t start;
    unsigned char ch = 0U;

    if (sc == NULL || out_slice == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    start = sc->pos;
    while (utility_scan_peek(sc, &ch) && ch != delim) {
        (void)utility_scan_next(sc, NULL);
    }
    return utility_scan_slice_from(sc, start, out_slice);
}

utility_error_t utility_scan_slice_from(
    const utility_scan_t *sc,
    size_t start_pos,
    utility_slice_t *out_slice
)
{
    if (sc == NULL || out_slice == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (start_pos > sc->pos || sc->pos > sc->len) {
        out_slice->data = NULL;
        out_slice->len  = 0U;
        return UTILITY_ERROR_INVALID_INPUT;
    }
    out_slice->data = (sc->pos > start_pos) ? (sc->data + start_pos) : NULL;
    out_slice->len  = sc->pos - start_pos;
    return UTILITY_SUCCESS;
}

utility_error_t utility_scan_decode_escape(
    utility_scan_t *sc,
    utility_u32_t flags,
    unsigned char *out_byte
)
{
    unsigned char ch = 0U;

    if (sc == NULL || out_byte == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_scan_next(sc, &ch)) {
        return UTILITY_ERR_TRUNCATED;
    }

    if ((flags & UTILITY_SCAN_ESC_HEX_OCT) != 0U) {
        if (ch == (unsigned char)'x') {
            unsigned char h1 = 0U;
            unsigned char h2 = 0U;
            int v1;
            int v2;
            if (!utility_scan_peek(sc, &h1)) {
                return UTILITY_ERR_TRUNCATED;
            }
            v1 = scan_hex_val(h1);
            if (v1 < 0) {
                return UTILITY_ERROR_INVALID_INPUT;
            }
            (void)utility_scan_next(sc, NULL);
            if (utility_scan_peek(sc, &h2)) {
                v2 = scan_hex_val(h2);
                if (v2 >= 0) {
                    (void)utility_scan_next(sc, NULL);
                    *out_byte = (unsigned char)((v1 << 4) | v2);
                    return UTILITY_SUCCESS;
                }
            }
            *out_byte = (unsigned char)v1;
            return UTILITY_SUCCESS;
        }
        if (scan_is_oct(ch)) {
            unsigned int acc = (unsigned int)(ch - (unsigned char)'0');
            unsigned char nxt = 0U;
            int count;
            for (count = 0; count < 2; count++) {
                if (utility_scan_peek(sc, &nxt) && scan_is_oct(nxt)) {
                    (void)utility_scan_next(sc, NULL);
                    acc = (acc * 8U) + (unsigned int)(nxt - (unsigned char)'0');
                } else {
                    break;
                }
            }
            if (acc > 255U) {
                return UTILITY_ERROR_INVALID_INPUT;
            }
            *out_byte = (unsigned char)acc;
            return UTILITY_SUCCESS;
        }
    }

    if ((flags & UTILITY_SCAN_ESC_BASIC) != 0U) {
        switch (ch) {
            case 'n':  *out_byte = (unsigned char)'\n'; return UTILITY_SUCCESS;
            case 'r':  *out_byte = (unsigned char)'\r'; return UTILITY_SUCCESS;
            case 't':  *out_byte = (unsigned char)'\t'; return UTILITY_SUCCESS;
            case 'a':  *out_byte = (unsigned char)'\a'; return UTILITY_SUCCESS;
            case 'b':  *out_byte = (unsigned char)'\b'; return UTILITY_SUCCESS;
            case 'f':  *out_byte = (unsigned char)'\f'; return UTILITY_SUCCESS;
            case 'v':  *out_byte = (unsigned char)'\v'; return UTILITY_SUCCESS;
            case '0':  *out_byte = (unsigned char)'\0'; return UTILITY_SUCCESS;
            case '\\': *out_byte = (unsigned char)'\\'; return UTILITY_SUCCESS;
            case '\'': *out_byte = (unsigned char)'\''; return UTILITY_SUCCESS;
            case '"':  *out_byte = (unsigned char)'"';  return UTILITY_SUCCESS;
            case '$':  *out_byte = (unsigned char)'$';  return UTILITY_SUCCESS;
            default: break;
        }
    }

    if ((flags & UTILITY_SCAN_ESC_STRICT) != 0U) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    *out_byte = ch;
    return UTILITY_SUCCESS;
}

utility_error_t utility_scan_decode_quoted(
    utility_scan_t *sc,
    utility_arena_t *arena,
    unsigned char quote_ch,
    utility_u32_t esc_flags,
    utility_slice_t *out_slice
)
{
    utility_scan_mark_t start_mark;
    size_t max_out;
    size_t out_len = 0U;
    void *raw = NULL;
    char *dst;
    unsigned char ch = 0U;
    utility_error_t rc;

    if (sc == NULL || arena == NULL || out_slice == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    out_slice->data = NULL;
    out_slice->len  = 0U;

    /* Pass 1: measure decoded length & validate closing delimiter cleanly. */
    start_mark = utility_scan_mark(sc);
    max_out = 0U;
    for (;;) {
        if (esc_flags != 0U && utility_scan_skip_line_cont(sc)) {
            continue;
        }
        if (!utility_scan_next(sc, &ch)) {
            utility_scan_reset(sc, start_mark);
            return UTILITY_ERR_TRUNCATED;
        }
        if (ch == quote_ch) {
            break;
        }
        if (ch == (unsigned char)'\\' && esc_flags != 0U) {
            unsigned char decoded = 0U;
            rc = utility_scan_decode_escape(sc, esc_flags, &decoded);
            if (rc != UTILITY_SUCCESS) {
                utility_scan_reset(sc, start_mark);
                return rc;
            }
            max_out++;
        } else {
            max_out++;
        }
    }

    /* Allocate exact output + trailing NUL from arena. */
    rc = utility_arena_alloc_align(arena, max_out + 1U, 1U, &raw);
    if (rc != UTILITY_SUCCESS) {
        utility_scan_reset(sc, start_mark);
        return rc;
    }
    dst = (char *)raw;

    /* Pass 2: replay and write decoded bytes. */
    utility_scan_reset(sc, start_mark);
    for (;;) {
        if (esc_flags != 0U && utility_scan_skip_line_cont(sc)) {
            continue;
        }
        (void)utility_scan_next(sc, &ch);
        if (ch == quote_ch) {
            break;
        }
        if (ch == (unsigned char)'\\' && esc_flags != 0U) {
            unsigned char decoded = 0U;
            (void)utility_scan_decode_escape(sc, esc_flags, &decoded);
            dst[out_len++] = (char)decoded;
        } else {
            dst[out_len++] = (char)ch;
        }
    }
    dst[out_len] = '\0';

    out_slice->data = dst;
    out_slice->len  = out_len;
    return UTILITY_SUCCESS;
}
