/******************************************************************************
- Filename:    utility_scanner.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Gen 2b Bounds-Checked Byte Cursor, Line/Col Tracker,
               and String-Escape Decoder for Non-C-Family Scanners (omniash,
               perlz v1.1, config/template parsers) — Pure ANSI C89, Zero
               Direct Heap, Zero <stdio.h>, Zero <ctype.h>, Zero getenv.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_SCAN_H
#define ARCH_UTILS_UTILITY_SCAN_H

#include "utility_arena.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Escape decoding option flags (utility_u32_t bitmask) */
#define UTILITY_SCAN_ESC_BASIC   ((utility_u32_t)0x01U) /* \n \r \t \\ \' \" \$ \a \b \f \v \0 */
#define UTILITY_SCAN_ESC_HEX_OCT ((utility_u32_t)0x02U) /* \xHH and \OOO (0..255) */
#define UTILITY_SCAN_ESC_STRICT  ((utility_u32_t)0x04U) /* fail on unknown \X instead of literal X */
#define UTILITY_SCAN_ESC_ALL     (UTILITY_SCAN_ESC_BASIC | UTILITY_SCAN_ESC_HEX_OCT)

/*
 * Fixed-layout C89 POD byte cursor (ABI-locked in omnivault_guard.h).
 * Zero hidden padding on ILP32 (20B) and LP64 (32B).
 */
typedef struct {
    const char   *data;  /* source buffer (non-owning, NUL-safe) */
    size_t        len;   /* total byte length */
    size_t        pos;   /* current 0-based byte offset */
    utility_u32_t line;  /* current 1-based line number */
    utility_u32_t col;   /* current 1-based column number */
} utility_scan_t;

/* Lightweight checkpoint for O(1) speculative lookahead & rewind. */
typedef struct {
    size_t        pos;
    utility_u32_t line;
    utility_u32_t col;
} utility_scan_mark_t;

/* Initialize cursor over `src` at pos=0, line=1, col=1. */
utility_error_t utility_scan_init(utility_scan_t *sc, utility_slice_t src);

/* Returns 1 if at end-of-input (or NULL), 0 otherwise. */
int utility_scan_eof(const utility_scan_t *sc);

/* Remaining unread bytes. */
size_t utility_scan_remaining(const utility_scan_t *sc);

/* Save and restore cursor position + line/col in O(1). */
utility_scan_mark_t utility_scan_mark(const utility_scan_t *sc);
void utility_scan_reset(utility_scan_t *sc, utility_scan_mark_t mark);

/* Bounds-checked byte peek (returns 1 if in bounds, 0 at EOF). */
int utility_scan_peek(const utility_scan_t *sc, unsigned char *out_ch);
int utility_scan_peek_at(const utility_scan_t *sc, size_t delta, unsigned char *out_ch);

/* Advance by 1 byte, updating line/col (treats \r\n as a single newline). */
int utility_scan_next(utility_scan_t *sc, unsigned char *out_ch);

/* Conditional match-and-consume (returns 1 if matched, 0 without advancing). */
int utility_scan_match_byte(utility_scan_t *sc, unsigned char expected);
int utility_scan_match_cstr(utility_scan_t *sc, const char *literal);

/* Skip ASCII horizontal whitespace (' ', '\t') or all ASCII whitespace. */
size_t utility_scan_skip_hspace(utility_scan_t *sc);
size_t utility_scan_skip_ws(utility_scan_t *sc);

/* Skip backslash line continuation (\\\n or \\\r\n). Returns 1 if skipped, 0 else. */
int utility_scan_skip_line_cont(utility_scan_t *sc);

/* Scan bytes until `delim` (not consumed) or EOF; returns zero-copy slice. */
utility_error_t utility_scan_take_until_byte(
    utility_scan_t *sc,
    unsigned char delim,
    utility_slice_t *out_slice
);

/* Return zero-copy slice covering [start_pos, sc->pos). */
utility_error_t utility_scan_slice_from(
    const utility_scan_t *sc,
    size_t start_pos,
    utility_slice_t *out_slice
);

/*
 * Decode one escape sequence IMMEDIATELY AFTER '\' has been consumed.
 * Writes decoded byte to `*out_byte`. Fails closed with UTILITY_ERR_TRUNCATED
 * on EOF or UTILITY_ERROR_INVALID_INPUT on invalid hex/octal/strict escape.
 */
utility_error_t utility_scan_decode_escape(
    utility_scan_t *sc,
    utility_u32_t flags,
    unsigned char *out_byte
);

/*
 * Scan a quoted string starting AFTER the opening `quote_ch` has been consumed,
 * decoding escapes when `esc_flags != 0` (or copying raw when `esc_flags == 0`,
 * e.g. POSIX single-quoted strings). Consumes closing `quote_ch` and stores the
 * decoded NUL-terminated bytes in `arena`. Fails closed with
 * UTILITY_ERR_TRUNCATED if EOF is reached before closing `quote_ch`.
 */
utility_error_t utility_scan_decode_quoted(
    utility_scan_t *sc,
    utility_arena_t *arena,
    unsigned char quote_ch,
    utility_u32_t esc_flags,
    utility_slice_t *out_slice
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_SCAN_H */
