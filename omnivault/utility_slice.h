/******************************************************************************
- Filename:    utility_slice.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Non-Owning Byte Slices & Pinpointed Diagnostic
               Context (Pure ANSI C89, Zero Heap, Zero I/O, Zero <ctype.h>).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_SLICE_H
#define ARCH_UTILS_UTILITY_SLICE_H

#include "utility_portable.h"
#include "utility_defensive.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pinpointed Diagnostic Record (Gen 2).
 *
 * Ownership contract:
 *   - `code` uses the existing Gen 1 `utility_error_t` enum unchanged.
 *   - `line` and `col` are 1-based source coordinates (0 when unspecified).
 *   - `offset` is the 0-based byte offset in the input buffer.
 *   - `msg` MUST point to a static-lifetime string literal (or NULL).
 *     Callers MUST NOT pass heap or stack buffers to `msg` and MUST NOT free it.
 */
typedef struct {
    utility_error_t code;
    size_t          line;
    size_t          col;
    size_t          offset;
    const char     *msg;
} utility_diag_t;

/* Reset diagnostic record to UTILITY_SUCCESS / zero coordinates / NULL msg. */
void utility_diag_clear(utility_diag_t *diag);

/* Populate diagnostic record with static-lifetime message pointer. */
void utility_diag_set(
    utility_diag_t *diag,
    utility_error_t code,
    size_t line,
    size_t col,
    size_t offset,
    const char *static_msg
);

/*
 * Non-Owning Byte Slice (Explicit Pointer + Length).
 *
 * Validity invariant:
 *   - Valid iff !(data == NULL && len > 0).
 *   - Both {NULL, 0} and {non_null_ptr, 0} are valid empty slices.
 *   - Embedded NUL ('\0') bytes are permitted and preserved across all APIs.
 */
typedef struct {
    const char *data;
    size_t      len;
} utility_slice_t;

/* Construct a canonical empty slice {NULL, 0}. */
utility_slice_t utility_slice_empty(void);

/* Construct a validated slice from (data, len); rejects (NULL, len > 0). */
utility_error_t utility_slice_from_parts(
    const char *data,
    size_t len,
    utility_slice_t *out
);

/* Construct a slice from a NUL-terminated C string (NULL -> empty slice). */
utility_slice_t utility_slice_from_cstr(const char *cstr);

/* Returns 1 if slice satisfies !(data == NULL && len > 0), else 0. */
int utility_slice_is_valid(utility_slice_t s);

/* Exact byte-wise equality (returns 1 if equal and valid, else 0). */
int utility_slice_eq(utility_slice_t a, utility_slice_t b);

/* Exact equality against a NUL-terminated C string (NULL cstr -> 0). */
int utility_slice_eq_cstr(utility_slice_t a, const char *cstr);

/* Unsigned lexicographical comparison: returns -1, 0, or 1. */
int utility_slice_cmp(utility_slice_t a, utility_slice_t b);

/* Prefix / suffix predicates (returns 1 if matched and valid, else 0). */
int utility_slice_starts_with(utility_slice_t s, utility_slice_t prefix);
int utility_slice_ends_with(utility_slice_t s, utility_slice_t suffix);

/*
 * Locale-independent ASCII whitespace trimming (' ', '\t', '\r', '\n', '\v', '\f').
 * High-bit bytes (0x80..0xFF) are never treated as whitespace and never trigger UB.
 */
utility_slice_t utility_slice_trim_left(utility_slice_t s);
utility_slice_t utility_slice_trim_right(utility_slice_t s);
utility_slice_t utility_slice_trim(utility_slice_t s);

/*
 * Search for first occurrence of `byte` or `needle`.
 * Returns 1 if found (writing index to *out_index when non-NULL), else 0.
 */
int utility_slice_find_byte(
    utility_slice_t s,
    unsigned char byte,
    size_t *out_index
);

int utility_slice_find_slice(
    utility_slice_t haystack,
    utility_slice_t needle,
    size_t *out_index
);

/*
 * Overflow-safe sub-slice extraction without NULL + 0 UB.
 * Validates start <= s.len && len <= s.len - start.
 */
utility_error_t utility_slice_sub(
    utility_slice_t s,
    size_t start,
    size_t len,
    utility_slice_t *out
);

/*
 * Split `s` at the first occurrence of `delim`.
 * Alias-safe: left_out or right_out may point to the caller's input variable.
 * Returns 1 if delimiter was found (left_out before delim, right_out after).
 * Returns 0 if not found (left_out = s, right_out = empty).
 */
int utility_slice_split_once(
    utility_slice_t s,
    unsigned char delim,
    utility_slice_t *left_out,
    utility_slice_t *right_out
);

/*
 * Copy slice into a caller-provided NUL-terminated buffer.
 * Fails closed with UTILITY_ERROR_BUFFER_OVERFLOW if s.len >= dst_cap.
 */
utility_error_t utility_slice_copy_to_cstr(
    utility_slice_t s,
    char *dst,
    size_t dst_cap
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_SLICE_H */
