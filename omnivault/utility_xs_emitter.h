/******************************************************************************
- Filename:    utility_xs_emitter.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room Strict ANSI C89 Tier 3 XS Code Emitter &
               `ccc_xs` Translation Driver (`perlz_xs_interface.h` target).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_XS_EMITTER_H
#define ARCH_UTILS_UTILITY_XS_EMITTER_H

#include <stdio.h>
#include "utility_xs_parser.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *typemap_path;       /* Optional declarative .typemap file */
    const char *static_symbol;      /* Optional override for perlz_xs_module_desc_v1 */
    const char *include_dirs[16];
    size_t      include_dir_count;
    const char *sys_dirs[16];
    size_t      sys_dir_count;
    int         emit_line_directives; /* Default 1 */
} ccc_xs_emit_cfg_t;

ccc_xs_emit_cfg_t ccc_xs_emit_cfg_default(void);

/* Emit strict ANSI C89 Tier 3 binding source for a parsed ccc_xs_unit_t */
utility_error_t ccc_xs_emit_c89(
    const ccc_xs_unit_t *u,
    const ccc_xs_emit_cfg_t *cfg,
    FILE *out
);

/* High-level memory-to-stream translation helper */
utility_error_t ccc_xs_translate_mem(
    const char *src,
    size_t src_len,
    const char *filename,
    const ccc_xs_emit_cfg_t *cfg,
    FILE *out,
    utility_diag_bag_t *optional_err_copy
);

/* High-level file-to-file translation helper */
utility_error_t ccc_xs_translate_file(
    const char *in_path,
    const char *out_path,
    const ccc_xs_emit_cfg_t *cfg
);

/* Standalone CLI entrypoint for upgraded `ccc_xs` */
int ccc_xs_v2_cmd_main(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_XS_EMITTER_H */
