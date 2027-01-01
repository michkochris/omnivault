/******************************************************************************
- Filename:    utility_cdef_ffi.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room Runtime `ffi.cdef` Struct/Union/Bitfield/Enum/
               Prototype Layout Engine powered by `utility_preproc_engine` +
               `utility_c89_parser` + `utility_c89_types`.
               - ZERO libffi, ZERO libdl, ZERO unaligned pointer casts (UBSan clean)
               - Immutable compiled registry safe for concurrent reads across threads
               - Strictly bounds-checked memcpy field read/write & bitfield packing
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_CDEF_FFI_H
#define ARCH_UTILS_UTILITY_CDEF_FFI_H

#include "utility_preproc_engine.h"
#include "utility_c89_parser.h"
#include "utility_glue_interface.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UTILITY_CDEF_MAX_STRUCTS  256U
#define UTILITY_CDEF_MAX_FIELDS   1024U
#define UTILITY_CDEF_MAX_ENUMS    512U
#define UTILITY_CDEF_MAX_FUNCS    256U
#define UTILITY_CDEF_MAX_PARAMS   16U

typedef struct {
    char          name[64];
    utility_i64_t value;
} utility_cdef_enum_t;

typedef struct {
    char          name[96];
    utility_u32_t ret_kind;                    /* UTILITY_GLUE_VAL_* */
    utility_u32_t param_kinds[UTILITY_CDEF_MAX_PARAMS];
    utility_u32_t param_count;
    int           is_variadic;
    int           has_struct_by_value;
} utility_cdef_func_t;

typedef struct {
    utility_arena_t         arena;
    utility_cdef_struct_t  *structs;
    utility_u32_t           struct_count;
    utility_u32_t           struct_cap;
    utility_cdef_field_t   *fields;
    utility_u32_t           field_count;
    utility_u32_t           field_cap;
    utility_cdef_enum_t    *enums;
    utility_u32_t           enum_count;
    utility_u32_t           enum_cap;
    utility_cdef_func_t    *funcs;
    utility_u32_t           func_count;
    utility_u32_t           func_cap;
    int                     initialized;
} utility_cdef_registry_t;

/* Lifecycle */
utility_error_t utility_cdef_init(utility_cdef_registry_t *reg);
void            utility_cdef_destroy(utility_cdef_registry_t *reg);

/* Compile C89 struct/union/enum/typedef/prototype declarations into registry.
   Can be called multiple times before sharing the registry read-only across threads. */
utility_error_t utility_cdef_compile(
    utility_cdef_registry_t *reg,
    const char *c89_src,
    size_t src_len,
    char *err_buf,
    size_t err_cap
);

/* Immutable lookups */
const utility_cdef_struct_t *utility_cdef_find_struct(
    const utility_cdef_registry_t *reg,
    const char *name
);

const utility_cdef_field_t *utility_cdef_find_field(
    const utility_cdef_registry_t *reg,
    const utility_cdef_struct_t *st,
    const char *field_name
);

int utility_cdef_find_enum(
    const utility_cdef_registry_t *reg,
    const char *name,
    utility_i64_t *out_val
);

const utility_cdef_func_t *utility_cdef_find_func(
    const utility_cdef_registry_t *reg,
    const char *name
);

/* Strictly bounds-checked memcpy field access (ZERO unaligned casts, UBSan clean) */
utility_error_t utility_cdef_read_field(
    const utility_cdef_field_t *fld,
    const unsigned char *buf,
    size_t buf_len,
    utility_cdef_val_t *out_val
);

utility_error_t utility_cdef_write_field(
    const utility_cdef_field_t *fld,
    unsigned char *buf,
    size_t buf_len,
    const utility_cdef_val_t *val
);

/* Bounds-checked raw byte slice access for char[N] / unsigned char[N] fields
   (preserves embedded NUL bytes; rejects OOB) */
utility_error_t utility_cdef_read_bytes(
    const utility_cdef_field_t *fld,
    const unsigned char *buf,
    size_t buf_len,
    unsigned char *out_bytes,
    size_t out_cap,
    size_t *out_written
);

utility_error_t utility_cdef_write_bytes(
    const utility_cdef_field_t *fld,
    unsigned char *buf,
    size_t buf_len,
    const unsigned char *src_bytes,
    size_t src_len
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_CDEF_FFI_H */
