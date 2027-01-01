/******************************************************************************
- Filename:    utility_interner.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Gen 2b String Interner Extensions (Pure ANSI C89,
               Zero Direct Heap, Zero I/O, Zero <ctype.h>, Zero getenv).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_interner.h"

utility_error_t utility_intern_slice(
    utility_intern_t *intern,
    utility_slice_t s,
    utility_sym_id_t *out_id
)
{
    if (intern == NULL || out_id == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    return utility_intern_put(intern, s, out_id, NULL);
}

utility_error_t utility_intern_cstr(
    utility_intern_t *intern,
    const char *cstr,
    utility_sym_id_t *out_id
)
{
    utility_slice_t s;

    if (intern == NULL || cstr == NULL || out_id == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    s = utility_slice_from_cstr(cstr);
    return utility_intern_put(intern, s, out_id, NULL);
}

utility_error_t utility_intern_put_capped(
    utility_intern_t *intern,
    utility_slice_t s,
    size_t max_entries,
    utility_sym_id_t *out_id,
    utility_slice_t *out_slice
)
{
    if (intern == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (!utility_slice_is_valid(s)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (utility_intern_find(intern, s, out_id, out_slice)) {
        return UTILITY_SUCCESS;
    }
    if (max_entries > 0U && utility_intern_count(intern) >= max_entries) {
        if (out_id != NULL) {
            *out_id = UTILITY_SYM_INVALID;
        }
        if (out_slice != NULL) {
            *out_slice = utility_slice_empty();
        }
        return UTILITY_ERROR_SIZE_LIMIT;
    }
    return utility_intern_put(intern, s, out_id, out_slice);
}

int utility_intern_find_cstr(
    const utility_intern_t *intern,
    const char *cstr,
    utility_sym_id_t *out_id
)
{
    utility_slice_t s;

    if (intern == NULL || cstr == NULL) {
        if (out_id != NULL) {
            *out_id = UTILITY_SYM_INVALID;
        }
        return 0;
    }
    s = utility_slice_from_cstr(cstr);
    return utility_intern_find(intern, s, out_id, NULL);
}

utility_error_t utility_intern_get(
    const utility_intern_t *intern,
    utility_sym_id_t id,
    utility_slice_t *out_slice
)
{
    return utility_intern_get_by_id(intern, id, out_slice);
}

const char *utility_intern_cstr_by_id(
    const utility_intern_t *intern,
    utility_sym_id_t id
)
{
    utility_slice_t s;

    if (intern == NULL || id == UTILITY_SYM_INVALID) {
        return NULL;
    }
    if (utility_intern_get_by_id(intern, id, &s) != UTILITY_SUCCESS) {
        return NULL;
    }
    return s.data;
}

utility_error_t utility_intern_seed_table(
    utility_intern_t *intern,
    const char *const *words,
    size_t count,
    utility_sym_id_t *out_ids
)
{
    size_t i;

    if (intern == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (count > 0U && words == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    for (i = 0U; i < count; i++) {
        utility_sym_id_t id = UTILITY_SYM_INVALID;
        utility_error_t rc;
        if (words[i] == NULL) {
            return UTILITY_ERROR_NULL_POINTER;
        }
        rc = utility_intern_cstr(intern, words[i], &id);
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
        if (out_ids != NULL) {
            out_ids[i] = id;
        }
    }
    return UTILITY_SUCCESS;
}
