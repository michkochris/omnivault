/******************************************************************************
- Filename:    utility_command.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Single-source pure ANSI C89 Layer 0 CLI Command Entrypoints
               built atop the pure-memory Gen 2 engines (utility_diff,
               utility_regex, utility_expr):
                 - utility_cmd_diff  / utility_cmd_diff_ctx
                 - utility_cmd_patch / utility_cmd_patch_ctx
                 - utility_cmd_grep  / utility_cmd_grep_ctx  (grep/egrep/fgrep)
                 - utility_cmd_expr  / utility_cmd_expr_ctx
               Compiled as an isolated .o archive member in libarchutils.a so
               pure-memory Gen 2 engines pull zero POSIX I/O symbols.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_CMD_H
#define ARCH_UTILS_UTILITY_CMD_H

#include "utility_nullmatter.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Default per-file / per-stream cap when ctx->max_bytes == 0 (64 MiB). */
#define UTILITY_CMD_DEFAULT_MAX_BYTES ((size_t)(64U * 1024U * 1024U))

/*
 * Single-source C89 CLI entrypoints (POSIX exit codes: 0, 1, 2).
 * Shared directly by Layer 0 arch-utils (nullmatter) and Layer 1 omnivault.
 */
int utility_cmd_diff_ctx(
    const utility_nullmatter_ctx_t *ctx,
    int                             argc,
    char                          **argv
);
int utility_cmd_diff(int argc, char **argv);

int utility_cmd_patch_ctx(
    const utility_nullmatter_ctx_t *ctx,
    int                             argc,
    char                          **argv
);
int utility_cmd_patch(int argc, char **argv);

int utility_cmd_grep_ctx(
    const utility_nullmatter_ctx_t *ctx,
    int                             argc,
    char                          **argv
);
int utility_cmd_grep(int argc, char **argv);

int utility_cmd_expr_ctx(
    const utility_nullmatter_ctx_t *ctx,
    int                             argc,
    char                          **argv
);
int utility_cmd_expr(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_CMD_H */
