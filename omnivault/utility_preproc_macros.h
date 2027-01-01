/******************************************************************************
- Filename:    utility_preproc_macros.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room ANSI C89 Macro Table & Prosser Hide-Set
               (Blue-Painting) Expansion Engine (# stringification, ## pasting,
               function-like & object-like macros, hard depth/budget caps).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_PREPROC_MACROS_H
#define ARCH_UTILS_UTILITY_PREPROC_MACROS_H

#include "utility_preproc_scanner.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CCC_PP_MAX_MACRO_DEPTH      ((utility_u32_t)256U)
#define CCC_PP_DEFAULT_TOKEN_BUDGET ((size_t)4000000U)

typedef struct {
    utility_sym_id_t  name_id;
    int               is_func_like;
    int               is_predefined;
    utility_sym_id_t *params;
    size_t            param_count;
    ccc_pp_tok_t     *body;
    size_t            body_count;
    utility_sym_id_t  def_file_id;
    utility_u32_t     def_line;
    utility_u32_t     def_col;
} ccc_pp_macro_t;

typedef struct {
    utility_arena_t     *arena;
    utility_intern_t    *intern;
    utility_diag_bag_t  *diag;
    ccc_pp_macro_t     **slots;
    size_t               slot_cap;
    size_t               count;

    /* Interned predefined macro IDs */
    utility_sym_id_t     id_file;
    utility_sym_id_t     id_line;
    utility_sym_id_t     id_date;
    utility_sym_id_t     id_time;
    utility_sym_id_t     id_stdc;
    utility_sym_id_t     id_defined;

    /* Deterministic __DATE__ / __TIME__ strings */
    char                 date_str[16];
    char                 time_str[16];

    /* Runtime safety settings */
    utility_u32_t        pp_flags;
    utility_u32_t        max_macro_depth;
    size_t               max_token_budget;
    size_t               emitted_tokens;
} ccc_pp_macro_table_t;

/* Hide-set operations (arena-allocated, immutable) */
int ccc_pp_hs_contains(const ccc_pp_hideset_node_t *hs, utility_sym_id_t id);
ccc_pp_hideset_node_t *ccc_pp_hs_add(utility_arena_t *arena,
                                     ccc_pp_hideset_node_t *hs,
                                     utility_sym_id_t id);
ccc_pp_hideset_node_t *ccc_pp_hs_union(utility_arena_t *arena,
                                       ccc_pp_hideset_node_t *a,
                                       ccc_pp_hideset_node_t *b);
ccc_pp_hideset_node_t *ccc_pp_hs_intersect(utility_arena_t *arena,
                                           ccc_pp_hideset_node_t *a,
                                           ccc_pp_hideset_node_t *b);

/* Macro table lifecycle */
utility_error_t ccc_pp_macros_init(
    ccc_pp_macro_table_t *mt,
    utility_arena_t *arena,
    utility_intern_t *intern,
    utility_diag_bag_t *diag,
    utility_u32_t pp_flags,
    const char *date_override,
    const char *time_override
);
void ccc_pp_macros_destroy(ccc_pp_macro_table_t *mt);

/* Query, define, and undefine */
int ccc_pp_macros_is_protected(const ccc_pp_macro_table_t *mt, utility_sym_id_t id);
const ccc_pp_macro_t *ccc_pp_macros_find(const ccc_pp_macro_table_t *mt, utility_sym_id_t id);
utility_error_t ccc_pp_macros_define(ccc_pp_macro_table_t *mt, const ccc_pp_macro_t *macro);
utility_error_t ccc_pp_macros_undef(
    ccc_pp_macro_table_t *mt,
    utility_sym_id_t name_id,
    utility_sym_id_t file_id,
    utility_u32_t line,
    utility_u32_t col
);

/*
 * Expand all macros across `in_tokens` (length `in_count`) using Prosser
 * hide-set blue-painting, appending expanded tokens into `out_tokens`.
 * - `cur_file_id` and `cur_line_override` (if > 0) drive __FILE__ / __LINE__.
 * - If `in_if_expr` is non-zero, preserves `defined` handling safety checks.
 */
utility_error_t ccc_pp_macros_expand_stream(
    ccc_pp_macro_table_t *mt,
    const ccc_pp_tok_t *in_tokens,
    size_t in_count,
    utility_sym_id_t cur_file_id,
    utility_u32_t cur_line_override,
    int in_if_expr,
    ccc_pp_tokvec_t *out_tokens
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_PREPROC_MACROS_H */
