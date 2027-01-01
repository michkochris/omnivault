/******************************************************************************
- Filename:    luaz_cdef_bridge.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Built-In `ffi` Table Bridge (`ffi.cdef`, `ffi.sizeof`,
               `ffi.offsetof`, `ffi.enum`, `ffi.new`, `ffi.get`, `ffi.set`,
               `ffi.bytes`, `ffi.set_bytes`) for `luaz` over Layer 0
               `utility_cdef_ffi`. Pure ANSI C89, zero libdl, zero libffi.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef LUAZ_CDEF_BRIDGE_H
#define LUAZ_CDEF_BRIDGE_H

#include "luaz_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LUAZ_CDEF_BOX_TAG ((utility_u64_t)0x4C5A434445463031UL)

luaz_status_t          luaz_register_cdef_lib(luaz_state_t *L);
utility_cdef_registry_t *luaz_get_state_cdef_reg(luaz_state_t *L);

#ifdef __cplusplus
}
#endif

#endif /* LUAZ_CDEF_BRIDGE_H */
