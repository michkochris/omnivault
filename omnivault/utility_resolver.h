/******************************************************************************
- Filename:    utility_resolver.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Layer 0 pure ANSI C89 Minimal-Rescue Dependency Resolver and
               Binary-Neutral Little-Endian pkgdeps.bin Companion Store.
               - Zero impact on 560-byte pkginfo.bin ABI
               - Iterative bounded DFS (musl 128 KB thread-stack safe)
               - Full [lower, upper) multi-provider Provides range scan
               - Deterministic 3-stage Matryoshka rescue ordering
               - White-hat Blue/Cyan/White/Gold/Silver thin "->" rendering
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_RESOLVER_H
#define ARCH_UTILS_UTILITY_RESOLVER_H

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_config.h"
#include "utility_tri_pkg.h"

#ifdef __cplusplus
extern "C" {
#endif

/* --- pkgdeps.bin Companion Store Constants --- */
#define UTILITY_PKGDEPS_MAGIC           "AUPD"
#define UTILITY_PKGDEPS_VERSION         1U
#define UTILITY_PKGDEPS_HDR_SIZE        32U
#define UTILITY_PKGDEPS_DEP_REC_SIZE    24U
#define UTILITY_PKGDEPS_PROV_REC_SIZE   24U
#define UTILITY_PKGDEPS_DELIM           '\x1F'
#define UTILITY_PKGDEPS_MAX_RECORDS     500000U
#define UTILITY_PKGDEPS_MAX_PROVIDES    2000000U

/* --- Resolver Hard Bounds (Iterative DFS; zero deep recursion) --- */
#define UTILITY_RESOLVER_DEFAULT_DEPTH  16U
#define UTILITY_RESOLVER_HARD_MAX_DEPTH 32U
#define UTILITY_RESOLVER_MAX_NODES      1024U
#define UTILITY_RESOLVER_MAX_EDGES      4096U

/* --- Resolver Modes (fixed-width uint32_t for omni_guard FFI safety) --- */
#define UTILITY_RESOLVE_MODE_MINIMAL    0U
#define UTILITY_RESOLVE_MODE_FULL       1U
#define UTILITY_RESOLVE_MODE_NONE       2U

/* --- Package Dependency Entry Flags --- */
#define UTILITY_PKGDEP_FLAG_ESSENTIAL   1U
#define UTILITY_PKGDEP_FLAG_HAS_PREDEP  2U

/* --- Resolution Stages (Matryoshka Rescue Ordering) --- */
#define UTILITY_RSTAGE_CORE             0U /* Stage 0: base/libgcc/libc/libstdc++/zlib */
#define UTILITY_RSTAGE_LIBS             1U /* Stage 1: lib* and runtime data packages  */
#define UTILITY_RSTAGE_TARGETS          2U /* Stage 2: requested CLI targets           */

/* --- Resolved Tree Node / Edge Classification --- */
#define UTILITY_RNODE_TARGET            0U
#define UTILITY_RNODE_CORE              1U
#define UTILITY_RNODE_LIB               2U
#define UTILITY_RNODE_DATA              3U
#define UTILITY_RNODE_INSTALLED         4U
#define UTILITY_RNODE_SEEN              5U
#define UTILITY_RNODE_CYCLE             6U
#define UTILITY_RNODE_PRUNED            7U
#define UTILITY_RNODE_UNINDEXED         8U

/* --- Prune / Diagnostic Reason Codes --- */
#define UTILITY_RREASON_NONE            0U
#define UTILITY_RREASON_POLICY_BLOAT    1U
#define UTILITY_RREASON_POLICY_SCRIPT   2U
#define UTILITY_RREASON_RICH_DEP        3U
#define UTILITY_RREASON_DEPTH_LIMIT     4U
#define UTILITY_RREASON_VERSION_FAIL    5U

/*
 * Input record passed by tri-distro indexers when building pkgdeps.bin
 * in lockstep with pkginfo.bin.
 *   deps_packed     : 0x1F-delimited hard runtime dependency clauses (optional)
 *   provides_packed : 0x1F-delimited virtual/soname provides (optional)
 */
typedef struct {
    const char *name;
    const char *deps_packed;
    const char *provides_packed;
    uint32_t    flags;
    uint32_t    reserved;
} utility_pkgdep_input_t;

/*
 * Zero-copy mmap handle for pkgdeps.bin (fixed-width fields only).
 */
typedef struct {
    void          *mapped;
    size_t         mapped_size;
    uint32_t       version;
    uint32_t       distro_id;
    uint32_t       pkginfo_count;
    uint32_t       dep_count;
    uint32_t       prov_count;
    uint32_t       str_pool_bytes;
    uint32_t       deps_offset;
    uint32_t       provs_offset;
    uint32_t       pool_offset;
    uint32_t       reserved;
} utility_pkgdeps_store_t;

/*
 * Resolver configuration options (fixed-width integers for C/C++ ABI stability).
 */
typedef struct {
    uint32_t mode;               /* UTILITY_RESOLVE_MODE_MINIMAL / FULL / NONE */
    uint32_t max_depth;          /* 0 -> default 16; clamped to HARD_MAX_DEPTH */
    int32_t  skip_installed;     /* 1 = short-circuit installed nodes          */
    int32_t  strict_deps;        /* 1 = fail on unindexed / version mismatch   */
    int32_t  include_core_floor; /* 1 = retain core runtime libs (libc/libgcc) */
    int32_t  show_pruned;        /* 1 = include [PRUNED] lines in tree output  */
} utility_resolver_opts_t;

/*
 * Single concrete package scheduled for download/extraction in the staged plan.
 */
