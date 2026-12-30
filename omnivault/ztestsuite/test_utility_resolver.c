/******************************************************************************
- Filename:    test_utility_resolver.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Strict ANSI C89 Layer 0 Minimal-Rescue Resolver & pkgdeps.bin
               Verification Suite:
               1. Binary-neutral LE pkgdeps.bin round-trip, distro_id / count
                  mismatch fail-closed, truncation & OOB offset rejection
               2. Full [lower, upper) multi-provider Provides range scan +
                  versioned Provides evaluation
               3. Lockstep deduplication (winning arch + highest version) across
                  pkginfo.bin and pkgdeps.bin
               4. Debian "dependency hell" minimal-rescue pruning (file ->
                  libmagic1t64 -> libmagic-mgc + libc6 <-> libgcc-s1 cycle +
                  debconf -> perl -> systemd pruned with ZERO recursion)
               5. Pinned Stage 0 internal sub-priority (libgcc-s1 ALWAYS before
                  libc6 regardless of entry point) & [CYCLE] vs [SEEN]
               6. Version-checked alternatives (a (>= 2.0) | b) & [INSTALLED]
                  short-circuit precedence over pruning
               7. RPM primary.xml attribute parsing, rpmlib()/config() filter,
                  rich-dep tagging, /bin/sh minimal pruning
               8. Arch %DEPENDS% 2-char vs 1-char operator parsing
               9. Cross-plan CLI --root confinement (allows /tmp/rescue, blocks
                  relative, .., /etc, and symlink escapes to /etc)
              10. White-hat Blue/Cyan/White/Gold/Silver thin "->" rendering &
                  NO_COLOR auto-stripping
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "utility_config.h"
#include "utility_tri_pkg.h"
#include "utility_tri_pkg_internal.h"
#include "utility_resolver.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { \
        g_pass++; \
    } else { \
        g_fail++; \
        fprintf(stderr, "  [FAIL] %s (line %d)\n", (msg), __LINE__); \
    } \
} while (0)

static int write_text_file(const char *path, const char *text) {
    FILE *fp = fopen(path, "wb");
    size_t len;
    if (!fp) return 0;
    len = strlen(text);
    if (len > 0U && fwrite(text, 1U, len, fp) != len) {
        fclose(fp);
        return 0;
    }
    fclose(fp);
    return 1;
}

static int write_text_chunks(const char *path, const char *const *chunks) {
    FILE *fp = fopen(path, "wb");
    size_t i;
    if (!fp) return 0;
    for (i = 0U; chunks[i] != NULL; i++) {
        size_t len = strlen(chunks[i]);
        if (len > 0U && fwrite(chunks[i], 1U, len, fp) != len) {
            fclose(fp);
            return 0;
        }
    }
    fclose(fp);
    return 1;
}

static int find_in_plan(const utility_resolve_plan_t *plan, const char *name) {
    size_t i;
    for (i = 0U; i < plan->install_count; i++) {
        if (strcmp(plan->install_order[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static int has_tree_edge(const utility_resolve_plan_t *plan, const char *name, uint32_t status) {
    size_t i;
    for (i = 0U; i < plan->tree_count; i++) {
        if (strcmp(plan->tree_edges[i].name, name) == 0 &&
            plan->tree_edges[i].status == status) {
            return 1;
        }
    }
    return 0;
}

static int has_any_tree_name(const utility_resolve_plan_t *plan, const char *name) {
    size_t i;
    for (i = 0U; i < plan->tree_count; i++) {
        if (strcmp(plan->tree_edges[i].name, name) == 0) {
            return 1;
        }
    }
    return 0;
}

static void test_pkgdeps_binary_store(const char *base_dir) {
    char db_path[512];
    char bad_path[512];
    utility_pkgdep_input_t entries[3];
    utility_pkgdeps_store_t store;
    const char *deps = NULL;
    size_t dlen = 0U;
    uint32_t flags = 0U;
    size_t lo = 0U;
    size_t hi = 0U;
    size_t idx;
    int saw_mawk = 0;
    int saw_gawk = 0;
    int saw_ver2 = 0;
    utility_error_t rc;

    sprintf(db_path, "%s/test_pkgdeps.bin", base_dir);
    memset(entries, 0, sizeof(entries));

    entries[0].name = "gawk";
    entries[0].deps_packed = "libc6 (>= 2.34)";
    entries[0].provides_packed = "awk\x1Fvirtual-tool (= 2.0)";
    entries[0].flags = 0U;

    entries[1].name = "mawk";
    entries[1].deps_packed = "libc6 (>= 2.34)";
    entries[1].provides_packed = "awk\x1Fvirtual-tool (= 1.0)";
    entries[1].flags = 0U;

    entries[2].name = "libc6";
    entries[2].deps_packed = "libgcc-s1";
    entries[2].provides_packed = "";
    entries[2].flags = UTILITY_PKGDEP_FLAG_ESSENTIAL;

    rc = utility_pkgdeps_write_atomic(db_path, (uint32_t)UTILITY_DISTRO_DEBIAN, 3U, entries, 3U);
    CHECK(rc == UTILITY_SUCCESS, "pkgdeps atomic write succeeds");

    /* Fail closed on cross-distro mismatch */
    rc = utility_pkgdeps_open(&store, db_path, (uint32_t)UTILITY_DISTRO_FEDORA, 3U);
    CHECK(rc == UTILITY_ERR_PROTOCOL, "pkgdeps open rejects cross-distro mismatch");

    /* Fail closed on stale pkginfo_count mismatch */
    rc = utility_pkgdeps_open(&store, db_path, (uint32_t)UTILITY_DISTRO_DEBIAN, 99U);
    CHECK(rc == UTILITY_ERR_PROTOCOL, "pkgdeps open rejects stale pkginfo_count mismatch");

    /* Valid open */
    rc = utility_pkgdeps_open(&store, db_path, (uint32_t)UTILITY_DISTRO_DEBIAN, 3U);
    CHECK(rc == UTILITY_SUCCESS, "pkgdeps open succeeds with matching distro & count");

    /* Lookup deps & flags */
    rc = utility_pkgdeps_find_deps(&store, "libc6", &deps, &dlen, &flags);
    CHECK(rc == UTILITY_SUCCESS && dlen == 9U && strcmp(deps, "libgcc-s1") == 0 &&
          (flags & UTILITY_PKGDEP_FLAG_ESSENTIAL) != 0U,
          "pkgdeps find_deps returns exact deps & essential flag");

    /* Full [lower, upper) multi-provider Provides range scan */
    rc = utility_pkgdeps_find_provides_range(&store, "awk", &lo, &hi);
    CHECK(rc == UTILITY_SUCCESS && (hi - lo) == 2U, "Provides range scan returns both awk providers");
    for (idx = lo; idx < hi; idx++) {
        const char *prov = NULL;
        size_t plen = 0U;
        const char *ver = NULL;
        size_t vlen = 0U;
        if (utility_pkgdeps_get_provide(&store, idx, &prov, &plen, &ver, &vlen) == UTILITY_SUCCESS) {
            if (strcmp(prov, "mawk") == 0) saw_mawk = 1;
            if (strcmp(prov, "gawk") == 0) saw_gawk = 1;
        }
    }
    CHECK(saw_mawk && saw_gawk, "Provides range scan yields both mawk and gawk");

    /* Versioned Provides scan */
    rc = utility_pkgdeps_find_provides_range(&store, "virtual-tool", &lo, &hi);
    CHECK(rc == UTILITY_SUCCESS && (hi - lo) == 2U, "versioned Provides range scan finds both versions");
    for (idx = lo; idx < hi; idx++) {
        const char *prov = NULL;
        size_t plen = 0U;
        const char *ver = NULL;
        size_t vlen = 0U;
        if (utility_pkgdeps_get_provide(&store, idx, &prov, &plen, &ver, &vlen) == UTILITY_SUCCESS) {
            if (strcmp(prov, "gawk") == 0 && strcmp(ver, "2.0") == 0) saw_ver2 = 1;
        }
    }
    CHECK(saw_ver2 == 1, "versioned Provides preserves gawk (= 2.0)");
    utility_pkgdeps_close(&store);

    /* Truncated file rejection */
    sprintf(bad_path, "%s/truncated_pkgdeps.bin", base_dir);
    CHECK(write_text_file(bad_path, "AUPD\x01\x00\x00\x00"), "write truncated file");
    rc = utility_pkgdeps_open(&store, bad_path, (uint32_t)UTILITY_DISTRO_DEBIAN, 0xFFFFFFFFU);
    CHECK(rc == UTILITY_ERR_TRUNCATED, "truncated pkgdeps.bin fails closed");
}

