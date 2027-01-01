/******************************************************************************
- Filename:    utility_symbol_table.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Gen 2b Arena-Backed Lexically Scoped Symbol Table
               (Pure ANSI C89, Zero Direct Heap, Zero I/O, Zero <ctype.h>).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_symbol_table.h"
#include "utility_security.h"
#include <string.h>

#define SYMTAB_NONE ((utility_u32_t)0xFFFFFFFFUL)

static utility_u32_t symtab_hash_key(utility_sym_id_t sym_id, utility_u16_t ns)
{
    utility_u32_t h = ((utility_u32_t)sym_id * 2654435761UL) ^
                      (((utility_u32_t)ns + 1U) * 2246822519UL);
    h ^= (h >> 16);
    h *= 0x7FEB352DUL;
    h ^= (h >> 15);
    return h;
}

static utility_u32_t symtab_next_pow2(utility_u32_t v)
{
    utility_u32_t p = 16U;
    while (p < v && p < 0x40000000UL) {
        p <<= 1U;
    }
    return p;
}

utility_error_t utility_symtab_init(
    utility_symtab_t *st,
    utility_arena_t *arena,
    utility_u32_t max_depth,
    utility_u32_t max_symbols
)
{
    utility_u32_t bcap;
    utility_u32_t i;
    void *raw_nodes = NULL;
    void *raw_buckets = NULL;
    void *raw_scopes = NULL;
    utility_error_t rc;

    if (st == NULL || arena == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }

    memset(st, 0, sizeof(*st));

    if (max_depth == 0U) {
        max_depth = UTILITY_SYMTAB_DEFAULT_MAX_DEPTH;
    }
    if (max_symbols == 0U) {
        max_symbols = UTILITY_SYMTAB_DEFAULT_MAX_SYMBOLS;
    }
    if (max_depth > UTILITY_SYMTAB_HARD_MAX_DEPTH ||
        max_symbols > UTILITY_SYMTAB_HARD_MAX_SYMBOLS) {
        return UTILITY_ERROR_SIZE_LIMIT;
    }

    bcap = symtab_next_pow2(max_symbols < 0x20000000UL ? (max_symbols * 2U) : max_symbols);

    rc = utility_arena_calloc(arena, (size_t)max_symbols, sizeof(utility_symtab_node_t), &raw_nodes);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }
    rc = utility_arena_calloc(arena, (size_t)bcap, sizeof(utility_u32_t), &raw_buckets);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }
    rc = utility_arena_calloc(arena, (size_t)(max_depth + 1U), sizeof(utility_u32_t), &raw_scopes);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    st->arena       = arena;
    st->nodes       = (utility_symtab_node_t *)raw_nodes;
    st->buckets     = (utility_u32_t *)raw_buckets;
    st->scope_heads = (utility_u32_t *)raw_scopes;
    st->bucket_cap  = bcap;
    st->max_depth   = max_depth;
    st->max_symbols = max_symbols;
    st->node_count  = 0U;
    st->active_count = 0U;
    st->depth       = 0U;

    for (i = 0U; i < bcap; i++) {
        st->buckets[i] = SYMTAB_NONE;
    }
    for (i = 0U; i <= max_depth; i++) {
        st->scope_heads[i] = SYMTAB_NONE;
    }

    return UTILITY_SUCCESS;
}

utility_error_t utility_symtab_push_scope(utility_symtab_t *st)
{
    if (st == NULL || st->scope_heads == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (st->depth >= st->max_depth) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }
    st->depth++;
    st->scope_heads[st->depth] = SYMTAB_NONE;
    return UTILITY_SUCCESS;
}

utility_error_t utility_symtab_pop_scope(utility_symtab_t *st)
{
    utility_u32_t idx;

    if (st == NULL || st->scope_heads == NULL || st->buckets == NULL || st->nodes == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (st->depth == 0U) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    idx = st->scope_heads[st->depth];
    while (idx != SYMTAB_NONE) {
        utility_symtab_node_t *node = &st->nodes[idx];
        utility_u32_t b = node->bucket_idx;
        /* LIFO undo: node is guaranteed to be head of bucket b. */
        st->buckets[b] = node->hash_next;
        if (st->active_count > 0U) {
            st->active_count--;
        }
        idx = node->scope_next;
    }

    st->scope_heads[st->depth] = SYMTAB_NONE;
    st->depth--;
    return UTILITY_SUCCESS;
}

