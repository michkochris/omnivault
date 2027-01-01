/******************************************************************************
- Filename:    utility_xs_parser.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room Dual-Mode `.xs` Parser backed by real
               `ccc_pp` + `ccc_c` C89 preamble harvesting and signature parsing.
               Enforces hard legacy Perl 5 pitfall rejections ([NEG-01]..[NEG-04]).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_XS_PARSER_H
#define ARCH_UTILS_UTILITY_XS_PARSER_H

#include "utility_c89_parser.h"
#include "utility_xs_typemap.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CCC_XS_V2_MAX_PARAMS 16U
#define CCC_XS_V2_MAX_XSUBS  512U

typedef struct {
    utility_slice_t        name;
    ccc_c89_type_t        *c89_type;
    ccc_xs_resolved_type_t resolved;
} ccc_xs_param_t;

typedef struct ccc_xs_xsub_s {
    utility_slice_t        module_name;
    utility_slice_t        pkg_name;
    utility_slice_t        prefix;
    utility_slice_t        c_name;
    utility_slice_t        exposed_name;
    ccc_c89_type_t        *ret_c89_type;
    ccc_xs_resolved_type_t ret_resolved;
    ccc_xs_param_t         params[CCC_XS_V2_MAX_PARAMS];
    utility_u32_t          param_count;
    utility_slice_t        preinit_body;
    utility_slice_t        init_body;
    utility_slice_t        code_body;
    utility_slice_t        cleanup_body;
    int                    has_code;
    int                    has_output_retval;
    utility_u32_t          line;
    utility_u32_t          col;
    struct ccc_xs_xsub_s  *next;
} ccc_xs_xsub_t;

typedef struct {
    ccc_pp_ctx_t       pp;
    ccc_c89_ctx_t      c89;
    utility_symtab_t   pkg_symtab;
    ccc_xs_typemap_t   typemap;
    utility_sym_id_t   file_id;
    char               source_path[256];
    utility_slice_t    preamble;
    utility_slice_t    primary_module;
    utility_slice_t    boot_body;
    utility_slice_t    fini_body;
    int                has_boot;
    int                has_fini;
    ccc_xs_xsub_t     *head;
    ccc_xs_xsub_t     *tail;
    utility_u32_t      xsub_count;
    utility_u32_t      pkg_count;
} ccc_xs_unit_t;

utility_error_t ccc_xs_unit_init(ccc_xs_unit_t *u, const ccc_pp_cfg_t *pp_cfg);
void            ccc_xs_unit_destroy(ccc_xs_unit_t *u);

utility_error_t ccc_xs_unit_parse_mem(
    ccc_xs_unit_t *u,
    const char *src,
    size_t src_len,
    const char *filename
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_XS_PARSER_H */
