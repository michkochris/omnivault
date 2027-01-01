/******************************************************************************
- Filename:    luaz_core_libraries.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Clean-Room Standard Libraries (base, string, table, math, bit32)
               for `luaz` Micro-Lua VM. Pure ANSI C89, zero external libs.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef LUAZ_CORE_LIBRARIES_H
#define LUAZ_CORE_LIBRARIES_H

#include "luaz_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

luaz_status_t luaz_register_core_libs(luaz_state_t *L);

#ifdef __cplusplus
}
#endif

#endif /* LUAZ_CORE_LIBRARIES_H */
