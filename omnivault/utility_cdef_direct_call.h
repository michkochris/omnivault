/******************************************************************************
- Filename:    utility_cdef_direct_call.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: STAGE-2 ONLY Clean-Room Pure-C89 Direct Call Engine (`ffi.C.*` /
               `ffi.load` / `ffi.call`) over POSIX `dlopen(RTLD_NOW|RTLD_LOCAL)`
               and `dlsym`.
               - ZERO libffi, ZERO inline assembly, ZERO libstdc++.
               - Pedantic C89-clean `memcpy(&fn_ptr, &raw_sym, sizeof(fn_ptr))`.
               - Compact exact typed dispatch switch (0-6 args, zero width punning).
               - NEVER linked into libarchutils, libperlz, libluaz, miniperl,
                 luaz, ccc, ccc_glue, or omnivault.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_CDEF_DIRECT_CALL_H
#define ARCH_UTILS_UTILITY_CDEF_DIRECT_CALL_H

#include "utility_cdef_ffi.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UTILITY_CDEF_DIRECT_MAX_ARGS 6U

utility_glue_status_t utility_cdef_dl_open(
    const char *so_path,
    void **out_handle,
    char *err_buf,
    size_t err_cap
);

void utility_cdef_dl_close(void *handle);

utility_glue_status_t utility_cdef_dl_sym(
    void *handle,
    const char *sym_name,
    void **out_sym,
    char *err_buf,
    size_t err_cap
);

utility_glue_status_t utility_cdef_direct_call(
    const utility_cdef_func_t *fn,
    void *raw_sym,
    const utility_cdef_val_t *args,
    utility_u32_t argc,
    utility_cdef_val_t *out_ret,
    char *err_buf,
    size_t err_cap
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_CDEF_DIRECT_CALL_H */
