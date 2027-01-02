/******************************************************************************
 * Filename:    a-de-regt_regex.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Co-Equal Layer 0 `a-de-regt` Linear-Time Pike-VM Regex Wrapper
 *              & Color-Coded Regex Syntax Highlighter.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "a-de-regt_regex.h"

static int adr_re_is_digit(char c) {
    return (c >= '0' && c <= '9') ? 1 : 0;
}

int adr_regex_validate_pattern(utility_slice_t pattern,
                               utility_u32_t *out_err_col,
                               char *out_msg,
                               size_t msg_cap) {
    size_t i = 0U;
    int paren_depth = 0;
    size_t first_open_paren = 0U;

    if (out_err_col) *out_err_col = 1U;
    if (out_msg && msg_cap > 0U) out_msg[0] = '\0';

    if (pattern.data == NULL) {
        return 0;
    }

    while (i < pattern.len) {
        char c = pattern.data[i];
        if (c == '\\') {
            if (i + 1U >= pattern.len) {
                if (out_err_col) *out_err_col = (utility_u32_t)(i + 1U);
                if (out_msg && msg_cap > 0U) (void)snprintf(out_msg, msg_cap, "dangling trailing backslash in regex");
                return -1;
            }
            i += 2U;
            continue;
        }
        if (c == '[') {
            size_t start = i++;
            int closed = 0;
            if (i < pattern.len && pattern.data[i] == '^') i++;
            if (i < pattern.len && pattern.data[i] == ']') i++;
            while (i < pattern.len) {
                if (pattern.data[i] == '\\' && i + 1U < pattern.len) {
                    i += 2U;
                    continue;
                }
                if (pattern.data[i] == ']') {
                    closed = 1;
                    i++;
                    break;
                }
                i++;
            }
            if (!closed) {
                if (out_err_col) *out_err_col = (utility_u32_t)(start + 1U);
                if (out_msg && msg_cap > 0U) (void)snprintf(out_msg, msg_cap, "unclosed character class '[' in regex");
                return -1;
            }
            continue;
        }
        if (c == '(') {
            if (paren_depth == 0) first_open_paren = i;
            paren_depth++;
            i++;
            continue;
        }
        if (c == ')') {
            if (paren_depth == 0) {
                if (out_err_col) *out_err_col = (utility_u32_t)(i + 1U);
                if (out_msg && msg_cap > 0U) (void)snprintf(out_msg, msg_cap, "unexpected ')' in regex");
                return -1;
            }
            paren_depth--;
            i++;
            continue;
        }
        if (c == '{') {
            size_t start = i++;
            int closed = 0;
            while (i < pattern.len && (adr_re_is_digit(pattern.data[i]) || pattern.data[i] == ',')) {
                i++;
            }
            if (i < pattern.len && pattern.data[i] == '}') {
                closed = 1;
                i++;
            }
            if (!closed) {
                if (out_err_col) *out_err_col = (utility_u32_t)(start + 1U);
                if (out_msg && msg_cap > 0U) (void)snprintf(out_msg, msg_cap, "unclosed quantifier '{' in regex");
                return -1;
            }
            continue;
        }
        i++;
    }

    if (paren_depth > 0) {
        if (out_err_col) *out_err_col = (utility_u32_t)(first_open_paren + 1U);
        if (out_msg && msg_cap > 0U) (void)snprintf(out_msg, msg_cap, "unclosed capture group '(' in regex");
        return -1;
    }

    return 0;
}

int adr_regex_highlight_pattern(FILE *out, utility_slice_t pattern, int use_color) {
    const adr_palette_t *pal = adr_palette_get(use_color);
    size_t i = 0U;
    int paren_depth = 0;
    int had_err = 0;

    if (out == NULL || pattern.data == NULL) {
        return 0;
    }

    while (i < pattern.len) {
        char c = pattern.data[i];

        if (c == '\\') {
            if (i + 1U >= pattern.len) {
                (void)adr_color_emit(out, pal->red, pal->reset, pattern.data + i, 1U);
                had_err = 1;
                break;
            }
            {
                char nxt = pattern.data[i + 1U];
                const char *col = pal->purple;
                if (nxt == 'd' || nxt == 'D' || nxt == 's' || nxt == 'S' || nxt == 'w' || nxt == 'W') {
                    col = pal->blue;
                } else if (nxt == 'b' || nxt == 'B') {
                    col = pal->white;
                }
                (void)adr_color_emit(out, col, pal->reset, pattern.data + i, 2U);
            }
            i += 2U;
            continue;
        }

        if (c == '[') {
            size_t start = i++;
            int closed = 0;
            if (i < pattern.len && pattern.data[i] == '^') i++;
            if (i < pattern.len && pattern.data[i] == ']') i++;
            while (i < pattern.len) {
                if (pattern.data[i] == '\\' && i + 1U < pattern.len) {
                    i += 2U;
                    continue;
                }
                if (pattern.data[i] == ']') {
                    closed = 1;
                    i++;
                    break;
                }
                i++;
            }
            (void)adr_color_emit(out, closed ? pal->blue : pal->red, pal->reset,
                                 pattern.data + start, i - start);
            if (!closed) had_err = 1;
            continue;
        }

        if (c == '(') {
            paren_depth++;
            (void)adr_color_emit(out, pal->cyan, pal->reset, pattern.data + i, 1U);
            i++;
            continue;
        }
        if (c == ')') {
            if (paren_depth > 0) {
                paren_depth--;
                (void)adr_color_emit(out, pal->cyan, pal->reset, pattern.data + i, 1U);
            } else {
                (void)adr_color_emit(out, pal->red, pal->reset, pattern.data + i, 1U);
                had_err = 1;
            }
            i++;
            continue;
        }
        if (c == '|') {
            (void)adr_color_emit(out, pal->cyan, pal->reset, pattern.data + i, 1U);
            i++;
            continue;
        }
        if (c == '^' || c == '$' || c == '*' || c == '+' || c == '?') {
            (void)adr_color_emit(out, pal->white, pal->reset, pattern.data + i, 1U);
            i++;
            continue;
        }
        if (c == '{') {
            size_t start = i++;
            int closed = 0;
            while (i < pattern.len && (adr_re_is_digit(pattern.data[i]) || pattern.data[i] == ',')) {
                i++;
            }
            if (i < pattern.len && pattern.data[i] == '}') {
                closed = 1;
                i++;
            }
            (void)adr_color_emit(out, closed ? pal->white : pal->red, pal->reset,
                                 pattern.data + start, i - start);
            if (!closed) had_err = 1;
            continue;
        }

        fputc(c, out);
        i++;
    }

    if (paren_depth > 0) {
        had_err = 1;
    }
    return had_err;
}
