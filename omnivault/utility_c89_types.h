/******************************************************************************
- Filename:    utility_c89_types.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room ANSI C89 Type System & x86_64 SysV LP64
               Struct / Union / Bitfield Layout Engine.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_C89_TYPES_H
#define ARCH_UTILS_UTILITY_C89_TYPES_H

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_arena.h"
#include "utility_interner.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Type qualifiers */
#define C89_QUAL_NONE     ((utility_u32_t)0U)
#define C89_QUAL_CONST    ((utility_u32_t)(1U << 0))
#define C89_QUAL_VOLATILE ((utility_u32_t)(1U << 1))

typedef enum {
    C89_TY_VOID = 0,
    C89_TY_CHAR,
    C89_TY_SCHAR,
    C89_TY_UCHAR,
    C89_TY_SHORT,
    C89_TY_USHORT,
    C89_TY_INT,
    C89_TY_UINT,
    C89_TY_LONG,
    C89_TY_ULONG,
    C89_TY_FLOAT,
    C89_TY_DOUBLE,
    C89_TY_LDOUBLE,
    C89_TY_ENUM,
    C89_TY_PTR,
    C89_TY_ARRAY,
    C89_TY_FUNC,
    C89_TY_STRUCT,
    C89_TY_UNION
} ccc_c89_type_kind_t;

typedef struct ccc_c89_type_s  ccc_c89_type_t;
typedef struct ccc_c89_field_s ccc_c89_field_t;
typedef struct ccc_c89_param_s ccc_c89_param_t;

struct ccc_c89_field_s {
    utility_sym_id_t  name_id;      /* UTILITY_SYM_INVALID for unnamed bitfield */
    ccc_c89_type_t   *type;
    size_t            byte_offset;
    int               is_bitfield;
    utility_u32_t     bit_offset;   /* Bit offset within storage unit */
    utility_u32_t     bit_width;    /* Declared bit width (0 for :0 alignment) */
    ccc_c89_field_t  *next;
};

struct ccc_c89_param_s {
    utility_sym_id_t  name_id;      /* Optional parameter name */
    ccc_c89_type_t   *type;
    ccc_c89_param_t  *next;
};

struct ccc_c89_type_s {
    ccc_c89_type_kind_t kind;
    utility_u32_t       quals;
    size_t              size;
    size_t              align;
    int                 is_complete;
    utility_sym_id_t    tag_id;     /* For struct/union/enum or typedef alias hint */
    utility_sym_id_t    typedef_id; /* Optional original typedef name for XS typemaps */

    /* Derived / composite fields */
    ccc_c89_type_t     *base;       /* Target for PTR, element for ARRAY, return for FUNC */
    size_t              array_len;  /* Valid when kind == C89_TY_ARRAY && is_complete */
    ccc_c89_param_t    *params;     /* For FUNC */
    size_t              param_count;
    int                 is_variadic;
    int                 is_knr;     /* Unprototyped () function */
    ccc_c89_field_t    *fields;     /* For STRUCT / UNION */
    size_t              field_count;
};

/* Primitive constructors (allocated in arena) */
ccc_c89_type_t *ccc_c89_type_prim(utility_arena_t *arena, ccc_c89_type_kind_t kind, utility_u32_t quals);
ccc_c89_type_t *ccc_c89_type_with_quals(utility_arena_t *arena, const ccc_c89_type_t *t, utility_u32_t quals);
ccc_c89_type_t *ccc_c89_type_ptr(utility_arena_t *arena, ccc_c89_type_t *target, utility_u32_t ptr_quals);
ccc_c89_type_t *ccc_c89_type_array(utility_arena_t *arena, ccc_c89_type_t *elem, size_t len, int has_len);
ccc_c89_type_t *ccc_c89_type_func(utility_arena_t *arena, ccc_c89_type_t *ret,
                                  ccc_c89_param_t *params, size_t param_count,
                                  int is_variadic, int is_knr);
ccc_c89_type_t *ccc_c89_type_record_new(utility_arena_t *arena, ccc_c89_type_kind_t kind,
                                        utility_sym_id_t tag_id);

/* Compute exact x86_64 SysV LP64 layout for struct or union (including bitfields) */
utility_error_t ccc_c89_type_layout_record(ccc_c89_type_t *rec);

/* Field lookup inside a struct or union */
const ccc_c89_field_t *ccc_c89_type_find_field(const ccc_c89_type_t *rec, utility_sym_id_t field_id);

/* Type predicates & C89 conversion helpers */
int ccc_c89_type_is_integer(const ccc_c89_type_t *t);
int ccc_c89_type_is_unsigned(const ccc_c89_type_t *t);
int ccc_c89_type_is_floating(const ccc_c89_type_t *t);
int ccc_c89_type_is_arith(const ccc_c89_type_t *t);
int ccc_c89_type_is_scalar(const ccc_c89_type_t *t);
int ccc_c89_type_is_pointer(const ccc_c89_type_t *t);

/* Array-to-pointer / function-to-pointer decay */
ccc_c89_type_t *ccc_c89_type_decay(utility_arena_t *arena, ccc_c89_type_t *t);

/* C89 integer promotion & usual arithmetic conversions */
ccc_c89_type_t *ccc_c89_type_promote_int(utility_arena_t *arena, ccc_c89_type_t *t);
ccc_c89_type_t *ccc_c89_type_usual_arith(utility_arena_t *arena, ccc_c89_type_t *a, ccc_c89_type_t *b);

/* Human-readable type formatting for --dump-types */
void ccc_c89_type_format(
    const utility_intern_t *intern,
    const ccc_c89_type_t *t,
    char *buf,
    size_t cap
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_C89_TYPES_H */
