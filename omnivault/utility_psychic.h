/******************************************************************************
- Filename:    utility_psychic.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Layer 0 Pure ANSI C89 Tri-Distro Root, Usr-Merge, Dynamic
               Linker & Pure-C89 ELF32/ELF64 Integrity Engine ("doctor"),
               preserving legacy runepkg multi-arch/prophecy compatibility.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef UTILITY_PSYCHIC_H
#define UTILITY_PSYCHIC_H

#include "utility_portable.h"
#include "utility_defensive.h"
#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * 1. Tri-Distro Root & ELF Integrity Engine ("doctor") Public ABI
 * ========================================================================== */

/* Target Distro Profile IDs (fixed-width uint32_t for C/C++ ABI stability) */
#define UTILITY_PSYCHIC_DISTRO_AUTO  0U
#define UTILITY_PSYCHIC_DISTRO_DEB   1U
#define UTILITY_PSYCHIC_DISTRO_RPM   2U
#define UTILITY_PSYCHIC_DISTRO_ARCH  3U
#define UTILITY_PSYCHIC_DISTRO_MUSL  4U

/* Scan / Repair Option Flags (bitmask in uint32_t) */
#define UTILITY_PSYCHIC_FLAG_FIX         (1U << 0)
#define UTILITY_PSYCHIC_FLAG_MERGE_SPLIT (1U << 1)
#define UTILITY_PSYCHIC_FLAG_CHECK_ELF   (1U << 2)
#define UTILITY_PSYCHIC_FLAG_CHECK_DB    (1U << 3)
#define UTILITY_PSYCHIC_FLAG_ALLOW_LIVE  (1U << 4)
#define UTILITY_PSYCHIC_FLAG_STRICT      (1U << 5)
#define UTILITY_PSYCHIC_FLAG_QUIET       (1U << 6)

/* Bounded Traversal Defaults */
#define UTILITY_PSYCHIC_DEFAULT_MAX_ENTRIES 8192U
#define UTILITY_PSYCHIC_HARD_MAX_ENTRIES    65536U

/*
 * Options struct (zero implicit padding on both ILP32 and LP64):
 *   ILP32: 4 + 4 + 4 + 4 + 4 = 20 bytes
 *   LP64:  8 + 4 + 4 + 4 + 4 = 24 bytes
 */
typedef struct {
    const char *root_dir;
    uint32_t    distro_id;
    uint32_t    flags;
    uint32_t    max_entries;
    uint32_t    reserved;
} utility_psychic_opts_t;

/*
 * Deterministic scan & repair summary report (16 x uint32_t = 64 bytes).
 */
typedef struct {
    uint32_t detected_distro;
    uint32_t issues_found;
    uint32_t issues_fixed;
    uint32_t warnings;
    uint32_t fatal_errors;
    uint32_t abs_links_found;
    uint32_t dangling_links;
    uint32_t escaping_links;
    uint32_t split_brain_dirs;
    uint32_t elf_scanned;
    uint32_t elf_bad_interp;
    uint32_t soname_missing;
    uint32_t soname_created;
    uint32_t needed_missing;
    uint32_t perm_issues;
    uint32_t db_drift_count;
} utility_psychic_report_t;

/* Strict ANSI C89 compile-time layout assertions */
typedef char utility_check_psychic_opts_size_[
    (sizeof(utility_psychic_opts_t) == (sizeof(const char *) + 4U * sizeof(uint32_t))) ? 1 : -1
];
typedef char utility_check_psychic_report_size_[
    (sizeof(utility_psychic_report_t) == (16U * sizeof(uint32_t))) ? 1 : -1
];

/* Initialize options with safe read-only defaults (root_dir = "/", AUTO) */
void utility_psychic_opts_init(utility_psychic_opts_t *opts);

/* Return canonical lowercase name for UTILITY_PSYCHIC_DISTRO_* */
const char *utility_psychic_distro_name(uint32_t distro_id);

