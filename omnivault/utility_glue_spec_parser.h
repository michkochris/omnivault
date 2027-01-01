/******************************************************************************
- Filename:    utility_glue_spec_parser.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Declarative `.glue` Contract Parser & Unified Glue IR
               Builder for `ccc_glue`.
               - Pairs (ptr, len) -> binary-safe utility_slice_t
               - Enforces opaque 64-bit type tags & const char * NUL checks
               - Hard-rejects Perl 5 XS macros ([NEG-G03]), Python/Cython
                 tokens & executable `eval` blocks ([NEG-G04]).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_GLUE_SPEC_PARSER_H
#define ARCH_UTILS_UTILITY_GLUE_SPEC_PARSER_H

#include "utility_cc_subset_parser.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UTILITY_GLUE_TARGET_PERLZ      ((utility_u32_t)(1U << 0))
#define UTILITY_GLUE_TARGET_LUAZ       ((utility_u32_t)(1U << 1))
#define UTILITY_GLUE_TARGET_CC_GUARD   ((utility_u32_t)(1U << 2))
#define UTILITY_GLUE_TARGET_STRUCT_FFI ((utility_u32_t)(1U << 3))

#define UTILITY_GLUE_MAX_HEADERS     16U
#define UTILITY_GLUE_MAX_OPAQUES     32U
#define UTILITY_GLUE_MAX_SLICE_PAIRS 32U
#define UTILITY_GLUE_MAX_NONUL       32U
#define UTILITY_GLUE_MAX_BINDS       128U

typedef struct {
    char          type_name[96];
    utility_u64_t tag;
} utility_glue_opaque_t;

typedef struct {
    char fn_name[UTILITY_CC_MAX_NAME];
    char ptr_param[64];
    char len_param[64];
} utility_glue_slice_pair_t;

typedef struct {
    char fn_name[UTILITY_CC_MAX_NAME];
    char param_name[64];
} utility_glue_cstr_nonul_t;

typedef struct {
    char                      module_name[96];
    char                      headers[UTILITY_GLUE_MAX_HEADERS][256];
    utility_u32_t             header_count;
    char                      cpp_headers[UTILITY_GLUE_MAX_HEADERS][256];
    utility_u32_t             cpp_header_count;
    utility_u32_t             targets;
    utility_glue_opaque_t     opaques[UTILITY_GLUE_MAX_OPAQUES];
    utility_u32_t             opaque_count;
    utility_glue_slice_pair_t slice_pairs[UTILITY_GLUE_MAX_SLICE_PAIRS];
    utility_u32_t             slice_pair_count;
    utility_glue_cstr_nonul_t cstr_nonuls[UTILITY_GLUE_MAX_NONUL];
    utility_u32_t             cstr_nonul_count;
    char                      binds[UTILITY_GLUE_MAX_BINDS][UTILITY_CC_MAX_NAME];
    utility_u32_t             bind_count;
} utility_glue_spec_t;

/* Normalized Unified Glue IR consumed identically by C++20/perlz/luaz emitters */
typedef struct {
    char          name[64];
    char          c_type_str[128];
    utility_u32_t kind;            /* UTILITY_GLUE_VAL_* */
    utility_u64_t opaque_tag;
    int           is_slice_pair;   /* 1 if lowered from (ptr, len) */
    char          pair_len_param[64];
    int           require_nonul;
} utility_glue_ir_param_t;

typedef struct {
    char                    exposed_name[96];
    char                    c_target[UTILITY_CC_MAX_NAME];
    char                    cpp_qualified[UTILITY_CC_MAX_NAME];
    char                    class_name[128];
    char                    method_name[96];
    char                    ret_type_str[128];
    utility_u32_t           ret_kind;
    utility_u64_t           ret_opaque_tag;
    utility_glue_ir_param_t params[UTILITY_CC_MAX_PARAMS];
    utility_u32_t           param_count;
    int                     is_cpp_guarded; /* 1 => calls generated extern "C" noexcept shim */
    int                     is_method;
    int                     has_slice_pair;
} utility_glue_ir_fn_t;

typedef struct {
    utility_glue_spec_t  spec;
    utility_cc_unit_t    cc;
    utility_glue_ir_fn_t funcs[UTILITY_GLUE_MAX_BINDS];
    utility_u32_t        func_count;
    int                  initialized;
} utility_glue_ir_t;

/* Parse declarative .glue text into spec (validates hard negative guardrails) */
utility_error_t utility_glue_spec_parse(
    const char *src,
    size_t src_len,
    const char *filename,
    utility_glue_spec_t *out_spec,
    utility_diag_bag_t *diag,
    utility_intern_t *intern
);

/* Full IR lifecycle: init, parse .glue + headers, lower into normalized IR */
utility_error_t utility_glue_ir_init(utility_glue_ir_t *ir, const ccc_pp_cfg_t *pp_cfg);
void            utility_glue_ir_destroy(utility_glue_ir_t *ir);

utility_error_t utility_glue_ir_build(
    utility_glue_ir_t *ir,
    const char *spec_src,
    size_t spec_len,
    const char *spec_filename,
    const char *const *extra_header_srcs,
    const char *const *extra_header_names,
    size_t extra_header_count
);

utility_u64_t utility_glue_lookup_opaque_tag(const utility_glue_spec_t *spec, const char *type_name);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_GLUE_SPEC_PARSER_H */
