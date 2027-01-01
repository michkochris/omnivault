/******************************************************************************
- Filename:    utility_cc_subset_parser.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Half-Way `ccc` Medium C++20 FFI Subset Header Parser
               built atop utility_preproc_engine + utility_c89_types.
               Supports extern "C", nested namespaces, noexcept, opaque handles,
               flat POD structs (with exact LP64 layout), enum class, bool,
               nullptr, const, and simple non-virtual class methods.
               Cleanly rejects templates, virtuals, multiple inheritance,
               operator overloading, and STL types via utility_diagnostic.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_CC_SUBSET_PARSER_H
#define ARCH_UTILS_UTILITY_CC_SUBSET_PARSER_H

#include "utility_preproc_engine.h"
#include "utility_c89_types.h"
#include "utility_glue_interface.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UTILITY_CC_MAX_PARAMS  16U
#define UTILITY_CC_MAX_NAME    192U
#define UTILITY_CC_MAX_NS      8U

typedef struct utility_cc_param_s {
    char            name[64];
    char            type_str[128];
    utility_u32_t   val_kind;       /* UTILITY_GLUE_VAL_* */
    ccc_c89_type_t *c89_type;
    int             is_const;
    int             is_ptr;
} utility_cc_param_t;

typedef struct utility_cc_func_s {
    char               qualified_name[UTILITY_CC_MAX_NAME]; /* e.g. Demo::Engine::compute */
    char               c_symbol[UTILITY_CC_MAX_NAME];       /* e.g. demo_hash or Demo_Engine_compute */
    char               class_name[128];                     /* non-empty for class method */
    char               method_name[96];                     /* non-empty for class method */
    char               ret_type_str[128];
    utility_u32_t      ret_kind;                            /* UTILITY_GLUE_VAL_* */
    ccc_c89_type_t    *ret_c89_type;
    utility_cc_param_t params[UTILITY_CC_MAX_PARAMS];
    utility_u32_t      param_count;
    int                is_extern_c;
    int                is_noexcept;
    int                is_method;
    int                is_const_method;
    int                is_variadic;
    utility_u32_t      line;
    utility_u32_t      col;
    struct utility_cc_func_s *next;
} utility_cc_func_t;

typedef struct utility_cc_record_s {
    char            qualified_name[UTILITY_CC_MAX_NAME];
    char            simple_name[96];
    int             is_union;
    int             is_opaque;
    int             is_class;
    ccc_c89_type_t *c89_type;       /* Complete LP64 layout via utility_c89_types */
    utility_u32_t   line;
    utility_u32_t   col;
    struct utility_cc_record_s *next;
} utility_cc_record_t;

typedef struct utility_cc_enum_val_s {
    char          name[96];
    utility_i64_t value;
    struct utility_cc_enum_val_s *next;
} utility_cc_enum_val_t;

typedef struct utility_cc_enum_s {
    char                   qualified_name[UTILITY_CC_MAX_NAME];
    int                    is_enum_class;
    utility_u32_t          underlying_kind; /* UTILITY_GLUE_VAL_I32/U32/etc */
    size_t                 size;
    utility_cc_enum_val_t *values;
    utility_u32_t          value_count;
    struct utility_cc_enum_s *next;
} utility_cc_enum_t;

typedef struct utility_cc_typedef_s {
    char            name[96];
    ccc_c89_type_t *c89_type;
    utility_u32_t   val_kind;
    struct utility_cc_typedef_s *next;
} utility_cc_typedef_t;

typedef struct utility_cc_unit_s {
    ccc_pp_ctx_t          pp;
    utility_sym_id_t      file_id;
    utility_cc_func_t    *funcs;
    utility_cc_func_t    *funcs_tail;
    utility_u32_t         func_count;
    utility_cc_record_t  *records;
    utility_cc_record_t  *records_tail;
    utility_u32_t         record_count;
    utility_cc_enum_t    *enums;
    utility_cc_enum_t    *enums_tail;
    utility_u32_t         enum_count;
    utility_cc_typedef_t *typedefs;
    utility_cc_typedef_t *typedefs_tail;
    utility_u32_t         typedef_count;
    int                   initialized;
} utility_cc_unit_t;

/* Lifecycle */
utility_error_t utility_cc_unit_init(utility_cc_unit_t *u, const ccc_pp_cfg_t *pp_cfg);
void            utility_cc_unit_destroy(utility_cc_unit_t *u);

/* Parse C89 or medium C++20 FFI header from memory or file */
utility_error_t utility_cc_parse_mem(
    utility_cc_unit_t *u,
    const char *src,
    size_t src_len,
    const char *filename
);

utility_error_t utility_cc_parse_file(
    utility_cc_unit_t *u,
    const char *path
);

/* Lookup helpers */
const utility_cc_func_t   *utility_cc_find_func(const utility_cc_unit_t *u, const char *name);
const utility_cc_record_t *utility_cc_find_record(const utility_cc_unit_t *u, const char *name);
const utility_cc_enum_t   *utility_cc_find_enum(const utility_cc_unit_t *u, const char *name);

/* Map C89/C++ type to normalized UTILITY_GLUE_VAL_* tag */
utility_u32_t utility_cc_classify_type(const ccc_c89_type_t *t, const char *raw_name);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_CC_SUBSET_PARSER_H */
