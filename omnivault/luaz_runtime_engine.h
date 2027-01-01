/******************************************************************************
- Filename:    luaz_runtime_engine.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Register VM Execution Engine & Virtual-Stack C89 API Header for
               Clean-Room `luaz` Micro-Lua Runtime.
               Pure ANSI C89, zero setjmp/longjmp, zero external libs.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef LUAZ_RUNTIME_ENGINE_H
#define LUAZ_RUNTIME_ENGINE_H

#include "luaz_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

luaz_status_t luaz_vm_get_index(luaz_state_t *L, const luaz_val_t *tbl_v,
                                const luaz_val_t *key_v, luaz_val_t *out_v);
luaz_status_t luaz_vm_set_index(luaz_state_t *L, const luaz_val_t *tbl_v,
                                const luaz_val_t *key_v, const luaz_val_t *val_v);

#ifdef __cplusplus
}
#endif

#endif /* LUAZ_RUNTIME_ENGINE_H */
