/******************************************************************************
- Filename:    utility_expression.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Zero-Heap Pratt Integer Expression Parser and
               Evaluator built on utility_lexer (UTILITY_LEX_MODE_ARITH).
               Pure ANSI C89, Zero I/O, Zero <ctype.h>, Zero Heap, Zero -lm.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_EXPR_H
#define ARCH_UTILS_UTILITY_EXPR_H

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_slice.h"

#ifdef __cplusplus
extern "C" {
#endif

/* --- Hard Security Cap (fail-closed if cfg->max_depth exceeds this cap) --- */
#define UTILITY_EXPR_MAX_DEPTH ((size_t)128U)

/*
 * Arithmetic Evaluation Modes:
 *   - UTILITY_EXPR_CHECKED64:
 *       Signed 64-bit checked arithmetic computed strictly in utility_u64_t.
 *       Rejects signed overflow, unary -INT64_MIN, INT64_MIN / -1,
 *       INT64_MIN % -1 (guarded against x86_64 idiv trap), negative exponents,
 *       shifts < 0 or >= 64, negative left-shift lhs < 0, left-shift overflow,
 *       div/mod by zero, and integer suffixes.
 *   - UTILITY_EXPR_WRAP32:
 *       32-bit signed two's-complement wraparound in utility_u32_t (for POSIX
 *       m4 eval()). Explicitly maps INT32_MIN / -1 -> INT32_MIN and
 *       INT32_MIN % -1 -> 0. Valid literals span 0..0xFFFFFFFF (0xFFFFFFFF -> -1);
 *       literals > 0xFFFFFFFF fail with UTILITY_ERR_SEC_OVERFLOW. Still rejects
 *       div/mod by zero, negative exponents, shifts < 0 or >= 32, and suffixes.
 *   - UTILITY_EXPR_WRAP64_UNSIGNED:
 *       Pure unsigned modulo-2^64 arithmetic in utility_u64_t (not mixed
 *       signed/unsigned C89 #if promotion tracking by itself; mixed #if
 *       promotion tracking belongs in ccc_pp). Uses unsigned comparisons,
 *       unsigned division/modulo, and logical right shift. Accepts only the 12
 *       strict C89 suffixes (u/U/l/L/ul/uL/Ul/UL/lu/lU/Lu/LU). Rejects '**'
 *       with UTILITY_ERROR_INVALID_INPUT, div/mod by zero, and shifts >= 64.
 */
typedef enum {
    UTILITY_EXPR_CHECKED64 = 0,
    UTILITY_EXPR_WRAP32 = 1,
    UTILITY_EXPR_WRAP64_UNSIGNED = 2
} utility_expr_mode_t;

/* --- Configuration Flags --- */
#define UTILITY_EXPR_FLAG_NONE            ((utility_u32_t)0U)
#define UTILITY_EXPR_FLAG_ALLOW_SINGLE_EQ ((utility_u32_t)(1U << 0))

/* --- Non-Fatal Warning Flags (populated in utility_expr_result_t.warn_flags) --- */
#define UTILITY_EXPR_WARN_NONE             ((utility_u32_t)0U)
#define UTILITY_EXPR_WARN_LEGACY_SINGLE_EQ ((utility_u32_t)(1U << 0))

/*
 * Optional Read-Only Variable Resolver Callback.
 *   - Invoked ONLY on active evaluation paths (never in dead short-circuit
 *     branches of &&, ||, or ?:).
 *   - Dead-branch identifiers (e.g. `0 && foo`) succeed even when
 *     `resolve_var == NULL`.
 *   - Non-UTILITY_SUCCESS returns propagate verbatim with identifier coordinates
 *     recorded in `diag`.
 *   - In UTILITY_EXPR_WRAP64_UNSIGNED, `*out_val` converts bit-preservingly to
 *     utility_u64_t.
 */
typedef utility_error_t (*utility_expr_resolve_fn)(
    void *ctx,
    utility_slice_t name,
    utility_i64_t *out_val
);

/*
 * Evaluator Configuration Record.
 *   - `max_depth == 0` selects the default UTILITY_EXPR_MAX_DEPTH (128).
 *   - `max_depth > UTILITY_EXPR_MAX_DEPTH` is rejected fail-closed with
 *     UTILITY_ERR_SEC_BOMB_CAP.
 */
typedef struct {
    utility_expr_mode_t     mode;
    utility_u32_t           flags;
    size_t                  max_depth;
    utility_expr_resolve_fn resolve_var;
    void                   *resolve_ctx;
} utility_expr_cfg_t;

/*
 * Evaluation Result Record (LP64 SysV AMD64 size == 24 bytes, zero padding).
 *
 * Bit-extension contract:
 *   - UTILITY_EXPR_CHECKED64:
 *       `i64` = exact signed 64-bit result;
 *       `u64` = exact 64-bit two's-complement bit pattern of `i64`.
 *   - UTILITY_EXPR_WRAP32:
 *       `i64` = sign-extended 32-bit signed result (-2147483648..2147483647);
 *       `u64` = zero-extended 32-bit bit pattern (0x00000000..0xFFFFFFFF).
 *   - UTILITY_EXPR_WRAP64_UNSIGNED:
 *       `u64` = exact unsigned 64-bit result (0..0xFFFFFFFFFFFFFFFF);
 *       `i64` = portable branch-based two's-complement view of `u64`.
 */
typedef struct {
    utility_i64_t i64;
    utility_u64_t u64;
    utility_u32_t warn_flags;
    utility_u32_t mode_used;
} utility_expr_result_t;

/* Default configuration constructor: CHECKED64, no flags, max_depth=128, NULL resolver. */
utility_expr_cfg_t utility_expr_cfg_default(void);

/*
 * Parse and evaluate an integer expression over non-owning `input` slice.
 *   - `cfg == NULL` uses `utility_expr_cfg_default()`.
 *   - `out` must be non-NULL (returns UTILITY_ERROR_NULL_POINTER otherwise).
 *   - `diag` is optional (may be NULL); on error receives static-lifetime `msg`.
 *   - Ordinary syntax, literal, overflow, or depth errors NEVER trip UTILITY_STATE_FAULT.
 */
utility_error_t utility_expr_eval(
    utility_slice_t input,
    const utility_expr_cfg_t *cfg,
    utility_expr_result_t *out,
    utility_diag_t *diag
);

/*
 * Convenience wrapper returning only the signed 64-bit `i64` result field.
 *   - Explicitly checks `out_val != NULL` (returns UTILITY_ERROR_NULL_POINTER).
 */
utility_error_t utility_expr_eval_i64(
    utility_slice_t input,
    utility_expr_mode_t mode,
    utility_expr_resolve_fn resolve_var,
    void *resolve_ctx,
    utility_i64_t *out_val,
    utility_diag_t *diag
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_EXPR_H */