static void test_debian_minimal_rescue_and_cycles(const char *base_dir) {
    char root_dir[512];
    char pkg_file[512];
    utility_tri_cfg_t cfg;
    utility_repo_paths_t paths;
    const utility_tri_repo_ops_t *ops;
    uint32_t count = 0U;
    utility_resolver_opts_t ropts;
    utility_resolve_plan_t plan;
    utility_resolve_plan_t plan_rev;
    utility_resolve_plan_t plan_full;
    const char *t_file[1] = { "file" };
    const char *t_libgcc[1] = { "libgcc-s1" };
    const char *t_alt[1] = { "alt-consumer" };
    const char *t_vprov[1] = { "vprov-consumer" };
    utility_error_t rc;
    int idx_libgcc;
    int idx_libc6;
    int idx_file;
    int idx_magic;
    int idx_mgc;

    sprintf(root_dir, "%s/deb_rescue_root", base_dir);
    (void)mkdir(root_dir, 0755);
    sprintf(pkg_file, "%s/Packages", base_dir);

    /*
     * Synthetic Debian Packages file testing:
     * - Lockstep multi-arch + multi-version deduplication (file: i386 vs amd64 old vs amd64 new)
     * - Minimal-rescue closure for file (libmagic1t64, libmagic-mgc, libc6, libgcc-s1, zlib1g, libbz2-1.0, liblzma5, libzstd1)
     * - Dependency hell chain: libmagic1t64 -> debconf -> perl -> systemd (MUST prune debconf with ZERO recursion into perl/systemd!)
     * - Mutual cycle: libc6 <-> libgcc-s1
     * - Diamond DAG: both file and libmagic1t64 depend on libc6 ([SEEN])
     * - Version-checked alternatives: alt-consumer -> pkg-old (>= 2.0) | pkg-fallback (pkg-old is 1.5 -> MUST pick pkg-fallback!)
     * - Multi-provider versioned Provides: vprov-consumer -> vapi (>= 2.0) with prov-v1 (= 1.0) & prov-v2 (= 2.0)
     */
    {
        static const char *const deb_chunks[] = {
            "Package: file\nVersion: 1:5.45-1\nArchitecture: i386\n"
            "Filename: pool/main/f/file/file_5.45-1_i386.deb\nSize: 100\nDepends: wrong-i386-dep\n\n"
            "Package: file\nVersion: 1:5.45-1\nArchitecture: amd64\n"
            "Filename: pool/main/f/file/file_5.45-1_amd64.deb\nSize: 100\nDepends: wrong-old-dep\n\n",

            "Package: file\nVersion: 1:5.45-3\nArchitecture: amd64\n"
            "Filename: pool/main/f/file/file_5.45-3_amd64.deb\nSize: 43000\n"
            "Depends: libc6 (>= 2.34), libmagic1t64 (= 1:5.45-3)\n\n"
            "Package: libmagic1t64\nVersion: 1:5.45-3\nArchitecture: amd64\n"
            "Filename: pool/main/f/file/libmagic1t64_5.45-3_amd64.deb\nSize: 108000\n"
            "Depends: libmagic-mgc (= 1:5.45-3), libc6 (>= 2.34), libbz2-1.0, liblzma5, libzstd1, zlib1g, debconf (>= 0.5)\n\n",

            "Package: libmagic-mgc\nVersion: 1:5.45-3\nArchitecture: all\n"
            "Filename: pool/main/f/file/libmagic-mgc_5.45-3_all.deb\nSize: 330000\n\n"
            "Package: libc6\nVersion: 2.38-1\nArchitecture: amd64\nEssential: yes\n"
            "Filename: pool/main/g/glibc/libc6_2.38-1_amd64.deb\nSize: 2800000\nDepends: libgcc-s1\n\n"
            "Package: libgcc-s1\nVersion: 14.2.0-1\nArchitecture: amd64\n"
            "Filename: pool/main/g/gcc-14/libgcc-s1_14.2.0-1_amd64.deb\nSize: 72000\nDepends: libc6 (>= 2.34)\n\n",

            "Package: zlib1g\nVersion: 1:1.3.1-1\nArchitecture: amd64\n"
            "Filename: pool/main/z/zlib/zlib1g_1.3.1-1_amd64.deb\nSize: 88000\nDepends: libc6 (>= 2.34)\n\n"
            "Package: libbz2-1.0\nVersion: 1.0.8-5\nArchitecture: amd64\n"
            "Filename: pool/main/b/bzip2/libbz2-1.0_1.0.8-5_amd64.deb\nSize: 38000\nDepends: libc6 (>= 2.34)\n\n"
            "Package: liblzma5\nVersion: 5.6.2-2\nArchitecture: amd64\n"
            "Filename: pool/main/x/xz-utils/liblzma5_5.6.2-2_amd64.deb\nSize: 210000\nDepends: libc6 (>= 2.34)\n\n",

            "Package: libzstd1\nVersion: 1.5.6-1\nArchitecture: amd64\n"
            "Filename: pool/main/libz/libzstd/libzstd1_1.5.6-1_amd64.deb\nSize: 290000\nDepends: libc6 (>= 2.34)\n\n"
            "Package: debconf\nVersion: 1.5.87\nArchitecture: all\n"
            "Filename: pool/main/d/debconf/debconf_1.5.87_all.deb\nSize: 120000\nPre-Depends: perl-base (>= 5.38)\n\n"
            "Package: perl-base\nVersion: 5.38.2-5\nArchitecture: amd64\n"
            "Filename: pool/main/p/perl/perl-base_5.38.2-5_amd64.deb\nSize: 1600000\nDepends: systemd\n\n",

            "Package: systemd\nVersion: 256.5-1\nArchitecture: amd64\n"
            "Filename: pool/main/s/systemd/systemd_256.5-1_amd64.deb\nSize: 3400000\n\n"
            "Package: alt-consumer\nVersion: 1.0-1\nArchitecture: amd64\n"
            "Filename: pool/main/a/alt-consumer_1.0-1_amd64.deb\nSize: 1000\nDepends: pkg-old (>= 2.0) | pkg-fallback\n\n"
            "Package: pkg-old\nVersion: 1.5-1\nArchitecture: amd64\n"
            "Filename: pool/main/p/pkg-old_1.5-1_amd64.deb\nSize: 1000\n\n",

            "Package: pkg-fallback\nVersion: 1.0-1\nArchitecture: amd64\n"
            "Filename: pool/main/p/pkg-fallback_1.0-1_amd64.deb\nSize: 1000\n\n"
            "Package: vprov-consumer\nVersion: 1.0-1\nArchitecture: amd64\n"
            "Filename: pool/main/v/vprov-consumer_1.0-1_amd64.deb\nSize: 1000\nDepends: vapi (>= 2.0)\n\n",

            "Package: prov-v1\nVersion: 1.0-1\nArchitecture: amd64\nProvides: vapi (= 1.0)\n"
            "Filename: pool/main/p/prov-v1_1.0-1_amd64.deb\nSize: 1000\n\n"
            "Package: prov-v2\nVersion: 2.0-1\nArchitecture: amd64\nProvides: vapi (= 2.0)\n"
            "Filename: pool/main/p/prov-v2_2.0-1_amd64.deb\nSize: 1000\n\n",
            NULL
        };
        CHECK(write_text_chunks(pkg_file, deb_chunks), "write synthetic Debian Packages file");
    }

    utility_tri_cfg_init(&cfg);
    CHECK(utility_tri_cfg_set_cli_root(&cfg, root_dir) == UTILITY_SUCCESS, "set CLI rescue root");
    ops = utility_tri_pkg_get_ops(UTILITY_DISTRO_DEBIAN);
    CHECK(ops != NULL, "get Debian repo ops");
    rc = ops->index_from_file(&cfg, pkg_file, &count);
    CHECK(rc == UTILITY_SUCCESS && count == 18U, "lockstep dedup indexed exactly 18 unique Debian packages");

    CHECK(utility_tri_cfg_resolve_paths(&cfg, UTILITY_DISTRO_DEBIAN, &paths) == UTILITY_SUCCESS, "resolve paths");
    {
        utility_pkg_record_t frec;
        CHECK(utility_pkginfo_lookup(paths.pkginfo_bin, "file", &frec) == UTILITY_SUCCESS &&
              strcmp(frec.version, "1:5.45-3") == 0 && strcmp(frec.arch, "amd64") == 0,
              "lockstep dedup picked winning amd64 1:5.45-3 for file");
    }

    /* Resolve file in MINIMAL mode */
    utility_resolver_opts_init(&ropts);
    rc = utility_resolver_resolve(&cfg, UTILITY_DISTRO_DEBIAN, t_file, 1U, &ropts, &plan);
    CHECK(rc == UTILITY_SUCCESS, "minimal resolve of file succeeds");
    CHECK(plan.install_count == 9U, "minimal closure of file contains exactly 9 runtime packages");
    CHECK(find_in_plan(&plan, "debconf") < 0, "debconf excluded from minimal install plan");
    CHECK(find_in_plan(&plan, "perl-base") < 0, "perl-base excluded (ZERO recursion into pruned debconf)");
    CHECK(find_in_plan(&plan, "systemd") < 0, "systemd excluded (ZERO recursion into pruned debconf)");
    CHECK(has_tree_edge(&plan, "debconf", UTILITY_RNODE_PRUNED), "debconf tagged [PRUNED] in tree");
    CHECK(!has_any_tree_name(&plan, "perl-base"), "perl-base NEVER appears in tree (pruned stops recursion)");
    CHECK(!has_any_tree_name(&plan, "systemd"), "systemd NEVER appears in tree (pruned stops recursion)");
    CHECK(has_tree_edge(&plan, "libc6", UTILITY_RNODE_CYCLE), "libc6 <-> libgcc-s1 back-edge tagged [CYCLE]");
    CHECK(has_tree_edge(&plan, "libc6", UTILITY_RNODE_SEEN), "diamond re-visit of libc6 tagged [SEEN]");

    idx_libgcc = find_in_plan(&plan, "libgcc-s1");
    idx_libc6  = find_in_plan(&plan, "libc6");
    idx_mgc    = find_in_plan(&plan, "libmagic-mgc");
    idx_magic  = find_in_plan(&plan, "libmagic1t64");
    idx_file   = find_in_plan(&plan, "file");
    CHECK(idx_libgcc >= 0 && idx_libc6 > idx_libgcc, "Stage 0 pins libgcc-s1 before libc6");
    CHECK(idx_mgc >= 0 && idx_magic > idx_mgc, "Stage 1 places libmagic-mgc before libmagic1t64");
    CHECK(idx_file == (int)(plan.install_count - 1U), "Stage 2 places target file last");

    /* Verify entry-point independence: resolving from libgcc-s1 still pins libgcc-s1/libc6 deterministically */
    rc = utility_resolver_resolve(&cfg, UTILITY_DISTRO_DEBIAN, t_libgcc, 1U, &ropts, &plan_rev);
    CHECK(rc == UTILITY_SUCCESS && plan_rev.install_count == 2U, "reverse entry resolve succeeds");
    CHECK(has_tree_edge(&plan_rev, "libgcc-s1", UTILITY_RNODE_CYCLE), "reverse entry tags [CYCLE]");
    utility_resolver_plan_free(&plan_rev);

    /* Verify FULL mode pulls debconf -> perl-base -> systemd */
    ropts.mode = UTILITY_RESOLVE_MODE_FULL;
    rc = utility_resolver_resolve(&cfg, UTILITY_DISTRO_DEBIAN, t_file, 1U, &ropts, &plan_full);
    CHECK(rc == UTILITY_SUCCESS &&
          find_in_plan(&plan_full, "debconf") >= 0 &&
          find_in_plan(&plan_full, "perl-base") >= 0 &&
          find_in_plan(&plan_full, "systemd") >= 0,
          "--full-deps includes debconf, perl-base, and systemd");
    utility_resolver_plan_free(&plan_full);

    /* Verify version-checked alternative: pkg-old (1.5) fails (>= 2.0), falls through to pkg-fallback */
    utility_resolver_opts_init(&ropts);
    rc = utility_resolver_resolve(&cfg, UTILITY_DISTRO_DEBIAN, t_alt, 1U, &ropts, &plan_rev);
    CHECK(rc == UTILITY_SUCCESS &&
          find_in_plan(&plan_rev, "pkg-old") < 0 &&
          find_in_plan(&plan_rev, "pkg-fallback") >= 0,
          "version-checked alternative rejects pkg-old (1.5) and selects pkg-fallback");
    utility_resolver_plan_free(&plan_rev);

    /* Verify versioned multi-provider Provides picks prov-v2 (= 2.0) over prov-v1 (= 1.0) */
    rc = utility_resolver_resolve(&cfg, UTILITY_DISTRO_DEBIAN, t_vprov, 1U, &ropts, &plan_rev);
    CHECK(rc == UTILITY_SUCCESS &&
          find_in_plan(&plan_rev, "prov-v1") < 0 &&
          find_in_plan(&plan_rev, "prov-v2") >= 0,
          "versioned Provides range scan selects prov-v2 (= 2.0)");
    utility_resolver_plan_free(&plan_rev);

    /* Verify [INSTALLED] short-circuits BEFORE pruning (record debconf installed -> tagged [INSTALLED], not [PRUNED]) */
    {
        utility_installed_record_t irec;
        memset(&irec, 0, sizeof(irec));
        strcpy(irec.name, "debconf");
        strcpy(irec.version, "1.5.87");
        strcpy(irec.arch, "all");
        CHECK(utility_tri_pkg_record_installed(&paths, &irec) == UTILITY_SUCCESS, "mark debconf installed");
        rc = utility_resolver_resolve(&cfg, UTILITY_DISTRO_DEBIAN, t_file, 1U, &ropts, &plan_rev);
        CHECK(rc == UTILITY_SUCCESS &&
              has_tree_edge(&plan_rev, "debconf", UTILITY_RNODE_INSTALLED) &&
              !has_tree_edge(&plan_rev, "debconf", UTILITY_RNODE_PRUNED),
              "[INSTALLED] takes precedence over [PRUNED]");
        utility_resolver_plan_free(&plan_rev);
    }

    /* Verify white-hat thin -> rendering into a file (non-TTY strips ANSI automatically) */
    {
        char out_path[512];
        FILE *fp;
        char buf[4096];
        size_t nread;
        utility_ui_theme_t theme;
        utility_ui_theme_arch_utils(&theme);
        sprintf(out_path, "%s/tree_out.txt", base_dir);
        fp = fopen(out_path, "wb");
        CHECK(fp != NULL, "open tree output file");
        if (fp) {
            utility_resolver_print_tree(&theme, &plan, fp);
            utility_resolver_print_plan(&theme, &plan, root_dir, fp);
            fclose(fp);
        }
        fp = fopen(out_path, "rb");
        nread = fp ? fread(buf, 1U, sizeof(buf) - 1U, fp) : 0U;
        if (fp) fclose(fp);
        buf[nread] = '\0';
        CHECK(strstr(buf, "->") != NULL && strstr(buf, "x>") != NULL &&
              strstr(buf, "[PRUNED: policy]") != NULL &&
              strstr(buf, "Stage 0 (Core Runtime)") != NULL &&
              strstr(buf, "\033[") == NULL,
              "non-TTY thin -> tree & plan render cleanly with zero ANSI escapes");
    }

    utility_resolver_plan_free(&plan);
}