typedef struct {
    char     name[UTILITY_PKG_NAME_MAX];
    char     version[UTILITY_PKG_VER_MAX];
    char     arch[UTILITY_PKG_ARCH_MAX];
    uint32_t stage;              /* UTILITY_RSTAGE_CORE / LIBS / TARGETS       */
    uint32_t stage0_rank;        /* Deterministic Stage 0 internal priority    */
    uint32_t kind;               /* UTILITY_RNODE_TARGET / CORE / LIB / DATA   */
    uint32_t depth;
} utility_resolve_pkg_t;

/*
 * Single display event recorded during iterative DFS for thin "->" tree output.
 */
typedef struct {
    char     name[UTILITY_PKG_NAME_MAX];
    char     version[UTILITY_PKG_VER_MAX];
    char     via_virtual[UTILITY_PKG_NAME_MAX];
    char     constraint[64];
    uint32_t depth;
    uint32_t status;             /* UTILITY_RNODE_*                            */
    uint32_t reason;             /* UTILITY_RREASON_*                          */
    uint32_t stage;              /* UTILITY_RSTAGE_*                           */
} utility_resolve_edge_t;

/*
 * Complete resolution output (staged install order + display tree + counters).
 * Must be released with utility_resolver_plan_free().
 */
typedef struct {
    utility_resolve_pkg_t  *install_order;
    size_t                  install_count;
    size_t                  install_cap;
    utility_resolve_edge_t *tree_edges;
    size_t                  tree_count;
    size_t                  tree_cap;
    uint32_t                distro_id;
    uint32_t                mode;
    uint32_t                pruned_count;
    uint32_t                installed_count;
    uint32_t                cycle_count;
    uint32_t                seen_count;
    uint32_t                unindexed_count;
    uint32_t                stage0_count;
    uint32_t                stage1_count;
    uint32_t                stage2_count;
} utility_resolve_plan_t;

/* ============================================================================
 * 1. Binary-Neutral LE pkgdeps.bin Companion Store API
 * ========================================================================== */

/*
 * Atomically write <path>.tmp -> rename(<path>) with canonical LE encoding,
 * unsigned-byte sorted package & Provides tables, and header distro_id +
 * pkginfo_count consistency stamps.
 */
utility_error_t utility_pkgdeps_write_atomic(
    const char *path,
    uint32_t distro_id,
    uint32_t pkginfo_count,
    const utility_pkgdep_input_t *entries,
    size_t count
);

/*
 * Open and validate pkgdeps.bin via read-only mmap.
 * Fails closed with UTILITY_ERR_PROTOCOL on bad magic/version/distro mismatch
 * or UTILITY_ERR_TRUNCATED on truncated tables/pool.
 * Pass expected_pkginfo_count == 0xFFFFFFFFU to skip pkginfo_count check.
 */
utility_error_t utility_pkgdeps_open(
    utility_pkgdeps_store_t *store,
    const char *path,
    uint32_t expected_distro_id,
    uint32_t expected_pkginfo_count
);

void utility_pkgdeps_close(utility_pkgdeps_store_t *store);

/*
 * O(log N) unsigned-byte lookup of a concrete package's 0x1F-delimited deps.
 * Returns UTILITY_SUCCESS if found, UTILITY_ERR_NOT_FOUND otherwise.
 */
utility_error_t utility_pkgdeps_find_deps(
    const utility_pkgdeps_store_t *store,
    const char *pkg_name,
    const char **out_deps,
    size_t *out_deps_len,
    uint32_t *out_flags
);

/*
 * O(log N) lower_bound + full contiguous [out_lower, out_upper) range scan
 * for all concrete providers of virtual_name (virtual package or soname).
 * Returns UTILITY_SUCCESS when at least one provider exists, else UTILITY_ERR_NOT_FOUND.
 */
utility_error_t utility_pkgdeps_find_provides_range(
    const utility_pkgdeps_store_t *store,
    const char *virtual_name,
    size_t *out_lower,
    size_t *out_upper
);

/*
 * Read a single provider entry at index idx in [0, store->prov_count).
 * Validates pool bounds on every access.
 */
utility_error_t utility_pkgdeps_get_provide(
    const utility_pkgdeps_store_t *store,
    size_t idx,
    const char **out_provider,
    size_t *out_provider_len,
    const char **out_ver,
    size_t *out_ver_len
);

/* ============================================================================
 * 2. Pure C89 Iterative Minimal-Rescue Resolver API
 * ========================================================================== */

/* Initialize resolver options with safe minimal-rescue defaults */
void utility_resolver_opts_init(utility_resolver_opts_t *opts);

/* Release all heap memory owned by a utility_resolve_plan_t */
void utility_resolver_plan_free(utility_resolve_plan_t *plan);

/*
 * Resolve target package names into a deterministic 3-stage rescue plan and
 * thin "->" dependency tree using iterative bounded DFS.
 */
utility_error_t utility_resolver_resolve(
    const utility_tri_cfg_t *cfg,
    utility_distro_id_t distro,
    const char *const *targets,
    size_t target_count,
    const utility_resolver_opts_t *opts,
    utility_resolve_plan_t *out_plan
);

/* ============================================================================
 * 3. White-Hat Output Renderers (Blue/Cyan/White/Gold/Silver, thin "->")
 * ========================================================================== */

void utility_resolver_print_tree(
    const utility_ui_theme_t *theme,
    const utility_resolve_plan_t *plan,
    FILE *out
);

void utility_resolver_print_plan(
    const utility_ui_theme_t *theme,
    const utility_resolve_plan_t *plan,
    const char *target_root,
    FILE *out
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_RESOLVER_H */
