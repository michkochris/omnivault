/******************************************************************************
- Filename:    utility_symbol_table.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Gen 2b Arena-Backed Lexically Scoped Symbol Table
               with Namespace Separation, Shadowing, and O(k) Scope Pop
               (Pure ANSI C89, Zero Direct Heap, Zero I/O, Zero <ctype.h>).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_SYMTAB_H
#define ARCH_UTILS_UTILITY_SYMTAB_H

#include "utility_arena.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Standard C89 / shell / scripting namespace tags (utility_u16_t) */
#define UTILITY_SYM_NS_ORDINARY ((utility_u16_t)0U) /* vars, fns, typedefs, enums */
#define UTILITY_SYM_NS_TAG      ((utility_u16_t)1U) /* struct / union / enum tags */
#define UTILITY_SYM_NS_LABEL    ((utility_u16_t)2U) /* goto / block labels */
#define UTILITY_SYM_NS_MACRO    ((utility_u16_t)3U) /* preprocessor / m4 macros */

/* Default and hard-cap bounds */
#define UTILITY_SYMTAB_DEFAULT_MAX_DEPTH   ((utility_u32_t)128U)
#define UTILITY_SYMTAB_HARD_MAX_DEPTH      ((utility_u32_t)1024U)
#define UTILITY_SYMTAB_DEFAULT_MAX_SYMBOLS ((utility_u32_t)16384U)
#define UTILITY_SYMTAB_HARD_MAX_SYMBOLS    ((utility_u32_t)262144U)

/*
 * Fixed-layout C89 POD symbol table entry (ABI-locked in omnivault_guard.h).
 * Zero hidden padding on both ILP32 (44B) and LP64 (48B).
 */
typedef struct {
    utility_sym_id_t sym_id;       /* 1-based interned ID (0 = invalid) */
    utility_u16_t    ns;           /* namespace tag (UTILITY_SYM_NS_*) */
    utility_u16_t    kind;         /* consumer-defined kind (typedef/var/fn) */
    utility_u32_t    scope_depth;  /* lexical depth (0 = file/global, stamped on define) */
    utility_u32_t    flags;        /* consumer bitmask (const/static/extern) */
    utility_u32_t    type_id;      /* opaque consumer type handle */
    utility_u32_t    line;         /* 1-based declaration line */
    utility_u32_t    col;          /* 1-based declaration column */
    utility_u32_t    reserved;     /* explicit zero padding */
    utility_u64_t    aux_u64;      /* consumer value/offset/slot payload */
    void            *user_ptr;     /* opaque AST/IR node pointer */
} utility_sym_entry_t;

/* Internal pool node (arena-allocated, never exposed across ABI). */
typedef struct {
    utility_sym_entry_t entry;
    utility_u32_t       hash_next;
    utility_u32_t       scope_next;
    utility_u32_t       bucket_idx;
    utility_u32_t       reserved;
} utility_symtab_node_t;

/*
 * Arena-backed lexically scoped symbol table.
 * Lifetime: all internal arrays live in `arena`; teardown is O(1) when
 * the caller rewinds or destroys `arena`. Zero direct malloc/free.
 */
typedef struct {
    utility_arena_t       *arena;
    utility_symtab_node_t *nodes;
    utility_u32_t         *buckets;
    utility_u32_t         *scope_heads;
    utility_u32_t          bucket_cap;
    utility_u32_t          max_depth;
    utility_u32_t          max_symbols;
    utility_u32_t          node_count;
    utility_u32_t          active_count;
    utility_u32_t          depth;
} utility_symtab_t;

/*
 * Initialize scoped symbol table backed by `arena`.
 * Pass 0 for `max_depth` or `max_symbols` to use safe defaults.
 * Fails closed if bounds exceed hard caps or arena lacks space.
 */
utility_error_t utility_symtab_init(
    utility_symtab_t *st,
    utility_arena_t *arena,
    utility_u32_t max_depth,
    utility_u32_t max_symbols
);

/* Enter a nested lexical scope (fails closed with UTILITY_ERROR_BUFFER_OVERFLOW at max_depth). */
utility_error_t utility_symtab_push_scope(utility_symtab_t *st);

/* Exit current lexical scope and restore all shadowed outer bindings in O(k). */
utility_error_t utility_symtab_pop_scope(utility_symtab_t *st);

/*
 * Define a symbol in the current lexical scope.
 * - Rejects UTILITY_SYM_INVALID with UTILITY_ERROR_INVALID_INPUT.
 * - Rejects duplicate (sym_id, ns) in the SAME scope with UTILITY_ERROR_INVALID_INPUT.
 * - Allows shadowing an outer scope's (sym_id, ns) cleanly.
 * - Stamps entry.scope_depth = st->depth on the stored copy.
 * - Fails closed with UTILITY_ERROR_SIZE_LIMIT when node_count == max_symbols.
 */
utility_error_t utility_symtab_define(
    utility_symtab_t *st,
    const utility_sym_entry_t *entry
);

/* Lookup innermost active binding for (sym_id, ns). Returns 1 if found, 0 else. */
int utility_symtab_lookup(
    const utility_symtab_t *st,
    utility_sym_id_t sym_id,
    utility_u16_t ns,
    utility_sym_entry_t *out_entry
);

/* Lookup binding ONLY in the current lexical scope. Returns 1 if found, 0 else. */
int utility_symtab_lookup_current(
    const utility_symtab_t *st,
    utility_sym_id_t sym_id,
    utility_u16_t ns,
    utility_sym_entry_t *out_entry
);

/* Current lexical scope depth (0 = file/global). */
utility_u32_t utility_symtab_depth(const utility_symtab_t *st);

/* Number of currently active (non-popped) bindings across all open scopes. */
utility_u32_t utility_symtab_active_count(const utility_symtab_t *st);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_SYMTAB_H */
