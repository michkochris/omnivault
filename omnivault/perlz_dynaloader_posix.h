/******************************************************************************
- Filename:    perlz_dynaloader_posix.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Stage-2 ONLY POSIX DynaLoader (`dlopen(RTLD_NOW | RTLD_LOCAL)`).
               NEVER compiled or linked into libarchutils, libperlz, miniperl,
               perlz-static-xs, or omnivault.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef PERLZ_DYNALOADER_POSIX_H
#define PERLZ_DYNALOADER_POSIX_H

#include "perlz_internal.h"

/* Built-in Stage-2 DynaLoader XS module descriptor */
extern const perlz_xs_module_desc_t perlz_xs_mod_DynaLoader_desc_v1;

/* Program-level loader (for pre-loading .so modules before multi-threaded runs).
 * Automatically runs fini_fn + dlclose() in reverse order on perlz_prog_destroy(). */
utility_i32_t perlz_dynaloader_load_into_prog(perlz_prog_t *prog, const char *so_path);

#endif /* PERLZ_DYNALOADER_POSIX_H */
