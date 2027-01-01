/******************************************************************************
- Filename:    utility_glue_interface.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Language-Neutral Glue ABI Contract shared across
               ccc_glue, utility_cdef_ffi, utility_cmd_dispatch, perlz, luaz,
               and C++20 omnivault_guard.h static_assert layout locks.
               - Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
               - Zero hidden padding on LP64.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_GLUE_INTERFACE_H
#define ARCH_UTILS_UTILITY_GLUE_INTERFACE_H

#include "utility_portable.h"
#include "utility_slice.h"
#include "utility_arena.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Fixed-Width Language-Neutral Glue Status Codes
 * ============================================================================ */
typedef utility_i32_t utility_glue_status_t;

#define UTILITY_GLUE_OK                  ((utility_i32_t)0)
#define UTILITY_GLUE_ERR_INVALID         ((utility_i32_t)-1)
#define UTILITY_GLUE_ERR_OOM             ((utility_i32_t)-2)
#define UTILITY_GLUE_ERR_PARSE           ((utility_i32_t)-3)
#define UTILITY_GLUE_ERR_TYPE            ((utility_i32_t)-4)
#define UTILITY_GLUE_ERR_BOUNDS          ((utility_i32_t)-5)
#define UTILITY_GLUE_ERR_NUL_BYTE        ((utility_i32_t)-6)
#define UTILITY_GLUE_ERR_OPAQUE          ((utility_i32_t)-7)
#define UTILITY_GLUE_ERR_CPP_EXCEPTION   ((utility_i32_t)-8)
#define UTILITY_GLUE_ERR_FORBIDDEN       ((utility_i32_t)-9)
#define UTILITY_GLUE_ERR_UNSUPPORTED_SIG ((utility_i32_t)-10)
#define UTILITY_GLUE_ERR_DLOPEN          ((utility_i32_t)-11)
#define UTILITY_GLUE_ERR_DEPTH           ((utility_i32_t)-12)
#define UTILITY_GLUE_ERR_NOT_FOUND       ((utility_i32_t)-13)

/* ============================================================================
 * Glue Value & CDEF Field Type Tags (Fixed-Width utility_u32_t)
 * ============================================================================ */
#define UTILITY_GLUE_VAL_VOID   ((utility_u32_t)0U)
#define UTILITY_GLUE_VAL_BOOL   ((utility_u32_t)1U)
#define UTILITY_GLUE_VAL_I8     ((utility_u32_t)2U)
#define UTILITY_GLUE_VAL_U8     ((utility_u32_t)3U)
#define UTILITY_GLUE_VAL_I16    ((utility_u32_t)4U)
#define UTILITY_GLUE_VAL_U16    ((utility_u32_t)5U)
#define UTILITY_GLUE_VAL_I32    ((utility_u32_t)6U)
#define UTILITY_GLUE_VAL_U32    ((utility_u32_t)7U)
#define UTILITY_GLUE_VAL_I64    ((utility_u32_t)8U)
#define UTILITY_GLUE_VAL_U64    ((utility_u32_t)9U)
#define UTILITY_GLUE_VAL_F32    ((utility_u32_t)10U)
#define UTILITY_GLUE_VAL_F64    ((utility_u32_t)11U)
#define UTILITY_GLUE_VAL_SLICE  ((utility_u32_t)12U)
#define UTILITY_GLUE_VAL_CSTR   ((utility_u32_t)13U)
#define UTILITY_GLUE_VAL_PTR    ((utility_u32_t)14U)
#define UTILITY_GLUE_VAL_OPAQUE ((utility_u32_t)15U)
#define UTILITY_GLUE_VAL_STRUCT ((utility_u32_t)16U)
#define UTILITY_GLUE_VAL_UNION  ((utility_u32_t)17U)
#define UTILITY_GLUE_VAL_ENUM   ((utility_u32_t)18U)
#define UTILITY_GLUE_VAL_ARRAY  ((utility_u32_t)19U)

#define UTILITY_CDEF_RECORD_STRUCT ((utility_u32_t)1U)
#define UTILITY_CDEF_RECORD_UNION  ((utility_u32_t)2U)
#define UTILITY_CDEF_NO_NESTED     ((utility_u32_t)0xFFFFFFFFUL)

/* ============================================================================
 * LP64 ABI-Locked CDEF Field Descriptor (64 bytes on LP64, zero hidden pad)
 * ============================================================================ */
typedef struct utility_cdef_field_s {
    const char    *name;
    utility_u64_t  offset;
    utility_u64_t  size;
    utility_u64_t  array_len;
    utility_u32_t  kind;
    utility_u32_t  align;
    utility_u32_t  is_bitfield;
    utility_u32_t  bit_offset;
    utility_u32_t  bit_width;
    utility_u32_t  is_signed;
    utility_u32_t  nested_struct_id;
    utility_u32_t  flags;
} utility_cdef_field_t;

/* ============================================================================
 * LP64 ABI-Locked CDEF Struct/Union Descriptor (48 bytes on LP64)
 * ============================================================================ */
typedef struct utility_cdef_struct_s {
    const char                 *name;
    utility_u64_t               size;
    utility_u64_t               align;
    const utility_cdef_field_t *fields;
    utility_u32_t               field_count;
    utility_u32_t               kind;
    utility_u32_t               struct_id;
    utility_u32_t               flags;
} utility_cdef_struct_t;

/* ============================================================================
 * LP64 ABI-Locked CDEF Field Read/Write Value Carrier (24 bytes on LP64)
 * ============================================================================ */
typedef struct utility_cdef_val_s {
    utility_u32_t kind;
    utility_u32_t reserved;
    union {
        utility_i64_t   i64;
        utility_u64_t   u64;
        double          f64;
        void           *ptr;
        utility_slice_t slice;
    } u;
} utility_cdef_val_t;

/* ============================================================================
 * Tcl-Style In-Process C Command Handler Signature
 * ============================================================================ */
typedef int (*utility_cmd_fn_t)(
    void *ctx,
    size_t argc,
    const utility_slice_t *argv,
    utility_arena_t *scratch,
    utility_slice_t *out_result
);

#ifdef __cplusplus
} /* extern "C" */

/* Inline bounded error-buffer copy helper for generated C++20 noexcept shims */
inline void utility_glue_copy_err(char *buf, size_t cap, const char *msg) noexcept {
    size_t i = 0U;
    if (!buf || cap == 0U) {
        return;
    }
    if (!msg) {
        buf[0] = '\0';
        return;
    }
    while (i + 1U < cap && msg[i] != '\0') {
        buf[i] = msg[i];
        i++;
    }
    buf[i] = '\0';
}
#endif

#endif /* ARCH_UTILS_UTILITY_GLUE_INTERFACE_H */
