/******************************************************************************
- Filename:    luaz_dynaloader_posix.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: STAGE-2 ONLY POSIX Dynamic `.so` Loader (`dl.load_so`) &
               `ffi.load` / `ffi.call` / `ffi.C` Direct-Call Bridge for
               `luaz-dynamic`.
               - Uses `dlopen(path, RTLD_NOW | RTLD_LOCAL)` exclusively.
               - Registers reverse-order `fini_fn` BEFORE `dlclose()` teardown.
               - NEVER linked into Stage-1 `libluaz.{a,so}` or `_install/bin/luaz`.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef LUAZ_DYNALOADER_POSIX_H
#define LUAZ_DYNALOADER_POSIX_H

#include "luaz_stack_interface.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LUAZ_FFI_LIB_TAG ((utility_u64_t)0x4C5A4646494C4942UL)

/* Install Stage-2 `dl.load_so`, `ffi.load`, `ffi.call`, `ffi.C` onto state L. */
luaz_status_t luaz_register_dynamic_libs(luaz_state_t *L);

/* Direct C helper to load a ccc_glue .so module into state L. */
luaz_status_t luaz_load_so_module(luaz_state_t *L, const char *so_path);

#ifdef __cplusplus
}
#endif

#endif /* LUAZ_DYNALOADER_POSIX_H */
