/******************************************************************************
- Filename:    luaz_module_loader.h
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Clean-Room `require()` & `package.loaded` Module Loader for
               `luaz`.
               - ZERO getenv() inside libluaz (search paths configured via
                 explicit C89 API `luaz_state_add_search_path`, NEVER implicit
                 current working directory `.`).
               - Supports Stage-2 `package.cpath` `.so` hook when registered
                 by `luaz-dynamic`.
               Pure ANSI C89, zero external libs, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef LUAZ_MODULE_LOADER_H
#define LUAZ_MODULE_LOADER_H

#include "luaz_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

luaz_status_t luaz_register_module_lib(luaz_state_t *L);

#ifdef __cplusplus
}
#endif

#endif /* LUAZ_MODULE_LOADER_H */
