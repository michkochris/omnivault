/******************************************************************************
- Filename:    utility_slice.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Non-Owning Byte Slices & Pinpointed Diagnostic
               Context Implementation (Pure ANSI C89, Zero Heap, Zero I/O,
               Zero <ctype.h>, UBSan-Safe NULL/Zero-Length Guards).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_slice.h"

/* Explicit locale-independent ASCII whitespace test (no <ctype.h>). */
static int slice_is_ascii_ws(unsigned char ch)
{
    return (ch == (unsigned char)' '  ||
            ch == (unsigned char)'\t' ||
            ch == (unsigned char)'\r' ||
            ch == (unsigned char)'\n' ||
            ch == (unsigned char)'\v' ||
            ch == (unsigned char)'\f');
}

void utility_diag_clear(utility_diag_t *diag)
{
    if (diag == NULL) {
        return;
    }
    diag->code   = UTILITY_SUCCESS;
    diag->line   = 0U;
    diag->col    = 0U;
    diag->offset = 0U;
    diag->msg    = NULL;
}

void utility_diag_set(
    utility_diag_t *diag,
    utility_error_t code,
    size_t line,
    size_t col,
    size_t offset,
    const char *static_msg
)
{
    if (diag == NULL) {
        return;
    }
    diag->code   = code;
    diag->line   = line;
    diag->col    = col;
    diag->offset = offset;
    diag->msg    = static_msg;
}

utility_slice_t utility_slice_empty(void)
{
    utility_slice_t s;
    s.data = NULL;
    s.len  = 0U;
    return s;
}