/*
 * Scan target root (read-only unless UTILITY_PSYCHIC_FLAG_FIX is set in opts).
 * Exit codes:
 *   0 = healthy (or all repairable issues fixed under --fix)
 *   1 = repairable issues detected (read-only) or warnings under --strict
 *   2 = fatal error, unconfined root, split-brain refusal, or live-root refusal
 */
int utility_psychic_scan(
    const utility_psychic_opts_t *opts,
    utility_psychic_report_t *out_report
);

/*
 * Repair target root (enables UTILITY_PSYCHIC_FLAG_FIX on an internal copy of
 * opts, enforcing root confinement, dual live-root latch, and live "/" ban on
 * UTILITY_PSYCHIC_FLAG_MERGE_SPLIT). Returns 0, 1, or 2.
 */
int utility_psychic_repair(
    const utility_psychic_opts_t *opts,
    utility_psychic_report_t *out_report
);

/*
 * Shared single-source CLI entrypoint for `arch-utils doctor`,
 * `arch-utils <deb|rpm|arch> doctor`, and Layer 1 `omnivault doctor`.
 */
int utility_psychic_cmd_doctor(
    uint32_t default_distro_id,
    const char *pre_root,
    int pre_allow_live,
    int argc,
    char **argv
);

/* ============================================================================
 * 2. Preserved Legacy Multi-Arch & Prophecy APIs (runepkg Compatibility)
 * ========================================================================== */

#define UTILITY_ARCH_AMD64   "amd64"
#define UTILITY_ARCH_ARM64   "arm64"
#define UTILITY_ARCH_RISCV64 "riscv64"
#define UTILITY_ARCH_ARMHF   "armhf"
#define UTILITY_ARCH_I386    "i386"

typedef enum {
    UTILITY_MA_NONE = 0,
    UTILITY_MA_SAME,
    UTILITY_MA_FOREIGN,
    UTILITY_MA_ALLOWED,
    UTILITY_MA_NO
} utility_multiarch_mode_t;

typedef struct {
    char *deb_arch;
    char *gnu_triplet;
    char *gcc_bin;
    char *sysroot_path;
} utility_target_spec_t;

const char *utility_psychic_normalize_deb_arch(const char *arch);
int utility_psychic_parse_target_arch(const char *raw_target_arch, utility_target_spec_t *out_spec);
int utility_psychic_parse_qualifier(const char *pkg_spec, char **out_pkg_name, char **out_qualifier);
const char *utility_psychic_resolve_dependency_arch(const char *target_arch,
                                                    const char *host_arch,
                                                    const char *qualifier,
                                                    utility_multiarch_mode_t pkg_ma_mode);
int utility_psychic_is_multiarch_satisfied(const char *candidate_arch,
                                            utility_multiarch_mode_t candidate_ma_mode,
                                            const char *qualifier,
                                            const char *target_arch,
                                            const char *host_arch);
int utility_psychic_detect_target_arch(const char *sysroot_path, char *arch_buf, size_t buf_sz);
void utility_psychic_anchor_dynamic_linker(const char *sysroot_path, const char *deb_arch, const char *gnu_triplet);
int utility_psychic_resolve_virtual(const char *virtual_pkg, char *concrete_buf, size_t buf_sz);
int utility_psychic_guard_protected_symlink(const char *path);
int utility_psychic_check_fhs_symlinks(const char *sysroot);
int utility_psychic_prophesy_missing_package(const char *sysroot_path,
                                              const char *missing_item,
                                              const char *deb_arch,
                                              char *out_pkg_buf,
                                              size_t buf_sz);
int utility_psychic_reconcile_ld_symlink(const char *sysroot);
int utility_psychic_prophecy_check(const char *sysroot_path, const char *target_arch);
void utility_psychic_free_target_spec(utility_target_spec_t *spec);
utility_multiarch_mode_t utility_psychic_parse_multiarch_mode(const char *ma_field);
int utility_psychic_inject_matryoshka_essentials(const char **pkg_names_in, int count_in, char ***pkg_names_out, int *count_out);

#ifdef __cplusplus
}
#endif

#endif /* UTILITY_PSYCHIC_H */