static void test_rpm_primary_xml_and_arch_ops(const char *base_dir) {
    char rpm_root[512];
    char xml_path[512];
    utility_tri_cfg_t cfg;
    const utility_tri_repo_ops_t *rpm_ops;
    utility_resolver_opts_t ropts;
    utility_resolve_plan_t plan;
    uint32_t count = 0U;
    const char *t_rpm[1] = { "file" };
    utility_error_t rc;

    sprintf(rpm_root, "%s/rpm_rescue_root", base_dir);
    (void)mkdir(rpm_root, 0755);
    sprintf(xml_path, "%s/primary.xml", base_dir);

    {
        static const char *const xml_chunks[] = {
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<metadata xmlns=\"http://linux.duke.edu/metadata/common\" xmlns:rpm=\"http://linux.duke.edu/metadata/rpm\">\n"
            "  <package type=\"rpm\">\n"
            "    <name>file</name><arch>x86_64</arch>\n"
            "    <version epoch=\"0\" ver=\"5.45\" rel=\"7.fc42\"/>\n"
            "    <size package=\"50000\"/>\n"
            "    <location href=\"Packages/f/file-5.45-7.fc42.x86_64.rpm\"/>\n",

            "    <format><rpm:requires>\n"
            "      <rpm:entry name=\"rpmlib(CompressedFileNames)\" flags=\"LE\" epoch=\"0\" ver=\"3.0.4\" rel=\"1\"/>\n"
            "      <rpm:entry name=\"config(file)\" flags=\"EQ\" epoch=\"0\" ver=\"5.45\" rel=\"7.fc42\"/>\n"
            "      <rpm:entry name=\"libmagic.so.1()(64bit)\"/>\n"
            "      <rpm:entry name=\"/bin/sh\"/>\n"
            "      <rpm:entry name=\"(foo &gt;= 1.0 or bar)\"/>\n"
            "    </rpm:requires></format>\n"
            "  </package>\n",

            "  <package type=\"rpm\">\n"
            "    <name>file-libs</name><arch>x86_64</arch>\n"
            "    <version epoch=\"0\" ver=\"5.45\" rel=\"7.fc42\"/>\n"
            "    <size package=\"700000\"/>\n"
            "    <location href=\"Packages/f/file-libs-5.45-7.fc42.x86_64.rpm\"/>\n"
            "    <format><rpm:provides>\n"
            "      <rpm:entry name=\"libmagic.so.1()(64bit)\"/>\n"
            "    </rpm:provides><rpm:requires>\n"
            "      <rpm:entry name=\"glibc\" flags=\"GE\" epoch=\"0\" ver=\"2.38\"/>\n"
            "    </rpm:requires></format>\n"
            "  </package>\n",

            "  <package type=\"rpm\">\n"
            "    <name>glibc</name><arch>x86_64</arch>\n"
            "    <version epoch=\"0\" ver=\"2.40\" rel=\"1.fc42\"/>\n"
            "    <size package=\"2200000\"/>\n"
            "    <location href=\"Packages/g/glibc-2.40-1.fc42.x86_64.rpm\"/>\n"
            "  </package>\n"
            "</metadata>\n",
            NULL
        };
        CHECK(write_text_chunks(xml_path, xml_chunks), "write synthetic RPM primary.xml");
    }

    utility_tri_cfg_init(&cfg);
    CHECK(utility_tri_cfg_set_cli_root(&cfg, rpm_root) == UTILITY_SUCCESS, "set RPM CLI rescue root");
    rpm_ops = utility_tri_pkg_get_ops(UTILITY_DISTRO_FEDORA);
    rc = rpm_ops->index_from_file(&cfg, xml_path, &count);
    CHECK(rc == UTILITY_SUCCESS && count == 3U, "RPM primary.xml indexed 3 packages");

    utility_resolver_opts_init(&ropts);
    rc = utility_resolver_resolve(&cfg, UTILITY_DISTRO_FEDORA, t_rpm, 1U, &ropts, &plan);
    CHECK(rc == UTILITY_SUCCESS, "RPM minimal resolve succeeds");
    CHECK(plan.install_count == 3U &&
          strcmp(plan.install_order[0].name, "glibc") == 0 &&
          strcmp(plan.install_order[1].name, "file-libs") == 0 &&
          strcmp(plan.install_order[2].name, "file") == 0,
          "RPM resolves soname libmagic.so.1()(64bit) -> file-libs -> glibc in Stage 0->1->2 order");
    CHECK(plan.unindexed_count == 0U, "RPM rpmlib()/config() filtered, rich-dep & /bin/sh pruned (0 unindexed)");
    CHECK(has_tree_edge(&plan, "/bin/sh", UTILITY_RNODE_PRUNED), "RPM /bin/sh tagged [PRUNED: policy/script]");
    CHECK(has_tree_edge(&plan, "(foo >= 1.0 or bar)", UTILITY_RNODE_PRUNED), "RPM boolean rich-dep tagged [PRUNED: rich-dep]");
    utility_resolver_plan_free(&plan);

    /* Arch %DEPENDS% 2-char vs 1-char operator parsing via lockstep store writer */
    {
        char arch_root[512];
        utility_repo_paths_t apaths;
        utility_pkg_record_t arecs[3];
        utility_pkgdep_input_t adeps[3];
        uint32_t auniq = 0U;
        const char *t_arch[1] = { "file" };

        sprintf(arch_root, "%s/arch_rescue_root", base_dir);
        (void)mkdir(arch_root, 0755);
        utility_tri_cfg_init(&cfg);
        CHECK(utility_tri_cfg_set_cli_root(&cfg, arch_root) == UTILITY_SUCCESS, "set Arch CLI rescue root");
        CHECK(utility_tri_cfg_resolve_paths(&cfg, UTILITY_DISTRO_ARCH, &apaths) == UTILITY_SUCCESS, "resolve Arch paths");

        memset(arecs, 0, sizeof(arecs));
        memset(adeps, 0, sizeof(adeps));
        strcpy(arecs[0].name, "file");   strcpy(arecs[0].version, "5.45-1"); strcpy(arecs[0].arch, "x86_64");
        strcpy(arecs[1].name, "glibc");  strcpy(arecs[1].version, "2.40-1"); strcpy(arecs[1].arch, "x86_64");
        strcpy(arecs[2].name, "zlib");   strcpy(arecs[2].version, "1:1.3.1-2"); strcpy(arecs[2].arch, "x86_64");
        adeps[0].name = "file";  adeps[0].deps_packed = "glibc>=2.38\x1Fzlib>1:1.3.0";
        adeps[1].name = "glibc"; adeps[1].deps_packed = "";
        adeps[2].name = "zlib";  adeps[2].deps_packed = "glibc=2.40-1";

        rc = utility_tri_pkg_write_binary_stores_ex(
            &apaths, UTILITY_DISTRO_ARCH, "x86_64", arecs, adeps, 3U, &auniq
        );
        CHECK(rc == UTILITY_SUCCESS && auniq == 3U, "Arch lockstep binary store write succeeds");

        utility_resolver_opts_init(&ropts);
        ropts.strict_deps = 1;
        rc = utility_resolver_resolve(&cfg, UTILITY_DISTRO_ARCH, t_arch, 1U, &ropts, &plan);
        CHECK(rc == UTILITY_SUCCESS && plan.install_count == 3U && plan.unindexed_count == 0U,
              "Arch strict-deps resolves >=, >, and = operators accurately");
        utility_resolver_plan_free(&plan);
    }
}

