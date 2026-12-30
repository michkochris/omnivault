/******************************************************************************
- Filename:    utility_arena.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Deterministic Bump-Pointer Arena Allocator &
               Monotonic Slice String Interner (Pure ANSI C89, Zero I/O,
               Zero <ctype.h>, Bomb-Cap Hardened).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_ARENA_H
#define ARCH_UTILS_UTILITY_ARENA_H

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_security.h"
#include "utility_slice.h"

#ifdef __cplusplus
extern "C" {
#endif

/* --- Arena Defaults --- */
#define UTILITY_ARENA_DEFAULT_BLOCK_BYTES ((size_t)65536U)
#define UTILITY_ARENA_DEFAULT_MAX_BYTES   ((size_t)(64U * 1024U * 1024U))

/* Internal chained block header (embedded for fixed arenas, malloc'd for heap arenas). */
typedef struct utility_arena_block {
    struct utility_arena_block *prev;
    struct utility_arena_block *next;
    unsigned char              *base;
    size_t                      cap;
    size_t                      used;
    size_t                      alloc_total; /* header + payload charged to max_bytes_cap */
    int                         is_heap;
} utility_arena_block_t;

/*
 * Deterministic Bump-Pointer Arena.
 *
 * Modes:
 *   - Fixed-buffer (is_fixed == 1): zero malloc, aligns start cursor up to
 *     UTILITY_DEFAULT_ALIGN; returns UTILITY_ERROR_BUFFER_OVERFLOW when full.
 *   - Heap-backed (is_fixed == 0): chained blocks charged (header + payload)
 *     against max_bytes_cap; returns UTILITY_ERR_SEC_BOMB_CAP on cap breach.
 */
typedef struct {
    utility_arena_block_t *head;
    utility_arena_block_t *current;
    utility_arena_block_t  fixed_block;
    size_t                 default_block_bytes;
    size_t                 max_bytes_cap;
    size_t                 used_bytes;
    size_t                 capacity_bytes;
    size_t                 total_allocated_bytes;
    utility_u64_t          arena_id;
    utility_u64_t          generation;
    int                    is_fixed;
} utility_arena_t;

/*
 * Validated rewind bookmark for scratch/scoped arena resets.
 * Foreign marks, post-reset marks, and stale inner marks are rejected with
 * UTILITY_ERROR_INVALID_INPUT without mutating arena state.
 */
typedef struct {
    utility_u64_t arena_id;
    utility_u64_t generation;
    void         *block;
    size_t        offset;
    int           valid;
} utility_arena_mark_t;

/* Initialize zero-malloc fixed-buffer arena (aligns buf up to UTILITY_DEFAULT_ALIGN). */
utility_error_t utility_arena_init_fixed(
    utility_arena_t *arena,
    void *buf,
    size_t cap
);

/* Initialize heap-backed chained-block arena with explicit bomb cap (0 = default). */
utility_error_t utility_arena_init_heap(
    utility_arena_t *arena,
    size_t initial_block_bytes,
    size_t max_bytes_cap
);

/*
 * Allocate `size` bytes with explicit power-of-two `align`.
 * - Rejects align == 0 or non-power-of-two with UTILITY_ERROR_INVALID_INPUT.
 * - Rejects pad + size overflow with UTILITY_ERR_SEC_OVERFLOW.
 * - Explicit size == 0 contract: returns a valid aligned non-NULL cursor.
 */
utility_error_t utility_arena_alloc_align(
    utility_arena_t *arena,
    size_t size,
    size_t align,
    void **out_ptr
);

/* Allocate `size` bytes aligned to UTILITY_DEFAULT_ALIGN. */
utility_error_t utility_arena_alloc(
    utility_arena_t *arena,
    size_t size,
    void **out_ptr
);

/* Overflow-checked zero-initialized allocation of count * elem_size bytes. */
utility_error_t utility_arena_calloc(
    utility_arena_t *arena,
    size_t count,
    size_t elem_size,
    void **out_ptr
);

