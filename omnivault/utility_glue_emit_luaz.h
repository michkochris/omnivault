/******************************************************************************
- Filename:    utility_glue_emit_luaz.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Unified Glue IR -> Strict ANSI C89 `luaz` Virtual-Stack
               Binding Emitter (targeting `luaz_stack_interface.h`, Stage-1.5
               static via `--static-symbol` & Stage-2 `.so`).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_GLUE_EMIT_LUAZ_H
#define ARCH_UTILS_UTILITY_GLUE_EMIT_LUAZ_H

#include <stdio.h>
#include "utility_glue_spec_parser.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *static_symbol;  /* NULL => Stage-2 luaz_module_desc_v1 */
    const char *cc_guard_hdr;   /* Optional #include for C++20 extern "C" shims */
} utility_glue_luaz_cfg_t;

utility_error_t utility_glue_emit_luaz_c89(
    const utility_glue_ir_t *ir,
    const utility_glue_luaz_cfg_t *cfg,
    FILE *out
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_GLUE_EMIT_LUAZ_H */
