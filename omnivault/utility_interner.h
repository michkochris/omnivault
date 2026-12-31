/******************************************************************************
- Filename:    utility_interner.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Gen 2b String Interner Convenience & Keyword-Seeding
               Extensions atop utility_arena.h's monotonic utility_intern_t
               (Pure ANSI C89, Zero Direct Heap, Zero I/O, Zero <ctype.h>).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_INTERN_H
#define ARCH_UTILS_UTILITY_INTERN_H

#include "utility_arena.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * All core interner types & lifecycle functions live in utility_arena.h:
 *   - utility_sym_id_t (1-based ID, UTILITY_SYM_INVALID == 0U)
 *   - utility_intern_t
 *   - utility_intern_init(), utility_intern_destroy()
 *   - utility_intern_put(), utility_intern_find()
 *   - utility_intern_get_by_id(), utility_intern_count()
 *
 * This header adds language-neutral compiler helpers (C-string interning,
 * explicit entry-cap enforcement, and keyword table seeding) with zero
 * duplication or symbol collision.
 */

/* Intern a byte slice and return its 1-based utility_sym_id_t. */
utility_error_t utility_intern_slice(
    utility_intern_t *intern,
    utility_slice_t s,
    utility_sym_id_t *out_id
);

/* Intern a NUL-terminated C string and return its 1-based utility_sym_id_t. */
utility_error_t utility_intern_cstr(
    utility_intern_t *intern,
    const char *cstr,
    utility_sym_id_t *out_id
);

/*
 * Intern `s` while enforcing an explicit `max_entries` cap (0 = unlimited).
 * If `s` is already interned, returns its existing ID even at capacity.
 * If `s` is new and count >= max_entries, fails closed with
 * UTILITY_ERROR_SIZE_LIMIT.
 */
utility_error_t utility_intern_put_capped(
    utility_intern_t *intern,
    utility_slice_t s,
    size_t max_entries,
    utility_sym_id_t *out_id,
    utility_slice_t *out_slice
);

/* Read-only lookup for a NUL-terminated C string (returns 1 if found, 0 else). */
int utility_intern_find_cstr(
    const utility_intern_t *intern,
    const char *cstr,
    utility_sym_id_t *out_id
);

/* Resolve a 1-based symbol ID to its stable utility_slice_t (NUL-terminated). */
utility_error_t utility_intern_get(
    const utility_intern_t *intern,
    utility_sym_id_t id,
    utility_slice_t *out_slice
);

/*
 * Resolve a 1-based symbol ID directly to its stable NUL-terminated C string
 * stored inside sym_arena. Returns NULL if intern is NULL or id is invalid.
 */
const char *utility_intern_cstr_by_id(
    const utility_intern_t *intern,
    utility_sym_id_t id
);

/*
 * Pre-seed an array of `count` NUL-terminated keywords/words into `intern`.
 * If `out_ids` is non-NULL, writes each word's 1-based ID to `out_ids[i]`.
 * Fails closed if any word pointer is NULL.
 */
utility_error_t utility_intern_seed_table(
    utility_intern_t *intern,
    const char *const *words,
    size_t count,
    utility_sym_id_t *out_ids
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_INTERN_H */