utility_error_t utility_slice_from_parts(
    const char *data,
    size_t len,
    utility_slice_t *out
)
{
    if (out == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (data == NULL && len > 0U) {
        out->data = NULL;
        out->len  = 0U;
        return UTILITY_ERROR_INVALID_INPUT;
    }
    out->data = data;
    out->len  = len;
    return UTILITY_SUCCESS;
}

utility_slice_t utility_slice_from_cstr(const char *cstr)
{
    utility_slice_t s;
    if (cstr == NULL) {
        s.data = NULL;
        s.len  = 0U;
        return s;
    }
    s.data = cstr;
    s.len  = strlen(cstr);
    return s;
}

int utility_slice_is_valid(utility_slice_t s)
{
    if (s.data == NULL && s.len > 0U) {
        return 0;
    }
    return 1;
}

int utility_slice_eq(utility_slice_t a, utility_slice_t b)
{
    if (!utility_slice_is_valid(a) || !utility_slice_is_valid(b)) {
        return 0;
    }
    if (a.len != b.len) {
        return 0;
    }
    if (a.len == 0U) {
        return 1;
    }
    return (memcmp(a.data, b.data, a.len) == 0) ? 1 : 0;
}

int utility_slice_eq_cstr(utility_slice_t a, const char *cstr)
{
    if (!utility_slice_is_valid(a) || cstr == NULL) {
        return 0;
    }
    return utility_slice_eq(a, utility_slice_from_cstr(cstr));
}

int utility_slice_cmp(utility_slice_t a, utility_slice_t b)
{
    size_t alen;
    size_t blen;
    size_t min_len;
    int cmp;

    alen = (a.data != NULL) ? a.len : 0U;
    blen = (b.data != NULL) ? b.len : 0U;
    min_len = (alen < blen) ? alen : blen;

    if (min_len > 0U) {
        cmp = memcmp(a.data, b.data, min_len);
        if (cmp < 0) {
            return -1;
        }
        if (cmp > 0) {
            return 1;
        }
    }
    if (alen < blen) {
        return -1;
    }
    if (alen > blen) {
        return 1;
    }
    return 0;
}

int utility_slice_starts_with(utility_slice_t s, utility_slice_t prefix)
{
    if (!utility_slice_is_valid(s) || !utility_slice_is_valid(prefix)) {
        return 0;
    }
    if (prefix.len > s.len) {
        return 0;
    }
    if (prefix.len == 0U) {
        return 1;
    }
    return (memcmp(s.data, prefix.data, prefix.len) == 0) ? 1 : 0;
}

int utility_slice_ends_with(utility_slice_t s, utility_slice_t suffix)
{
    size_t off;

    if (!utility_slice_is_valid(s) || !utility_slice_is_valid(suffix)) {
        return 0;
    }
    if (suffix.len > s.len) {
        return 0;
    }
    if (suffix.len == 0U) {
        return 1;
    }
    off = s.len - suffix.len;
    return (memcmp(s.data + off, suffix.data, suffix.len) == 0) ? 1 : 0;
}

utility_slice_t utility_slice_trim_left(utility_slice_t s)
{
    size_t i;
    size_t rem;
    utility_slice_t out;

    if (!utility_slice_is_valid(s)) {
        return utility_slice_empty();
    }
    if (s.len == 0U) {
        return s;
    }
    i = 0U;
    while (i < s.len && slice_is_ascii_ws((unsigned char)s.data[i])) {
        i += 1U;
    }
    rem = s.len - i;
    if (rem == 0U) {
        return utility_slice_empty();
    }
    out.data = s.data + i;
    out.len  = rem;
    return out;
}

utility_slice_t utility_slice_trim_right(utility_slice_t s)
{
    size_t n;
    utility_slice_t out;

    if (!utility_slice_is_valid(s)) {
        return utility_slice_empty();
    }
    if (s.len == 0U) {
        return s;
    }
    n = s.len;
    while (n > 0U && slice_is_ascii_ws((unsigned char)s.data[n - 1U])) {
        n -= 1U;
    }
    if (n == 0U) {
        return utility_slice_empty();
    }
    out.data = s.data;
    out.len  = n;
    return out;
}

utility_slice_t utility_slice_trim(utility_slice_t s)
{
    return utility_slice_trim_right(utility_slice_trim_left(s));
}

int utility_slice_find_byte(
    utility_slice_t s,
    unsigned char byte,
    size_t *out_index
)
{
    const void *hit;

    if (!utility_slice_is_valid(s) || s.len == 0U) {
        return 0;
    }
    hit = memchr(s.data, (int)byte, s.len);
    if (hit == NULL) {
        return 0;
    }
    if (out_index != NULL) {
        *out_index = (size_t)((const char *)hit - s.data);
    }
    return 1;
}

int utility_slice_find_slice(
    utility_slice_t haystack,
    utility_slice_t needle,
    size_t *out_index
)
{
    size_t limit;
    size_t i;
    unsigned char first;

    if (!utility_slice_is_valid(haystack) || !utility_slice_is_valid(needle)) {
        return 0;
    }
    if (needle.len == 0U) {
        if (out_index != NULL) {
            *out_index = 0U;
        }
        return 1;
    }
    if (needle.len > haystack.len) {
        return 0;
    }
    limit = haystack.len - needle.len;
    first = (unsigned char)needle.data[0];

    for (i = 0U; i <= limit; ++i) {
        if ((unsigned char)haystack.data[i] == first) {
            if (needle.len == 1U ||
                memcmp(haystack.data + i, needle.data, needle.len) == 0) {
                if (out_index != NULL) {
                    *out_index = i;
                }
                return 1;
            }
        }
    }
    return 0;
}

utility_error_t utility_slice_sub(
    utility_slice_t s,
    size_t start,
    size_t len,
    utility_slice_t *out
)
{
    if (out == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(s)) {
        out->data = NULL;
        out->len  = 0U;
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (start > s.len || len > s.len - start) {
        out->data = NULL;
        out->len  = 0U;
        return UTILITY_ERROR_INVALID_SIZE;
    }
    if (len == 0U) {
        /* Guard against NULL + 0 UB when s.data == NULL. */
        out->data = (s.data != NULL) ? (s.data + start) : NULL;
        out->len  = 0U;
        return UTILITY_SUCCESS;
    }
    out->data = s.data + start;
    out->len  = len;
    return UTILITY_SUCCESS;
}

int utility_slice_split_once(
    utility_slice_t s,
    unsigned char delim,
    utility_slice_t *left_out,
    utility_slice_t *right_out
)
{
    /* Copy input by value so left_out or right_out may alias caller's slice. */
    utility_slice_t src;
    utility_slice_t left;
    utility_slice_t right;
    size_t pos;

    src = s;
    if (!utility_slice_is_valid(src)) {
        if (left_out != NULL) {
            *left_out = utility_slice_empty();
        }
        if (right_out != NULL) {
            *right_out = utility_slice_empty();
        }
        return 0;
    }
    if (!utility_slice_find_byte(src, delim, &pos)) {
        if (left_out != NULL) {
            *left_out = src;
        }
        if (right_out != NULL) {
            *right_out = utility_slice_empty();
        }
        return 0;
    }
    (void)utility_slice_sub(src, 0U, pos, &left);
    (void)utility_slice_sub(src, pos + 1U, src.len - pos - 1U, &right);
    if (left_out != NULL) {
        *left_out = left;
    }
    if (right_out != NULL) {
        *right_out = right;
    }
    return 1;
}

utility_error_t utility_slice_copy_to_cstr(
    utility_slice_t s,
    char *dst,
    size_t dst_cap
)
{
    if (dst == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(s)) {
        if (dst_cap > 0U) {
            dst[0] = '\0';
        }
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (dst_cap == 0U || s.len >= dst_cap) {
        if (dst_cap > 0U) {
            dst[0] = '\0';
        }
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }
    if (s.len > 0U) {
        memcpy(dst, s.data, s.len);
    }
    dst[s.len] = '\0';
    return UTILITY_SUCCESS;
}
