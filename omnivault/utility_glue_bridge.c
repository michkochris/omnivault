/******************************************************************************
- Filename:    utility_glue_bridge.c
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Layer 0 Cross-VM Transfer Bridge (`perlz` <-> `luaz`):
               Zero mutable global state, FNV-1a keyed slot table transferring
               binary-safe `utility_slice_t` (embedded '\0' intact) and 64-bit
               type-tagged opaque pointers between VMs without copy or ABI drift.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_glue_bridge.h"
#include <string.h>

static utility_u64_t bridge_fnv1a(const char *s) {
    utility_u64_t h = 14695981039346656037UL;
    if (!s) return 0UL;
    while (*s) {
        h ^= (utility_u64_t)(unsigned char)(*s);
        h *= 1099511628211UL;
        s++;
    }
    return h;
}

void utility_bridge_init(utility_bridge_table_t *tbl) {
    if (!tbl) return;
    memset(tbl, 0, sizeof(*tbl));
    tbl->abi_version = UTILITY_BRIDGE_ABI_VERSION;
}

void utility_bridge_clear(utility_bridge_table_t *tbl) {
    utility_bridge_init(tbl);
}

static int bridge_find_slot(const utility_bridge_table_t *tbl, const char *key, utility_u64_t h) {
    utility_u32_t i;
    if (!tbl || !key) return -1;
    for (i = 0U; i < tbl->slot_count; i++) {
        if (tbl->slots[i].name_hash == h && strcmp(tbl->names[i], key) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static int bridge_alloc_or_find_slot(utility_bridge_table_t *tbl, const char *key, utility_u64_t h) {
    int idx = bridge_find_slot(tbl, key, h);
    if (idx >= 0) return idx;
    if (tbl->slot_count >= UTILITY_BRIDGE_MAX_SLOTS) return -1;
    idx = (int)tbl->slot_count++;
    memset(&tbl->slots[idx], 0, sizeof(tbl->slots[idx]));
    utility_defensive_secure_strcpy(tbl->names[idx], sizeof(tbl->names[idx]), key);
    tbl->slots[idx].name_hash = h;
    return idx;
}

utility_i32_t utility_bridge_put_slice(utility_bridge_table_t *tbl, const char *key, utility_slice_t slice) {
    utility_u64_t h;
    int idx;
    if (!tbl || !key || key[0] == '\0') return UTILITY_GLUE_ERR_TYPE;
    h = bridge_fnv1a(key);
    idx = bridge_alloc_or_find_slot(tbl, key, h);
    if (idx < 0) return UTILITY_GLUE_ERR_OOM;
    tbl->slots[idx].kind = UTILITY_BRIDGE_KIND_SLICE;
    tbl->slots[idx].opaque_tag = 0UL;
    tbl->slots[idx].opaque_ptr = NULL;
    tbl->slots[idx].slice = slice;
    return UTILITY_GLUE_OK;
}

utility_i32_t utility_bridge_get_slice(const utility_bridge_table_t *tbl, const char *key, utility_slice_t *out_slice) {
    utility_u64_t h;
    int idx;
    if (!tbl || !key || !out_slice) return UTILITY_GLUE_ERR_TYPE;
    h = bridge_fnv1a(key);
    idx = bridge_find_slot(tbl, key, h);
    if (idx < 0) return UTILITY_GLUE_ERR_NOT_FOUND;
    if (tbl->slots[idx].kind != UTILITY_BRIDGE_KIND_SLICE) return UTILITY_GLUE_ERR_TYPE;
    *out_slice = tbl->slots[idx].slice;
    return UTILITY_GLUE_OK;
}

utility_i32_t utility_bridge_put_opaque(utility_bridge_table_t *tbl, const char *key,
                                        utility_u64_t type_tag, void *ptr) {
    utility_u64_t h;
    int idx;
    if (!tbl || !key || key[0] == '\0' || type_tag == 0UL) return UTILITY_GLUE_ERR_OPAQUE;
    h = bridge_fnv1a(key);
    idx = bridge_alloc_or_find_slot(tbl, key, h);
    if (idx < 0) return UTILITY_GLUE_ERR_OOM;
    tbl->slots[idx].kind = UTILITY_BRIDGE_KIND_OPAQUE;
    tbl->slots[idx].opaque_tag = type_tag;
    tbl->slots[idx].opaque_ptr = ptr;
    tbl->slots[idx].slice.data = NULL;
    tbl->slots[idx].slice.len = 0U;
    return UTILITY_GLUE_OK;
}

utility_i32_t utility_bridge_get_opaque(const utility_bridge_table_t *tbl, const char *key,
                                        utility_u64_t expected_tag, void **out_ptr) {
    utility_u64_t h;
    int idx;
    if (!tbl || !key || !out_ptr) return UTILITY_GLUE_ERR_TYPE;
    h = bridge_fnv1a(key);
    idx = bridge_find_slot(tbl, key, h);
    if (idx < 0) return UTILITY_GLUE_ERR_NOT_FOUND;
    if (tbl->slots[idx].kind != UTILITY_BRIDGE_KIND_OPAQUE) return UTILITY_GLUE_ERR_TYPE;
    if (tbl->slots[idx].opaque_tag != expected_tag) return UTILITY_GLUE_ERR_OPAQUE;
    *out_ptr = tbl->slots[idx].opaque_ptr;
    return UTILITY_GLUE_OK;
}
