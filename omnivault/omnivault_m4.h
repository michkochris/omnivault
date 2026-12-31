/******************************************************************************
- Filename:    omnivault_m4.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Clean-room POSIX m4 Macro Processor built on Layer 0 arch-utils
               (utility_lexer_cfg_m4, utility_expr WRAP32, utility_slice,
                utility_arena). Pure ANSI C89, zero <ctype.h>, zero external
               libs. Wired into both `arch-utils m4` and `omnivault m4` while
               keeping libarchutils.a locked.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef OMNI_M4_H
#define OMNI_M4_H

#include <stdio.h>
#include "utility_portable.h"
#include "utility_defensive.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Run POSIX m4 on an in-memory input string and write output to `out_buf`
 * (NUL-terminated, heap-allocated by caller's free() via *out_buf).
 * Returns 0 on success (or m4exit code), non-zero on error/bomb-cap fault.
 */
int omni_m4_eval_string(
    const char *input,
    size_t input_len,
    char **out_buf,
    size_t *out_len,
    FILE *err_stream
);

/*
 * CLI entrypoint for `arch-utils m4 [opts] [file...]` and `omnivault m4 [opts] [file...]`.
 * Expects argv[0] to be "m4" (standard main(argc, argv) convention).
 */
int omni_m4_main(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_M4_H */
