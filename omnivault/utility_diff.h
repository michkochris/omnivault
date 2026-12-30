/******************************************************************************
- Filename:    utility_diff.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Bounded Triangular Myers O(ND) Unified Diff
               Generator & Fail-Closed Confined Unified Patch Applier
               (Pure ANSI C89, Zero Direct Heap, Zero I/O, Zero <ctype.h>).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_DIFF_H
#define ARCH_UTILS_UTILITY_DIFF_H

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_security.h"
#include "utility_slice.h"
#include "utility_arena.h"

#ifdef __cplusplus
extern "C" {
#endif

/* --- Hard Security & Resource Caps --- */
#define UTILITY_DIFF_DEFAULT_CONTEXT       ((size_t)3U)
#define UTILITY_DIFF_MAX_CONTEXT           ((size_t)64U)
#define UTILITY_DIFF_DEFAULT_MAX_EDIT_DIST ((size_t)1440U)       /* ~7.92 MiB triangular i32 trace */
#define UTILITY_DIFF_HARD_MAX_EDIT_DIST    ((size_t)2048U)       /* ~16.0 MiB triangular i32 trace */
#define UTILITY_DIFF_DEFAULT_MAX_LINES     ((size_t)100000U)
#define UTILITY_DIFF_HARD_MAX_LINES        ((size_t)0x3FFFFFFFU) /* fits signed utility_i32_t safely */
#define UTILITY_DIFF_DEFAULT_MAX_HUNKS     ((size_t)4096U)
#define UTILITY_DIFF_HARD_MAX_HUNKS        ((size_t)65536U)
#define UTILITY_DIFF_MAX_FUZZ              ((size_t)2U)
#define UTILITY_DIFF_MAX_OFFSET_SEARCH     ((size_t)64U)

/* --- Diff Generator Flags --- */
#define UTILITY_DIFF_NONE                  ((utility_u32_t)0U)

/* --- Patch Applier Flags --- */
#define UTILITY_PATCH_NONE                 ((utility_u32_t)0U)
#define UTILITY_PATCH_DRY_RUN              ((utility_u32_t)(1U << 0))
#define UTILITY_PATCH_ALLOW_PARTIAL        ((utility_u32_t)(1U << 1))

/* --- Patch File Action Kinds --- */
#define UTILITY_DIFF_ACTION_MODIFY         ((utility_u32_t)0U)
#define UTILITY_DIFF_ACTION_CREATE         ((utility_u32_t)1U)
#define UTILITY_DIFF_ACTION_DELETE         ((utility_u32_t)2U)

/*
 * Unified Diff Generator Options (LP64 SysV ABI size == 64 bytes).
 *
 * Defaults via utility_diff_opts_defaults():
 *   - old_label / new_label: {"a", 1} / {"b", 1} if empty when called.
 *   - context_lines:         3 (capped at UTILITY_DIFF_MAX_CONTEXT).
 *   - max_edit_distance:     1440 (~7.92 MiB triangular i32 trace; hard cap 2048).
 *   - max_lines:             100000 (hard cap 0x3FFFFFFF).
 */
typedef struct {
    utility_slice_t old_label;
    utility_slice_t new_label;
    size_t          context_lines;
    size_t          max_edit_distance;
    size_t          max_lines;
    utility_u32_t   flags;
    utility_u32_t   reserved;
} utility_diff_opts_t;

/*
 * Unified Diff Statistics (LP64 SysV ABI size == 56 bytes).
 */
typedef struct {
    size_t        old_lines;
    size_t        new_lines;
    size_t        hunks_emitted;
    size_t        lines_added;
    size_t        lines_deleted;
    size_t        edit_distance;
    utility_u32_t identical;
    utility_u32_t reserved;
} utility_diff_stats_t;

/*
 * Confined Patch Applier Options (LP64 SysV ABI size == 40 bytes).
 *
 * Defaults via utility_patch_opts_defaults():
 *   - strip_components: 0 (-p0)
 *   - max_fuzz:         0 (strict exact context match; hard cap 2)
 *   - max_lines:        100000
 *   - max_hunks:        4096
 *   - flags:            UTILITY_PATCH_NONE
 */
typedef struct {
    size_t        strip_components;
    size_t        max_fuzz;
    size_t        max_lines;
    size_t        max_hunks;
    utility_u32_t flags;
    utility_u32_t reserved;
} utility_patch_opts_t;

/*
 * Confined Patch Result Summary (LP64 SysV ABI size == 56 bytes).
 *
 * Arena & Return Contract:
 *   - Hard failures (invalid args, aliased arenas, binary NUL, malformed patch,
 *     multi-file header, path/symlink escape, overflow, bomb cap, OOM):
 *     rewinds BOTH scratch_arena and out_arena, sets out_patched and out_rejects
 *     to {NULL, 0}, and returns the error code.
 *   - Clean parse with rejected hunks (hunks_rejected > 0):
 *     rewinds scratch_arena ONLY, preserves out_arena for caller inspection, and
 *     returns UTILITY_ERROR_INVALID_INPUT:
 *       * DRY_RUN:       out_patched = {NULL, 0}; out_rejects populated if non-NULL.
 *       * ALLOW_PARTIAL: out_patched (applied hunks) and out_rejects both populated.
 *       * Strict mode:   out_patched = {NULL, 0}; out_rejects populated if non-NULL.
 */