/*
 * Copy `src` into the arena with a trailing NUL terminator while preserving
 * out_slice->len == src.len. Safe for empty slices and embedded NUL bytes.
 */
utility_error_t utility_arena_dup_slice(
    utility_arena_t *arena,
    utility_slice_t src,
    utility_slice_t *out_slice
);

/* Capture a rewind bookmark for the arena's current position. */
utility_arena_mark_t utility_arena_mark(const utility_arena_t *arena);

/*
 * Rewind arena to a previously captured mark.
 * Frees any trailing heap blocks allocated after `mark` and keeps used/cap exact.
 * Rejects foreign or stale marks with UTILITY_ERROR_INVALID_INPUT.
 */
utility_error_t utility_arena_reset_to(
    utility_arena_t *arena,
    utility_arena_mark_t mark
);

/* Reset arena to empty (invalidates prior marks; keeps first block in heap mode). */
void utility_arena_reset(utility_arena_t *arena);

/* Free all heap blocks owned by arena and scrub struct state. */
void utility_arena_destroy(utility_arena_t *arena);

/* Arena accounting queries. */
size_t utility_arena_used_bytes(const utility_arena_t *arena);
size_t utility_arena_capacity_bytes(const utility_arena_t *arena);
size_t utility_arena_total_allocated_bytes(const utility_arena_t *arena);
size_t utility_arena_max_bytes(const utility_arena_t *arena);

/* ============================================================================
 * Monotonic Slice String Interner (Decoupled from Scratch Arenas)
 * ============================================================================ */

typedef utility_u32_t utility_sym_id_t;

#define UTILITY_SYM_INVALID ((utility_sym_id_t)0U)

/*
 * Monotonic slice-native interner.
 *
 * Lifetime contract:
 *   - Owns a private monotonic `sym_arena` that is NEVER rewound until
 *     `utility_intern_destroy()`.
 *   - Returned `utility_slice_t` values point directly into `sym_arena` and
 *     remain stable across all subsequent `utility_intern_put()` calls and
 *     internal hash/dense table resizes.
 *   - `utility_sym_id_t` values are deterministic 1-based IDs (0 = invalid).
 *   - `{NULL, 0}` and `{"", 0}` deduplicate to a single canonical non-zero ID.
 */
typedef struct {
    utility_arena_t   sym_arena;
    utility_sym_id_t *buckets;
    size_t            bucket_cap;
    utility_slice_t  *entries;
    size_t            entry_cap;
    size_t            count;
    utility_sym_id_t  empty_id;
} utility_intern_t;

/* Initialize interner with optional initial bucket capacity and sym_arena cap (0 = defaults). */
utility_error_t utility_intern_init(
    utility_intern_t *intern,
    size_t initial_buckets,
    size_t max_arena_bytes
);

/* Release all memory owned by the interner and scrub state. */
void utility_intern_destroy(utility_intern_t *intern);

/*
 * Intern `s` (exact byte length, NUL-safe, trailing '\0' stored in sym_arena).
 * Grows hash and dense tables atomically BEFORE copying into sym_arena.
 * Writes stable ID to *out_id (if non-NULL) and stable slice by value to
 * *out_slice (if non-NULL).
 */
utility_error_t utility_intern_put(
    utility_intern_t *intern,
    utility_slice_t s,
    utility_sym_id_t *out_id,
    utility_slice_t *out_slice
);

/* Lookup without inserting: returns 1 if present, else 0. */
int utility_intern_find(
    const utility_intern_t *intern,
    utility_slice_t s,
    utility_sym_id_t *out_id,
    utility_slice_t *out_slice
);

/* Resolve a 1-based symbol ID back to its stable utility_slice_t value. */
utility_error_t utility_intern_get_by_id(
    const utility_intern_t *intern,
    utility_sym_id_t id,
    utility_slice_t *out_slice
);

/* Number of distinct symbols currently interned. */
size_t utility_intern_count(const utility_intern_t *intern);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_ARENA_H */
