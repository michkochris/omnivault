/******************************************************************************
- Filename:    utility_regex.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Bounded Pike VM (Thompson NFA) Regex Engine with
               Capture Registers, BRE-to-ERE Translator, and Literal Fast Path
               (Pure ANSI C89, Zero Direct Heap, Zero I/O, Zero <ctype.h>).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_REGEX_H
#define ARCH_UTILS_UTILITY_REGEX_H

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_security.h"
#include "utility_slice.h"
#include "utility_arena.h"

#ifdef __cplusplus
extern "C" {
#endif

/* --- Hard Security & ReDoS Caps --- */
#define UTILITY_REGEX_MAX_PATTERN_LEN   ((size_t)16384U)
#define UTILITY_REGEX_MAX_INSNS         ((size_t)4096U)
#define UTILITY_REGEX_MAX_CLASSES       ((size_t)256U)
#define UTILITY_REGEX_MAX_GROUPS        ((size_t)16U)  /* $0 + up to 15 (...) groups */
#define UTILITY_REGEX_MAX_CAPTURE_GROUPS ((size_t)15U)
#define UTILITY_REGEX_MAX_SLOTS         ((size_t)32U)  /* 2 * UTILITY_REGEX_MAX_GROUPS */
#define UTILITY_REGEX_MAX_PARSE_DEPTH   ((size_t)64U)
#define UTILITY_REGEX_DEFAULT_MAX_STEPS ((size_t)1000000U)

/* --- Compile & Match Flags --- */
#define UTILITY_REGEX_NONE      ((utility_u32_t)0U)
#define UTILITY_REGEX_ICASE     ((utility_u32_t)(1U << 0))
#define UTILITY_REGEX_MULTILINE ((utility_u32_t)(1U << 1))
#define UTILITY_REGEX_DOTALL    ((utility_u32_t)(1U << 2))
#define UTILITY_REGEX_NOSUB     ((utility_u32_t)(1U << 3))

/* --- Internal Bytecode Instruction (Compact 12B) --- */
typedef struct {
    unsigned char op;
    unsigned char ch;
    utility_u16_t class_idx;
    utility_u32_t x;
    utility_u32_t y;
} utility_regex_insn_t;

/*
 * Immutable Compiled Regex Pattern.
 *
 * Ownership contract:
 *   - All bytecode (`insns`) and character-class bitmaps (`classes`) live in
 *     the caller-provided `utility_arena_t` passed to `utility_regex_compile()`.
 *   - Safe to share across nested calls and multiple threads after compilation.
 */
typedef struct {
    const utility_regex_insn_t *insns;
    size_t                      insn_count;
    const unsigned char        *classes;      /* class_count * 32-byte ASCII bitmaps */
    size_t                      class_count;
    size_t                      capture_count;/* 0..15 explicit (...) groups */
    size_t                      slot_count;   /* 0 if NOSUB, else 2 * (capture_count + 1) */
    utility_u32_t               flags;
    unsigned char               has_prefix;   /* 1 iff unconditional leading literal byte */
    unsigned char               prefix_byte;
    unsigned char               prefix_icase;
    unsigned char               reserved_pad;
} utility_regex_t;

/*
 * Caller-Owned Mutable Scratch Context for Pike VM Execution.
 *
 * Memory accounting:
 *   - Allocated proportionally to `re->insn_count` and `re->slot_count` from
 *     the caller's `scratch_arena` using checked `utility_sec_mul_size()`.
 *   - Typical pattern (64 insns, 8 slots): ~12 KiB on LP64.
 *   - Worst-case pattern (4096 insns, 32 slots, without NOSUB): ~2.2 MiB on LP64.
 *   - With UTILITY_REGEX_NOSUB: ~128 KiB even at max 4096 insns.
 */
typedef struct {
    const utility_regex_t *re;
    utility_u32_t         *clist_pc;
    utility_u32_t         *nlist_pc;
    size_t                *clist_caps;
    size_t                *nlist_caps;
    utility_u32_t         *gen;
    utility_u32_t         *eps_a;
    size_t                *eps_b;
    unsigned char         *eps_kind;
    size_t                 eps_cap;
    size_t                 insn_count;
    size_t                 slot_count;
    utility_u32_t          step_gen;
    size_t                 step_count;
    size_t                 max_steps;
} utility_regex_ctx_t;

