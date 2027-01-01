/******************************************************************************
- Filename:    utility_preproc_engine.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room ANSI C89 Preprocessor Driver (Translation
               Phase 4: #include stack, #if/#elif/#ifdef/#ifndef/#else/#endif,
               #define/#undef, #line, #error, #pragma, predefined macros,
               hard safety caps, and ccc_pp CLI entry).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_PREPROC_ENGINE_H
#define ARCH_UTILS_UTILITY_PREPROC_ENGINE_H

#include "utility_preproc_macros.h"
#include "utility_expression.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CCC_PP_MAX_INCLUDE_DEPTH ((utility_u32_t)64U)
#define CCC_PP_MAX_IF_DEPTH      ((utility_u32_t)128U)
#define CCC_PP_MAX_INC_DIRS      ((size_t)64U)

typedef struct {
    utility_u32_t flags;
    utility_u32_t max_include_depth;
    utility_u32_t max_if_depth;
    utility_u32_t max_macro_depth;
    size_t        max_token_budget;
    const char   *date_override;
    const char   *time_override;
} ccc_pp_cfg_t;

typedef struct {
    utility_arena_t      arena;
    utility_intern_t     intern;
    utility_diag_bag_t   diag;
    ccc_pp_macro_table_t macros;
    ccc_pp_cfg_t         cfg;
    const char          *inc_dirs[CCC_PP_MAX_INC_DIRS];
    size_t               inc_dir_count;
    const char          *sys_dirs[CCC_PP_MAX_INC_DIRS];
    size_t               sys_dir_count;
    ccc_pp_tokvec_t      output;
    int                  initialized;
} ccc_pp_ctx_t;

/* Default config constructor */
ccc_pp_cfg_t ccc_pp_cfg_default(void);

/* Context lifecycle */
utility_error_t ccc_pp_init(ccc_pp_ctx_t *ctx, const ccc_pp_cfg_t *cfg);
void            ccc_pp_destroy(ccc_pp_ctx_t *ctx);

/* Search paths & CLI macro definitions */
utility_error_t ccc_pp_add_include_dir(ccc_pp_ctx_t *ctx, const char *dir);
utility_error_t ccc_pp_add_sys_dir(ccc_pp_ctx_t *ctx, const char *dir);
utility_error_t ccc_pp_define(ccc_pp_ctx_t *ctx, const char *name, const char *value_or_null);
utility_error_t ccc_pp_undef(ccc_pp_ctx_t *ctx, const char *name);

/* Run preprocessor on memory buffer or disk file; result tokens live in ctx->output */
utility_error_t ccc_pp_run_mem(
    ccc_pp_ctx_t *ctx,
    const char *logical_name,
    utility_slice_t src
);
utility_error_t ccc_pp_run_file(
    ccc_pp_ctx_t *ctx,
    const char *path
);

/* Render preprocessed token stream into arena-allocated normalized C89 text */
utility_error_t ccc_pp_emit_text(
    ccc_pp_ctx_t *ctx,
    utility_slice_t *out_text
);

/* Standalone CLI entrypoint for `ccc_pp` */
int ccc_pp_cmd_main(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_PREPROC_ENGINE_H */
