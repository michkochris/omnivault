/******************************************************************************
- Filename:    utility_xs_typemap.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room Declarative Tier 3 XS Typemap Engine (Zero eval).
               Maps canonical ccc_c89_type_t types directly onto perlz_frame_*
               marshaling calls. Strictly rejects legacy Perl 5 executable
               typemap expressions ($arg, $var, eval, SvPV, etc.).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_XS_TYPEMAP_H
#define ARCH_UTILS_UTILITY_XS_TYPEMAP_H

#include "utility_c89_types.h"
#include "utility_diagnostic.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CCC_XS_TMAP_MAX_ENTRIES 128U

typedef enum {
    CCC_XS_TK_INVALID = 0,
    CCC_XS_TK_VOID,
    CCC_XS_TK_I64,
    CCC_XS_TK_U64,
    CCC_XS_TK_F64,
    CCC_XS_TK_SLICE,
    CCC_XS_TK_CSTR,
    CCC_XS_TK_OPAQUE
} ccc_xs_tmap_kind_t;

typedef struct {
    char               c_name[128];
    ccc_xs_tmap_kind_t kind;
    utility_u64_t      opaque_tag;
} ccc_xs_tmap_entry_t;

typedef struct {
    ccc_xs_tmap_entry_t entries[CCC_XS_TMAP_MAX_ENTRIES];
    size_t              count;
} ccc_xs_typemap_t;

typedef struct {
    ccc_xs_tmap_kind_t kind;
    utility_u64_t      opaque_tag;
    int                needs_range_check;
    utility_i64_t      min_i64;
    utility_i64_t      max_i64;
    utility_u64_t      max_u64;
    char               c_type_str[128];
} ccc_xs_resolved_type_t;

void ccc_xs_typemap_init(ccc_xs_typemap_t *tm);

utility_error_t ccc_xs_typemap_add(
    ccc_xs_typemap_t *tm,
    const char *c_name,
    ccc_xs_tmap_kind_t kind,
    utility_u64_t opaque_tag
);

/*
 * Parse a declarative `.typemap` text buffer:
 *   <c_typedef_name> -> <I64|U64|F64|SLICE|CSTR|OPAQUE> [hex_or_dec_tag]
 * Strictly rejects Perl code, eval, $arg, $var, INPUT/OUTPUT blocks ([NEG-04]).
 */
utility_error_t ccc_xs_typemap_load_mem(
    ccc_xs_typemap_t *tm,
    const char *src,
    size_t len,
    const char *filename,
    utility_intern_t *intern,
    utility_diag_bag_t *diag
);

utility_error_t ccc_xs_typemap_load_file(
    ccc_xs_typemap_t *tm,
    const char *path,
    utility_intern_t *intern,
    utility_diag_bag_t *diag
);

/* Resolve a canonical ccc_c89_type_t into a Tier 3 marshaling descriptor. */
utility_error_t ccc_xs_typemap_resolve(
    const ccc_xs_typemap_t *tm,
    const utility_intern_t *intern,
    const ccc_c89_type_t *ty,
    int is_return,
    ccc_xs_resolved_type_t *out
);

/* Deterministic 64-bit FNV-1a opaque tag helper */
utility_u64_t ccc_xs_typemap_hash_tag(const char *name);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_XS_TYPEMAP_H */