/*
 * Match Result Record (LP64 SysV AMD64 size == 280 bytes).
 *
 * Layout:
 *   - `group_count`: number of populated groups (1 + capture_count, max 16; 0 on no-match).
 *   - `groups[0]`: full match ($0); `groups[1..15]`: capturing groups ($1..$15).
 *   - `present[i]`: 1 if group i participated in the match, else 0 (`groups[i]` is {NULL, 0}).
 */
typedef struct {
    size_t          group_count;
    utility_slice_t groups[UTILITY_REGEX_MAX_GROUPS];
    unsigned char   present[UTILITY_REGEX_MAX_GROUPS];
} utility_regex_match_t;

/*
 * Compile an ERE pattern into immutable Pike VM bytecode inside `arena`.
 * - Rejects > 15 capturing groups, nested {m,n} bytecode bombs (> 4096 insns),
 *   and parse nesting > 64 with UTILITY_ERR_SEC_BOMB_CAP.
 * - Rewinds `arena` to its pre-compile mark on failure (zero orphaned bytes).
 */
utility_error_t utility_regex_compile(
    utility_regex_t *re,
    utility_slice_t pattern,
    utility_u32_t flags,
    utility_arena_t *arena,
    utility_diag_t *diag
);

/*
 * Translate POSIX BRE pattern into ERE inside `arena`:
 * - Escapes bare (, ), +, ?, |, {, } outside [...].
 * - Unescapes \(, \), \+, \?, \|, \{, \} outside [...].
 * - Preserves \\( (escaped backslash + literal '(' -> "\\\(") and [...] verbatim.
 */
utility_error_t utility_regex_bre_to_ere(
    utility_slice_t bre,
    utility_arena_t *arena,
    utility_slice_t *out_ere,
    utility_diag_t *diag
);

/*
 * Initialize per-match scratch context from `scratch_arena`.
 * - `max_steps == 0` selects UTILITY_REGEX_DEFAULT_MAX_STEPS (1,000,000).
 */
utility_error_t utility_regex_ctx_init(
    utility_regex_ctx_t *ctx,
    const utility_regex_t *re,
    utility_arena_t *scratch_arena,
    size_t max_steps
);

/*
 * Unanchored leftmost-first Pike VM search starting at `start_offset`.
 * - Rejects `start_offset > input.len` with UTILITY_ERROR_INVALID_INPUT.
 * - Allows zero-length epsilon matches at `start_offset == input.len`.
 * - Evaluates ^, $, \b, \B against the full `input` buffer.
 * - `out_match` and `diag` may be NULL.
 */
utility_error_t utility_regex_search(
    const utility_regex_t *re,
    utility_regex_ctx_t *ctx,
    utility_slice_t input,
    size_t start_offset,
    int *out_matched,
    utility_regex_match_t *out_match,
    utility_diag_t *diag
);

/*
 * Start-anchored Pike VM match at `start_offset` (does NOT require matching to
 * end-of-input unless the pattern ends with `$`).
 * - Rejects `start_offset > input.len` with UTILITY_ERROR_INVALID_INPUT.
 * - Evaluates ^, $, \b, \B against the full `input` buffer.
 */
utility_error_t utility_regex_match_anchored(
    const utility_regex_t *re,
    utility_regex_ctx_t *ctx,
    utility_slice_t input,
    size_t start_offset,
    int *out_matched,
    utility_regex_match_t *out_match,
    utility_diag_t *diag
);

/*
 * Fixed-string fast path (supports UTILITY_REGEX_ICASE).
 * - Rejects `start_offset > haystack.len` with UTILITY_ERROR_INVALID_INPUT.
 * - Empty `needle` matches a zero-length slice at `start_offset`.
 */
utility_error_t utility_regex_find_literal(
    utility_slice_t haystack,
    utility_slice_t needle,
    utility_u32_t flags,
    size_t start_offset,
    int *out_found,
    utility_slice_t *out_match
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_REGEX_H */