utility_error_t utility_symtab_define(
    utility_symtab_t *st,
    const utility_sym_entry_t *entry
)
{
    utility_u32_t b;
    utility_u32_t cur;
    utility_u32_t nidx;
    utility_symtab_node_t *node;

    if (st == NULL || entry == NULL || st->nodes == NULL || st->buckets == NULL || st->scope_heads == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (entry->sym_id == UTILITY_SYM_INVALID) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    b = symtab_hash_key(entry->sym_id, entry->ns) & (st->bucket_cap - 1U);

    /* Reject duplicate (sym_id, ns) in the SAME lexical scope. */
    cur = st->buckets[b];
    while (cur != SYMTAB_NONE) {
        const utility_symtab_node_t *existing = &st->nodes[cur];
        if (existing->entry.sym_id == entry->sym_id &&
            existing->entry.ns == entry->ns) {
            if (existing->entry.scope_depth == st->depth) {
                return UTILITY_ERROR_INVALID_INPUT;
            }
            /* Outer scope binding found; shadowing is permitted. */
            break;
        }
        cur = existing->hash_next;
    }

    if (st->node_count >= st->max_symbols) {
        return UTILITY_ERROR_SIZE_LIMIT;
    }

    nidx = st->node_count++;
    node = &st->nodes[nidx];
    node->entry             = *entry;
    node->entry.scope_depth = st->depth;
    node->entry.reserved    = 0U;
    node->bucket_idx        = b;
    node->hash_next         = st->buckets[b];
    node->scope_next        = st->scope_heads[st->depth];
    node->reserved          = 0U;

    st->buckets[b]             = nidx;
    st->scope_heads[st->depth] = nidx;
    st->active_count++;

    return UTILITY_SUCCESS;
}

int utility_symtab_lookup(
    const utility_symtab_t *st,
    utility_sym_id_t sym_id,
    utility_u16_t ns,
    utility_sym_entry_t *out_entry
)
{
    utility_u32_t b;
    utility_u32_t cur;

    if (st == NULL || st->buckets == NULL || st->nodes == NULL || sym_id == UTILITY_SYM_INVALID) {
        return 0;
    }

    b = symtab_hash_key(sym_id, ns) & (st->bucket_cap - 1U);
    cur = st->buckets[b];
    while (cur != SYMTAB_NONE) {
        const utility_symtab_node_t *node = &st->nodes[cur];
        if (node->entry.sym_id == sym_id && node->entry.ns == ns) {
            if (out_entry != NULL) {
                *out_entry = node->entry;
            }
            return 1;
        }
        cur = node->hash_next;
    }
    return 0;
}

int utility_symtab_lookup_current(
    const utility_symtab_t *st,
    utility_sym_id_t sym_id,
    utility_u16_t ns,
    utility_sym_entry_t *out_entry
)
{
    utility_sym_entry_t found;

    if (!utility_symtab_lookup(st, sym_id, ns, &found)) {
        return 0;
    }
    if (found.scope_depth != st->depth) {
        return 0;
    }
    if (out_entry != NULL) {
        *out_entry = found;
    }
    return 1;
}

utility_u32_t utility_symtab_depth(const utility_symtab_t *st)
{
    if (st == NULL) {
        return 0U;
    }
    return st->depth;
}

utility_u32_t utility_symtab_active_count(const utility_symtab_t *st)
{
    if (st == NULL) {
        return 0U;
    }
    return st->active_count;
}