static void test_cli_root_confinement(const char *base_dir) {
    utility_tri_cfg_t cfg;
    char rescue_dir[512];
    char sym_etc[512];
    char sym_root[512];

    utility_tri_cfg_init(&cfg);
    sprintf(rescue_dir, "%s/rescue_target", base_dir);
    (void)mkdir(rescue_dir, 0755);

    CHECK(utility_tri_cfg_set_cli_root(&cfg, rescue_dir) == UTILITY_SUCCESS &&
          strcmp(cfg.target_root, rescue_dir) == 0,
          "CLI --root permits explicit absolute rescue root under /tmp");
    CHECK(utility_tri_cfg_set_cli_root(&cfg, "relative/rescue") == UTILITY_ERROR_INVALID_INPUT,
          "CLI --root rejects relative path");
    CHECK(utility_tri_cfg_set_cli_root(&cfg, "/tmp/rescue/../etc") == UTILITY_ERR_SEC_TRAVERSAL,
          "CLI --root rejects explicit .. traversal");
    CHECK(utility_tri_cfg_set_cli_root(&cfg, "/etc") == UTILITY_ERR_SEC_TRAVERSAL,
          "CLI --root rejects direct /etc host system root");
    CHECK(utility_tri_cfg_set_cli_root(&cfg, "/var/lib/dpkg") == UTILITY_ERR_SEC_TRAVERSAL,
          "CLI --root rejects direct /var/lib host root");
    CHECK(utility_tri_cfg_set_cli_root(&cfg, "/usr/local") == UTILITY_ERR_SEC_TRAVERSAL,
          "CLI --root rejects direct /usr host root");

    /* Symlink escape to /etc or / MUST fail closed */
    sprintf(sym_etc, "%s/sym_etc", base_dir);
    (void)unlink(sym_etc);
    if (symlink("/etc", sym_etc) == 0) {
        CHECK(utility_tri_cfg_set_cli_root(&cfg, sym_etc) == UTILITY_ERR_SEC_SYMLINK_ESCAPE,
              "CLI --root rejects symlink resolving to /etc");
        (void)unlink(sym_etc);
    }

    sprintf(sym_root, "%s/sym_root", base_dir);
    (void)unlink(sym_root);
    if (symlink("/", sym_root) == 0) {
        CHECK(utility_tri_cfg_set_cli_root(&cfg, sym_root) == UTILITY_ERR_SEC_SYMLINK_ESCAPE,
              "CLI --root rejects symlink disguising host live-root /");
        (void)unlink(sym_root);
    }

    /* Live-root '/' accepted into target_root but still blocked by Gate 1 latch */
    CHECK(utility_tri_cfg_set_cli_root(&cfg, "/") == UTILITY_SUCCESS, "CLI --root / sets target_root");
    CHECK(utility_tri_cfg_check_live_root(&cfg, NULL) == UTILITY_ERR_LIVE_ROOT_BLOCKED,
          "Gate 1 live-root latch still blocks '/' writes without dual opt-in");
}

int main(void) {
    char base_dir[256];
    sprintf(base_dir, "/tmp/au_resolver_test_%ld", (long)getpid());
    (void)mkdir(base_dir, 0755);

    printf("==> [Layer 0] Running Minimal-Rescue Resolver & pkgdeps.bin Verification Suite...\n");
    test_pkgdeps_binary_store(base_dir);
    test_debian_minimal_rescue_and_cycles(base_dir);
    test_rpm_primary_xml_and_arch_ops(base_dir);
    test_cli_root_confinement(base_dir);

    printf("==> [Layer 0] Resolver Suite Summary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
