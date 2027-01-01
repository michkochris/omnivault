/******************************************************************************
- Filename:    utility_glue_bridge.h
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Layer 0 Cross-VM Transfer Bridge (`perlz` <-> `luaz`):
               - Zero mutable global state (explicit `utility_bridge_table_t *`)
               - Transfers binary-safe `utility_slice_t` (embedded '\0' intact)
                 and 64-bit type-tagged opaque handles between VMs without copy
                 or ABI drift.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_GLUE_BRIDGE_H
#define ARCH_UTILS_UTILITY_GLUE_BRIDGE_H

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_slice.h"
#include "utility_glue_interface.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UTILITY_BRIDGE_ABI_VERSION ((utility_u32_t)1U)
#define UTILITY_BRIDGE_MAX_SLOTS   64U

#define UTILITY_BRIDGE_KIND_EMPTY  ((utility_u32_t)0U)
#define UTILITY_BRIDGE_KIND_SLICE  ((utility_u32_t)1U)
#define UTILITY_BRIDGE_KIND_OPAQUE ((utility_u32_t)2U)

/* Fixed-width cross-VM transfer slot (LP64 ABI locked: 48 bytes) */
typedef struct utility_bridge_slot_s {
    utility_u32_t   kind;       /* UTILITY_BRIDGE_KIND_* */
    utility_u32_t   flags;      /* reserved / ownership flags */
    utility_u64_t   opaque_tag; /* 64-bit type tag for OPAQUE */
    void           *opaque_ptr; /* borrowed or transferred handle */
    utility_slice_t slice;      /* binary-safe { const char *data; size_t len; } */
    utility_u64_t   name_hash;  /* FNV-1a 64-bit key hash */
} utility_bridge_slot_t;

typedef struct utility_bridge_table_s {
    utility_u32_t         abi_version;
    utility_u32_t         slot_count;
    utility_bridge_slot_t slots[UTILITY_BRIDGE_MAX_SLOTS];
    char                  names[UTILITY_BRIDGE_MAX_SLOTS][64];
} utility_bridge_table_t;

void utility_bridge_init(utility_bridge_table_t *tbl);
void utility_bridge_clear(utility_bridge_table_t *tbl);

utility_i32_t utility_bridge_put_slice(
    utility_bridge_table_t *tbl,
    const char *key,
    utility_slice_t slice
);

utility_i32_t utility_bridge_get_slice(
    const utility_bridge_table_t *tbl,
    const char *key,
    utility_slice_t *out_slice
);

utility_i32_t utility_bridge_put_opaque(
    utility_bridge_table_t *tbl,
    const char *key,
    utility_u64_t type_tag,
    void *ptr
);

utility_i32_t utility_bridge_get_opaque(
    const utility_bridge_table_t *tbl,
    const char *key,
    utility_u64_t expected_tag,
    void **out_ptr
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_GLUE_BRIDGE_H */