typedef struct {
    utility_slice_t target_path;
    size_t          hunks_total;
    size_t          hunks_applied;
    size_t          hunks_rejected;
    size_t          fuzz_used;
    utility_u32_t   file_action;
    utility_u32_t   reserved;
} utility_patch_result_t;

/* Initialize diff options to hardened Layer 0 defaults. */
void utility_diff_opts_defaults(utility_diff_opts_t *opts);

/* Initialize patch options to hardened Layer 0 defaults. */
void utility_patch_opts_defaults(utility_patch_opts_t *opts);

/*
 * Validate and resolve a patch target path under fail-closed confinement:
 *   1. Fails closed with UTILITY_ERR_SEC_SYMLINK_ESCAPE if symlinks == NULL.
 *      (Callers with no symlinks must pass an initialized empty table.)
 *   2. Rejects empty paths, embedded NUL, backslashes, control chars,
 *      leading '/' BEFORE -pN, trailing '/' (directory target), '//', '.',
 *      and '..' BEFORE -pN with UTILITY_ERR_SEC_TRAVERSAL.
 *   3. Enforces raw_path.len < UTILITY_MAX_PATH_LEN - 2 (2-byte headroom for
 *      the "/_" leaf-symlink probe).
 *   4. Strips strip_components (-pN) leading components (requiring >= 1 left).
 *   5. Re-validates the post-strip path via utility_sec_path_check().
 *   6. Probes every intermediate directory prefix AND the full leaf path
 *      ("<prefix>/_") via utility_sec_symlink_check_entry().
 *   7. Copies the resolved relative path into out_arena.
 */
utility_error_t utility_diff_resolve_target_path(
    utility_slice_t raw_path,
    size_t strip_components,
    const utility_sec_symlink_table_t *symlinks,
    utility_arena_t *out_arena,
    utility_slice_t *out_path,
    utility_diag_t *diag
);

/*
 * Generate a standard unified diff between old_text and new_text.
 *
 * Invariants:
 *   - Rejects scratch_arena == out_arena with UTILITY_ERROR_INVALID_INPUT.
 *   - Rejects embedded NUL bytes (binary content) with UTILITY_ERROR_INVALID_INPUT.
 *   - Compares {content_slice, eol_kind} together during prefix/suffix trimming
 *     and Myers alignment, emitting per-line raw endings (LF / CRLF) and
 *     "\ No newline at end of file" markers for byte-exact round-trip fidelity.
 *   - Identical inputs produce an empty diff slice {NULL, 0} with stats->identical = 1.
 *   - Uses fast paths for pure insert/delete (zero trace allocation) and rejects
 *     |n_mid - m_mid| > max_edit_distance before trace allocation with
 *     UTILITY_ERR_SEC_BOMB_CAP.
 *   - Uses triangular packed utility_i32_t snapshots (<= ~7.92 MiB at default 1440).
 */
utility_error_t utility_diff_unified(
    utility_slice_t old_text,
    utility_slice_t new_text,
    const utility_diff_opts_t *opts,
    utility_arena_t *scratch_arena,
    utility_arena_t *out_arena,
    utility_slice_t *out_diff,
    utility_diff_stats_t *out_stats,
    utility_diag_t *diag
);

/*
 * Parse and apply a single-file unified patch to base_text under fail-closed
 * path and symlink confinement.
 *
 * Invariants:
 *   - Rejects scratch_arena == out_arena with UTILITY_ERROR_INVALID_INPUT.
 *   - Rejects symlinks == NULL with UTILITY_ERR_SEC_SYMLINK_ESCAPE.
 *   - Rejects embedded NUL bytes in base_text or patch_text.
 *   - Strips optional tab-separated timestamps and exempts exact "/dev/null"
 *     (create/delete) before path validation; rejects both sides "/dev/null";
 *     validates both sides on MODIFY and reports resolved +++ path.
 *   - Enforces single-file scope (checking second-file headers only outside
 *     active hunks so removed "-- foo" lines parse cleanly).
 *   - Enforces strict pure-insertion indexing (-0,0 -> idx 0; -K,0 -> idx K),
 *     monotonic non-overlapping hunks, checked decimal math, and minimum-context
 *     guard under fuzz.
 *   - Rewinds out_arena ONLY on hard failures; preserves out_arena on clean-parse
 *     hunk rejections so callers can inspect out_rejects (and out_patched under
 *     ALLOW_PARTIAL).
 */
utility_error_t utility_diff_patch_apply(
    utility_slice_t base_text,
    utility_slice_t patch_text,
    const utility_patch_opts_t *opts,
    const utility_sec_symlink_table_t *symlinks,
    utility_arena_t *scratch_arena,
    utility_arena_t *out_arena,
    utility_slice_t *out_patched,
    utility_slice_t *out_rejects,
    utility_patch_result_t *out_result,
    utility_diag_t *diag
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_DIFF_H */
