/******************************************************************************
- Filename:    utility_diagnostic.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Gen 2b Multi-File Diagnostic Collector & Include/Import
               Provenance Stack (Pure ANSI C89, Zero Direct Heap, Zero I/O,
               Zero <ctype.h>, Zero ANSI Color Codes).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_DIAG_H
#define ARCH_UTILS_UTILITY_DIAG_H

#include "utility_arena.h"
#include "utility_interner.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Severity levels (fixed-width utility_u32_t for clean ABI) */
#define UTILITY_DIAG_SEV_NOTE  ((utility_u32_t)0U)
#define UTILITY_DIAG_SEV_WARN  ((utility_u32_t)1U)
#define UTILITY_DIAG_SEV_ERROR ((utility_u32_t)2U)
#define UTILITY_DIAG_SEV_FATAL ((utility_u32_t)3U)

/* Sentinel indicating no parent #include / .pm provenance frame */
#define UTILITY_DIAG_NO_PARENT ((utility_u32_t)0xFFFFFFFFUL)

/* Default and hard-cap bounds */
#define UTILITY_DIAG_DEFAULT_MAX_DIAGS ((utility_u32_t)64U)
#define UTILITY_DIAG_HARD_MAX_DIAGS    ((utility_u32_t)4096U)

/*
 * Fixed-layout C89 POD diagnostic item (ABI-locked in omnivault_guard.h).
 * Zero hidden padding on ILP32 (40B) and LP64 (48B).
 */
typedef struct {
    utility_u32_t    severity;    /* UTILITY_DIAG_SEV_* */
    utility_u32_t    code;        /* consumer diagnostic code (e.g. 1 -> E0001) */
    utility_sym_id_t file_id;     /* interned filename ID (0 = <unknown>) */
    utility_u32_t    line;        /* 1-based line number (0 = unspecified) */
    utility_u32_t    col;         /* 1-based column number (0 = unspecified) */
    utility_u32_t    span_len;    /* highlight width in bytes */
    utility_u32_t    parent_idx;  /* index of parent frame or UTILITY_DIAG_NO_PARENT */
    utility_u32_t    reserved;    /* explicit zero padding */
    utility_slice_t  msg_slice;   /* arena-copied NUL-terminated message slice */
} utility_diag_item_t;

/*
 * Multi-file diagnostic collector bag (distinct from utility_slice.h's
 * single-error utility_diag_t, with bridge helper utility_diag_bag_ingest_diag).
 */
typedef struct {
    utility_arena_t        *arena;
    const utility_intern_t *intern;
    utility_diag_item_t    *items;
    utility_u32_t           max_diags;
    utility_u32_t           count;
    utility_u32_t           suppressed_count;
    utility_u32_t           error_count;
    utility_u32_t           warn_count;
} utility_diag_bag_t;

/*
 * Initialize diagnostic collector backed by `arena` (and optional `intern`
 * for resolving `file_id` during formatting). Pass 0 for `max_diags` to use
 * UTILITY_DIAG_DEFAULT_MAX_DIAGS (64).
 */
utility_error_t utility_diag_bag_init(
    utility_diag_bag_t *bag,
    utility_arena_t *arena,
    const utility_intern_t *intern,
    utility_u32_t max_diags
);

/*
 * Emit a diagnostic item into `bag`.
 * Copies `msg_cstr` into `bag->arena`. If `bag->count >= bag->max_diags`,
 * increments `suppressed_count` (still updating error/warn tallies) and
 * returns UTILITY_ERROR_SIZE_LIMIT fail-closed.
 * If `out_idx` is non-NULL, writes the stored item index on success (or
 * UTILITY_DIAG_NO_PARENT on suppression/error).
 */
utility_error_t utility_diag_bag_emit(
    utility_diag_bag_t *bag,
    utility_u32_t severity,
    utility_u32_t code,
    utility_sym_id_t file_id,
    utility_u32_t line,
    utility_u32_t col,
    utility_u32_t span_len,
    utility_u32_t parent_idx,
    const char *msg_cstr,
    utility_u32_t *out_idx
);

/*
 * Bridge helper: ingest a single-error `utility_diag_t` from utility_lexer /
 * utility_expr / utility_regex directly into `bag`.
 */
utility_error_t utility_diag_bag_ingest_diag(
    utility_diag_bag_t *bag,
    utility_u32_t severity,
    utility_sym_id_t file_id,
    utility_u32_t parent_idx,
    const utility_diag_t *src,
    utility_u32_t *out_idx
);

/* Count of stored items with severity >= min_severity. */
utility_u32_t utility_diag_bag_count(
    const utility_diag_bag_t *bag,
    utility_u32_t min_severity
);

/* Returns 1 if any ERROR or FATAL diagnostic was emitted (including suppressed). */
int utility_diag_bag_has_errors(const utility_diag_bag_t *bag);

/* Number of diagnostics suppressed after hitting max_diags. */
utility_u32_t utility_diag_bag_suppressed(const utility_diag_bag_t *bag);

/* Bounds-checked read of a stored diagnostic item. */
utility_error_t utility_diag_bag_get(
    const utility_diag_bag_t *bag,
    utility_u32_t idx,
    utility_diag_item_t *out_item
);

/*
 * Format diagnostic `idx` into `buf` (NUL-terminated, bounded by `buf_cap`)
 * as deterministic plain text (zero ANSI escapes):
 *   "<file>:<line>:<col>: <sev>[E0001]: <msg>"
 * Writes the number of bytes written (excluding NUL) to `*out_len` if non-NULL.
 */
utility_error_t utility_diag_bag_format_line(
    const utility_diag_bag_t *bag,
    utility_u32_t idx,
    char *buf,
    size_t buf_cap,
    size_t *out_len
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_DIAG_H */
