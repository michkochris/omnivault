/******************************************************************************
- Filename:    perlz_xs_interface.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Public Tier 3 XS ABI Contract shared between Layer 0 ccc_xs
               (code generator), Stage-1.5 static XS extensions, Stage-2
               DynaLoader (.so extensions via RTLD_NOW | RTLD_LOCAL), and
               C++20 omnivault_guard.h static_assert layout locks.
               - Pure ANSI C89, zero internal VM struct exposure.
               - Zero setjmp/longjmp across XS boundaries.
               - Zero dTHX/pTHX_/aTHX_ macro soup.
               - Binary-safe utility_slice_t and strict embedded-NUL rejection
                 for const char * extraction.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef PERLZ_XS_INTERFACE_H
#define PERLZ_XS_INTERFACE_H

#include "utility_portable.h"
#include "utility_slice.h"
#include "perlz_api_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Tier 3 XS Fixed-Width Status Codes (Zero setjmp/longjmp)
 * Shares PERLZ_OK and PERLZ_ERR_* codes with perlz_api_abi.h without collision.
 * ============================================================================ */
typedef utility_i32_t perlz_status_t;

#ifndef PERLZ_ERR_ARITY
#define PERLZ_ERR_ARITY    ((utility_i32_t)-10)
#endif
#ifndef PERLZ_ERR_NUL_BYTE
#define PERLZ_ERR_NUL_BYTE ((utility_i32_t)-11)
#endif
#ifndef PERLZ_ERR_OPAQUE
#define PERLZ_ERR_OPAQUE   ((utility_i32_t)-12)
#endif
#ifndef PERLZ_ERR_DLOPEN
#define PERLZ_ERR_DLOPEN   ((utility_i32_t)-13)
#endif

/* ============================================================================
 * Versioned Module Descriptor Magic & ABI Version
 * ============================================================================ */
#define PERLZ_XS_ABI_MAGIC      ((utility_u32_t)0x505A5853UL) /* "PZXS" */
#define PERLZ_XS_ABI_VERSION_1  ((utility_u32_t)1UL)

/* ============================================================================
 * Opaque Runtime Handles (Zero Internal VM Exposure)
 * ============================================================================ */
typedef struct perlz_thr_s    perlz_thr_t;
typedef struct perlz_frame_s  perlz_frame_t;
typedef struct perlz_xs_reg_s perlz_xs_reg_t;

typedef perlz_status_t (*perlz_xs_call_fn)(perlz_thr_t *thr,
                                           perlz_frame_t *frame);
typedef perlz_status_t (*perlz_xs_hook_fn)(perlz_thr_t *thr);

typedef struct perlz_xs_fn_s {
    const char       *name;      /* Qualified name, e.g. "FastMath::add_i64" */
    perlz_xs_call_fn  fn;
    utility_u32_t     min_args;
    utility_u32_t     max_args;
} perlz_xs_fn_t;

typedef struct perlz_xs_module_desc_s {
    utility_u32_t        abi_magic;
    utility_u32_t        abi_version;
    utility_u32_t        struct_size;
    const char          *module_name;
    const perlz_xs_fn_t *functions;
    utility_u32_t        function_count;
    perlz_xs_hook_fn     boot_fn;  /* Optional BOOT: hook (or NULL) */
    perlz_xs_hook_fn     fini_fn;  /* Optional teardown hook (or NULL) */
} perlz_xs_module_desc_t;

/* ============================================================================
 * Bounds-Checked Call-Frame API (Zero Raw Stack Pointers)
 * ============================================================================ */
PERLZ_API utility_u32_t  perlz_frame_argc(const perlz_frame_t *frame);

PERLZ_API perlz_status_t perlz_frame_arg_i64(const perlz_frame_t *frame,
                                             utility_u32_t idx,
                                             utility_i64_t *out);
PERLZ_API perlz_status_t perlz_frame_arg_u64(const perlz_frame_t *frame,
                                             utility_u32_t idx,
                                             utility_u64_t *out);
PERLZ_API perlz_status_t perlz_frame_arg_f64(const perlz_frame_t *frame,
                                             utility_u32_t idx,
                                             double *out);
PERLZ_API perlz_status_t perlz_frame_arg_slice(const perlz_frame_t *frame,
                                               utility_u32_t idx,
                                               utility_slice_t *out);
PERLZ_API perlz_status_t perlz_frame_arg_cstr(perlz_thr_t *thr,
                                              const perlz_frame_t *frame,
                                              utility_u32_t idx,
                                              const char **out);
PERLZ_API perlz_status_t perlz_frame_arg_opaque(const perlz_frame_t *frame,
                                                utility_u32_t idx,
                                                utility_u64_t expected_tag,
                                                void **out);

PERLZ_API perlz_status_t perlz_frame_ret_i64(perlz_thr_t *thr,
                                             perlz_frame_t *frame,
                                             utility_i64_t v);
PERLZ_API perlz_status_t perlz_frame_ret_u64(perlz_thr_t *thr,
                                             perlz_frame_t *frame,
                                             utility_u64_t v);
PERLZ_API perlz_status_t perlz_frame_ret_f64(perlz_thr_t *thr,
                                             perlz_frame_t *frame,
                                             double v);
PERLZ_API perlz_status_t perlz_frame_ret_slice(perlz_thr_t *thr,
                                               perlz_frame_t *frame,
                                               utility_slice_t v);
PERLZ_API perlz_status_t perlz_frame_ret_cstr(perlz_thr_t *thr,
                                              perlz_frame_t *frame,
                                              const char *s);
PERLZ_API perlz_status_t perlz_frame_ret_opaque(perlz_thr_t *thr,
                                                perlz_frame_t *frame,
                                                utility_u64_t tag,
                                                void *ptr);

PERLZ_API void perlz_frame_set_error(perlz_thr_t *thr,
                                     perlz_frame_t *frame,
                                     const char *msg);

/* ============================================================================
 * Unified Static (Stage 1.5) & Dynamic (Stage 2) Module Registration
 * ============================================================================ */
PERLZ_API perlz_status_t perlz_xs_validate_desc(const perlz_xs_module_desc_t *desc);

PERLZ_API perlz_status_t perlz_xs_register_module(perlz_xs_reg_t *reg,
                                                  const perlz_xs_module_desc_t *desc);

#ifdef __cplusplus
}
#endif

#endif /* PERLZ_XS_INTERFACE_H */
