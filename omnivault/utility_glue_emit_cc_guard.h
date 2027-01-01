/******************************************************************************
- Filename:    utility_glue_emit_cc_guard.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 C++20 `extern "C" noexcept` Exception-Trapping Shim &
               LP64 `static_assert` ABI Guard Header Emitter for `ccc_glue`.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_GLUE_EMIT_CC_GUARD_H
#define ARCH_UTILS_UTILITY_GLUE_EMIT_CC_GUARD_H

#include <stdio.h>
#include "utility_glue_spec_parser.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Emit C++20 extern "C" noexcept exception-trapping shims (.cc) */
utility_error_t utility_glue_emit_cc_shims(
    const utility_glue_ir_t *ir,
    FILE *out
);

/* Emit C89/C++20 shared extern "C" shim declarations + static_assert LP64 locks (.h) */
utility_error_t utility_glue_emit_cc_guard_header(
    const utility_glue_ir_t *ir,
    FILE *out
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_GLUE_EMIT_CC_GUARD_H */
