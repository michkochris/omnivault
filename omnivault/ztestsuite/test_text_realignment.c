/******************************************************************************
 * Filename:    test_text_realignment.c
 * Author:      <michkochris@gmail.com>
 * Description: Standalone strict ANSI C89 verification suite for the
 *              Omnivault / arch-utils pre-Gen-2 text searching, string
 *              matching, tri-distro version comparator, utility_config
 *              confinement/fault-latching, and regex/dep-solver realignment.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_state.h"
#include "utility_config.h"
#include "utility_tri_pkg.h"
#include "utility_regex.h"
#include "utility_arena.h"
#include "utility_slice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(expr, msg) \
    do { \
        if (expr) { \
            g_pass++; \
        } else { \
            g_fail++; \
            fprintf(stderr, "  [FAIL] line %d: %s\n", __LINE__, (msg)); \
        } \
    } while (0)

static int check_vercmp_order(
    utility_distro_id_t distro,
    const char *v1,
    const char *v2,
    int expected_sign
) {
    int cmp = 99;
    utility_error_t rc = utility_tri_vercmp_ex(distro, v1, v2, &cmp);
    if (rc != UTILITY_SUCCESS) {
        fprintf(stderr, "    vercmp_ex failed (rc=%d) for '%s' vs '%s'\n",
                (int)rc, v1 ? v1 : "(null)", v2 ? v2 : "(null)");
        return 0;
    }
    if (cmp != expected_sign) {
        fprintf(stderr, "    vercmp_ex mismatch for '%s' vs '%s': got %d, expected %d\n",
                v1, v2, cmp, expected_sign);
        return 0;
    }
    return 1;
}

static void test_phase1_debian(void) {
    char hi_a[4];
    char hi_b[4];

    /* Debian Policy v4.7.4.1 section 5.6.12 missing revision & tilde rules */
    CHECK(check_vercmp_order(DEB_PKG, "1.0", "1.0-0", 0), "deb: 1.0 == 1.0-0");
    CHECK(check_vercmp_order(DEB_PKG, "1.0-0", "1.0", 0), "deb: 1.0-0 == 1.0");
    CHECK(check_vercmp_order(DEB_PKG, "1.0-00", "1.0", 0), "deb: 1.0-00 == 1.0");
    CHECK(check_vercmp_order(DEB_PKG, "1.0-~", "1.0", -1), "deb: 1.0-~ < 1.0");
    CHECK(check_vercmp_order(DEB_PKG, "1.0", "1.0-~", 1), "deb: 1.0 > 1.0-~");
    CHECK(check_vercmp_order(DEB_PKG, "1.0-0~", "1.0", -1), "deb: 1.0-0~ < 1.0");
    CHECK(check_vercmp_order(DEB_PKG, "1.0-1", "1.0", 1), "deb: 1.0-1 > 1.0");
    CHECK(check_vercmp_order(DEB_PKG, "1.0~~a", "1.0~", -1), "deb: 1.0~~a < 1.0~");
    CHECK(check_vercmp_order(DEB_PKG, "1.0~", "1.0", -1), "deb: 1.0~ < 1.0");
    CHECK(check_vercmp_order(DEB_PKG, "1.0~beta1", "1.0", -1), "deb: 1.0~beta1 < 1.0");
    CHECK(check_vercmp_order(DEB_PKG, "1:1.0", "2.0", 1), "deb: epoch 1:1.0 > 2.0");
    CHECK(check_vercmp_order(DEB_PKG, "0:1.0", "1.0", 0), "deb: explicit epoch 0 == implicit 0");

    /* Arbitrary-length (>64-bit) digit runs in upstream_version */
    CHECK(check_vercmp_order(
        DEB_PKG,
        "1.0000000000000000000000000000000000000001",
        "1.0000000000000000000000000000000000000002",
        -1), "deb: 40-digit run 1 < 2");
    CHECK(check_vercmp_order(
        DEB_PKG,
        "1.9999999999999999999999999999999999999999",
        "1.10000000000000000000000000000000000000000",
        -1), "deb: 40-digit vs 41-digit arbitrary length");

    /* Unsigned-byte high-bit collation (no signed-char UB) */
    hi_a[0] = '1'; hi_a[1] = (char)0xFF; hi_a[2] = '\0';
    hi_b[0] = '1'; hi_b[1] = 'a';        hi_b[2] = '\0';
    CHECK(check_vercmp_order(DEB_PKG, hi_a, hi_b, 1), "deb: non-ASCII 0xFF sorts after ASCII letter");
}

static void test_phase1_rpm(void) {
    /* rpm-version(7) tilde, caret, combined operators, and strict EVR components */
    CHECK(check_vercmp_order(RPM_PKG, "2.0~rc1", "2.0", -1), "rpm: 2.0~rc1 < 2.0");
    CHECK(check_vercmp_order(RPM_PKG, "2.0", "2.0^150825", -1), "rpm: 2.0 < 2.0^150825");
    CHECK(check_vercmp_order(RPM_PKG, "2.0^150825", "2.0.1", -1), "rpm: 2.0^150825 < 2.0.1");
    CHECK(check_vercmp_order(RPM_PKG, "2.0^git1~pre1", "2.0^git1", -1), "rpm: 2.0^git1~pre1 < 2.0^git1");
    CHECK(check_vercmp_order(RPM_PKG, "2.0^git1", "2.0^git1~pre1", 1), "rpm: 2.0^git1 > 2.0^git1~pre1");
    CHECK(check_vercmp_order(RPM_PKG, "1.0-1", "1.0", 1), "rpm: strict EVR 1.0-1 > 1.0");
    CHECK(check_vercmp_order(RPM_PKG, "1.0", "1.0-1", -1), "rpm: strict EVR 1.0 < 1.0-1");
    CHECK(check_vercmp_order(RPM_PKG, "1.0-1", "1.0-a", 1), "rpm: numeric beats alpha segment");
    CHECK(check_vercmp_order(
        RPM_PKG,
        "1.9999999999999999999999999999999999999999-1",
        "1.10000000000000000000000000000000000000000-1",
        -1), "rpm: 40-digit vs 41-digit numeric run");
}

static void test_phase1_arch(void) {
    /* libalpm: ~ and ^ are ordinary non-alphanumeric separators */
    CHECK(check_vercmp_order(ARCH_PKG, "1.0a", "1.0", -1), "arch: 1.0a < 1.0");
    CHECK(check_vercmp_order(ARCH_PKG, "1.0", "1.0.a", -1), "arch: 1.0 < 1.0.a");
    CHECK(check_vercmp_order(ARCH_PKG, "1.0.a", "1.0.1", -1), "arch: 1.0.a < 1.0.1");
    CHECK(check_vercmp_order(ARCH_PKG, "1.0", "1.0~rc1", -1), "arch: ~ is separator so 1.0 < 1.0~rc1");
    CHECK(check_vercmp_order(ARCH_PKG, "1.0~a", "1.0.a", 0), "arch: ~ equals . as separator");
    CHECK(check_vercmp_order(ARCH_PKG, "1.0^a", "1.0.a", 0), "arch: ^ equals . as separator");
    CHECK(check_vercmp_order(ARCH_PKG, "2.0", "2.0-13", 0), "arch: omitted pkgrel equals any pkgrel");
    CHECK(check_vercmp_order(ARCH_PKG, "5.2.32-2", "5.2.32-1", 1), "arch: pkgrel 2 > 1 when both present");
}

static void test_phase1_faults_and_probe(void) {
    utility_distro_id_t distros[3];
    size_t i;
    int cmp = 0;
    char overlong[UTILITY_PKG_VER_MAX_INPUT + 16U];

    distros[0] = DEB_PKG;
    distros[1] = RPM_PKG;
    distros[2] = ARCH_PKG;

    memset(overlong, '1', sizeof(overlong) - 1U);
    overlong[sizeof(overlong) - 1U] = '\0';

    for (i = 0U; i < 3U; ++i) {
        utility_distro_id_t d = distros[i];
        CHECK(utility_tri_vercmp_ex(d, NULL, "1.0", &cmp) == UTILITY_ERROR_NULL_POINTER,
              "vercmp_ex rejects NULL v1");
        CHECK(utility_tri_vercmp_ex(d, "1.0", NULL, &cmp) == UTILITY_ERROR_NULL_POINTER,
              "vercmp_ex rejects NULL v2");
        CHECK(utility_tri_vercmp_ex(d, "1.0", "1.0", NULL) == UTILITY_ERROR_NULL_POINTER,
              "vercmp_ex rejects NULL out_cmp");
        CHECK(utility_tri_vercmp_ex(d, overlong, "1.0", &cmp) == UTILITY_ERROR_SIZE_LIMIT,
              "vercmp_ex rejects >4096B input");
        CHECK(utility_tri_vercmp_ex(d, ":1.0", "1.0", &cmp) == UTILITY_ERROR_INVALID_INPUT,
              "vercmp_ex rejects empty epoch ':1.0'");
        CHECK(utility_tri_vercmp_ex(d, "foo:1.0", "1.0", &cmp) == UTILITY_ERROR_INVALID_INPUT,
              "vercmp_ex rejects non-digit epoch 'foo:1.0'");
        CHECK(utility_tri_vercmp_ex(d, "-1:1.0", "1.0", &cmp) == UTILITY_ERROR_INVALID_INPUT,
              "vercmp_ex rejects negative epoch '-1:1.0'");
        CHECK(utility_tri_vercmp_ex(d, "18446744073709551616:1.0", "1.0", &cmp) == UTILITY_ERR_SEC_OVERFLOW,
              "vercmp_ex rejects uint64 epoch overflow");
    }

    CHECK(utility_tri_vercmp_ex((utility_distro_id_t)99, "1.0", "2.0", &cmp) == UTILITY_ERROR_INVALID_INPUT,
          "vercmp_ex fails closed on unknown distro ID");

    /* Anchored suffix probing in utility_tri_pkg_probe */
    CHECK(utility_tri_pkg_probe("foo.deb") == UTILITY_PKG_FORMAT_DEB, "probe .deb");
    CHECK(utility_tri_pkg_probe("foo.deb.bak") == UTILITY_PKG_FORMAT_UNKNOWN, "probe rejects .deb.bak");
    CHECK(utility_tri_pkg_probe("foo.rpm") == UTILITY_PKG_FORMAT_RPM, "probe .rpm");
    CHECK(utility_tri_pkg_probe("foo.rpm.tmp") == UTILITY_PKG_FORMAT_UNKNOWN, "probe rejects .rpm.tmp");
    CHECK(utility_tri_pkg_probe("pkg-1.0-x86_64.pkg.tar.zst") == UTILITY_PKG_FORMAT_ALPM, "probe .pkg.tar.zst");
    CHECK(utility_tri_pkg_probe("pkg.pkg.tar.zst.sig") == UTILITY_PKG_FORMAT_UNKNOWN, "probe rejects .sig");
}

static int write_text_file(const char *path, const char *content) {
    FILE *fp = fopen(path, "wb");
    size_t len;
    if (!fp) return 0;
    len = strlen(content);
    if (len > 0U && fwrite(content, 1U, len, fp) != len) {
        fclose(fp);
        return 0;
    }
    fclose(fp);
    return 1;
}

static int test_overlay_cb(const char *key, const char *val, void *ctx) {
    int *seen = (int *)ctx;
    if (key && val && strcmp(key, "custom_overlay_key") == 0 && strcmp(val, "enabled") == 0) {
        if (seen) *seen = 1;
        return 0;
    }
    return -1;
}

static void test_phase2_config_confinement(void) {
    char base_dir[256];
    char cfg_path[384];
    char ov_path[384];
    char jail_dir[384];
    char sym_path[416];
    char exact_line[2049];
    char over_line[2070];
    utility_tri_cfg_t cfg;
    utility_repo_paths_t paths;
    utility_error_t rc;
    int overlay_seen = 0;

    sprintf(base_dir, "/tmp/au_test_realign_%ld", (long)getpid());
    (void)mkdir(base_dir, 0755);

    /* 1. Valid CRLF base config with multiple repo declarations */
    sprintf(cfg_path, "%s/valid_crlf.conf", base_dir);
    CHECK(write_text_file(
        cfg_path,
        "# CRLF config\r\n"
        "architecture=amd64\r\n"
        "db_root=/tmp/au_test_realign_db\r\n"
        "deb http://deb.debian.org/debian stable main\r\n"
        "deb http://deb.debian.org/debian-security stable-security main\r\n"
        "rpm https://dl.fedoraproject.org/pub/fedora/linux/releases/42/Everything/x86_64/os\r\n"
        "arch https://geo.mirror.pkgbuild.com/core/os/x86_64\r\n"
    ), "write valid CRLF config");
    utility_tri_cfg_init(&cfg);
    rc = utility_tri_cfg_load_file(&cfg, cfg_path);
    CHECK(rc == UTILITY_SUCCESS && utility_tri_cfg_is_faulted(&cfg) == 0,
          "CRLF base config + multi-repo loads cleanly");
    CHECK(strcmp(cfg.arch, "amd64") == 0, "CRLF stripped from architecture value");
    CHECK(cfg.has_deb_repo_line && cfg.has_rpm_repo_line && cfg.has_arch_repo_line,
          "multiple repo lines appended without duplicate fault");

    /* 2. Exact-buffer-fill EOF line (2047 bytes, no trailing newline) */
    exact_line[0] = '#';
    memset(exact_line + 1, 'a', 2046U);
    exact_line[2047] = '\0';
    sprintf(cfg_path, "%s/exact_eof.conf", base_dir);
    CHECK(write_text_file(cfg_path, exact_line), "write 2047-byte EOF config");
    utility_tri_cfg_init(&cfg);
    rc = utility_tri_cfg_load_file(&cfg, cfg_path);
    CHECK(rc == UTILITY_SUCCESS && utility_tri_cfg_is_faulted(&cfg) == 0,
          "exact 2047-byte EOF line accepted without false overflow");

    /* 3. Overlong line (>2047 bytes) latches UTILITY_STATE_FAULT */
    over_line[0] = '#';
    memset(over_line + 1, 'b', 2060U);
    over_line[2061] = '\n';
    over_line[2062] = '\0';
    sprintf(cfg_path, "%s/overlong.conf", base_dir);
    CHECK(write_text_file(cfg_path, over_line), "write overlong config");
    utility_tri_cfg_init(&cfg);
    rc = utility_tri_cfg_load_file(&cfg, cfg_path);
    CHECK(rc == UTILITY_ERROR_SIZE_LIMIT && utility_tri_cfg_is_faulted(&cfg) == 1,
          "overlong line fails closed and latches UTILITY_STATE_FAULT");

    /* 4. Faulted config rejects subsequent resolve_paths & check_confinement */
    CHECK(utility_tri_cfg_resolve_paths(&cfg, DEB_PKG, &paths) == UTILITY_ERR_SEC_FAULT_STATE,
          "resolve_paths blocks faulted config");
    CHECK(utility_tri_cfg_check_confinement(&cfg, "/tmp/au_test_realign_db") == UTILITY_ERR_SEC_FAULT_STATE,
          "check_confinement blocks faulted config");

    /* 5. Duplicate scalar key in same base file -> fault */
    sprintf(cfg_path, "%s/dup_base.conf", base_dir);
    CHECK(write_text_file(cfg_path, "architecture=amd64\narchitecture=arm64\n"), "write dup base");
    utility_tri_cfg_init(&cfg);
    rc = utility_tri_cfg_load_file(&cfg, cfg_path);
    CHECK(rc == UTILITY_ERROR_INVALID_INPUT && utility_tri_cfg_is_faulted(&cfg) == 1,
          "duplicate scalar key in base config latches fault");

    /* 6. Overlay overriding base key + custom extra_cb delegation -> PASS */
    sprintf(cfg_path, "%s/base_ok.conf", base_dir);
    sprintf(ov_path, "%s/overlay_ok.conf", base_dir);
    CHECK(write_text_file(cfg_path, "architecture=amd64\ndb_root=/tmp/au_test_realign_db\n"), "write base_ok");
    CHECK(write_text_file(ov_path, "architecture=arm64\ncustom_overlay_key=enabled\n"), "write overlay_ok");
    utility_tri_cfg_init(&cfg);
    CHECK(utility_tri_cfg_load_file(&cfg, cfg_path) == UTILITY_SUCCESS, "load base_ok");
    rc = utility_tri_cfg_overlay_file(&cfg, ov_path, test_overlay_cb, &overlay_seen);
    CHECK(rc == UTILITY_SUCCESS && overlay_seen == 1 && strcmp(cfg.arch, "arm64") == 0,
          "overlay overrides base key and delegates custom key via extra_cb");

    /* 7. Duplicate scalar key inside overlay file -> fault */
    sprintf(ov_path, "%s/overlay_dup.conf", base_dir);
    CHECK(write_text_file(ov_path, "architecture=arm64\narchitecture=riscv64\n"), "write overlay_dup");
    utility_tri_cfg_init(&cfg);
    CHECK(utility_tri_cfg_load_file(&cfg, cfg_path) == UTILITY_SUCCESS, "reload base_ok");
    rc = utility_tri_cfg_overlay_file(&cfg, ov_path, test_overlay_cb, &overlay_seen);
    CHECK(rc == UTILITY_ERROR_INVALID_INPUT && utility_tri_cfg_is_faulted(&cfg) == 1,
          "duplicate scalar key inside overlay latches fault");

    /* 8. Unknown key & missing '=' in base config -> fault */
    sprintf(cfg_path, "%s/unknown_key.conf", base_dir);
    CHECK(write_text_file(cfg_path, "unknown_base_setting=1\n"), "write unknown_key");
    utility_tri_cfg_init(&cfg);
    CHECK(utility_tri_cfg_load_file(&cfg, cfg_path) == UTILITY_ERROR_INVALID_INPUT &&
          utility_tri_cfg_is_faulted(&cfg) == 1,
          "unknown key in base config fails closed");

    sprintf(cfg_path, "%s/missing_eq.conf", base_dir);
    CHECK(write_text_file(cfg_path, "architecture_without_equals\n"), "write missing_eq");
    utility_tri_cfg_init(&cfg);
    CHECK(utility_tri_cfg_load_file(&cfg, cfg_path) == UTILITY_ERROR_INVALID_INPUT &&
          utility_tri_cfg_is_faulted(&cfg) == 1,
          "missing '=' in base config fails closed");

    /* 9. Malformed repo line -> fault */
    sprintf(cfg_path, "%s/bad_repo.conf", base_dir);
    CHECK(write_text_file(cfg_path, "deb onlyonearg\n"), "write bad_repo");
    utility_tri_cfg_init(&cfg);
    CHECK(utility_tri_cfg_load_file(&cfg, cfg_path) == UTILITY_ERROR_INVALID_INPUT &&
          utility_tri_cfg_is_faulted(&cfg) == 1,
          "malformed deb repo declaration fails closed");

    /* 10. Prefix-boundary bypass (/srv/lib/arch-utils_dir_evil) -> fault */
    sprintf(cfg_path, "%s/prefix_evil.conf", base_dir);
    CHECK(write_text_file(cfg_path, "db_root=/srv/lib/arch-utils_dir_evil\n"), "write prefix_evil");
    utility_tri_cfg_init(&cfg);
    rc = utility_tri_cfg_load_file(&cfg, cfg_path);
    CHECK(rc == UTILITY_ERR_SEC_TRAVERSAL && utility_tri_cfg_is_faulted(&cfg) == 1,
          "prefix-boundary bypass /srv/lib/arch-utils_dir_evil rejected");

    /* 11. Explicit '..' traversal -> fault */
    sprintf(cfg_path, "%s/dotdot.conf", base_dir);
    CHECK(write_text_file(cfg_path, "db_root=/srv/lib/arch-utils_dir/../../etc\n"), "write dotdot");
    utility_tri_cfg_init(&cfg);
    rc = utility_tri_cfg_load_file(&cfg, cfg_path);
    CHECK(rc == UTILITY_ERR_SEC_TRAVERSAL && utility_tri_cfg_is_faulted(&cfg) == 1,
          "explicit '..' traversal rejected before lexical collapse");

    /* 12. Symlink escape inside confinement root -> UTILITY_ERR_SEC_SYMLINK_ESCAPE */
    sprintf(jail_dir, "%s/jail", base_dir);
    (void)mkdir(jail_dir, 0755);
    sprintf(sym_path, "%s/escape_link", jail_dir);
    (void)unlink(sym_path);
    if (symlink("/etc", sym_path) == 0) {
        char escaped_target[448];
        char sym_cfg_line[512];
        sprintf(escaped_target, "%s/passwd", sym_path);
        utility_tri_cfg_init(&cfg);
        rc = utility_tri_cfg_check_confinement(&cfg, escaped_target);
        CHECK(rc == UTILITY_ERR_SEC_SYMLINK_ESCAPE,
              "symlink escape through /tmp/.../escape_link -> /etc rejected by check_confinement");
        sprintf(cfg_path, "%s/sym_escape.conf", base_dir);
        sprintf(sym_cfg_line, "db_root=%s\n", escaped_target);
        CHECK(write_text_file(cfg_path, sym_cfg_line), "write sym_escape config");
        utility_tri_cfg_init(&cfg);
        rc = utility_tri_cfg_load_file(&cfg, cfg_path);
        CHECK(rc == UTILITY_ERR_SEC_SYMLINK_ESCAPE && utility_tri_cfg_is_faulted(&cfg) == 1,
              "symlink escape through /tmp/.../escape_link -> /etc rejected and latches fault");
        (void)unlink(cfg_path);
        (void)unlink(sym_path);
    }

    /* Cleanup temp directory */
    sprintf(cfg_path, "%s/valid_crlf.conf", base_dir);   (void)unlink(cfg_path);
    sprintf(cfg_path, "%s/exact_eof.conf", base_dir);    (void)unlink(cfg_path);
    sprintf(cfg_path, "%s/overlong.conf", base_dir);     (void)unlink(cfg_path);
    sprintf(cfg_path, "%s/dup_base.conf", base_dir);     (void)unlink(cfg_path);
    sprintf(cfg_path, "%s/base_ok.conf", base_dir);      (void)unlink(cfg_path);
    sprintf(cfg_path, "%s/overlay_ok.conf", base_dir);   (void)unlink(cfg_path);
    sprintf(cfg_path, "%s/overlay_dup.conf", base_dir);  (void)unlink(cfg_path);
    sprintf(cfg_path, "%s/unknown_key.conf", base_dir);  (void)unlink(cfg_path);
    sprintf(cfg_path, "%s/missing_eq.conf", base_dir);   (void)unlink(cfg_path);
    sprintf(cfg_path, "%s/bad_repo.conf", base_dir);     (void)unlink(cfg_path);
    sprintf(cfg_path, "%s/prefix_evil.conf", base_dir);  (void)unlink(cfg_path);
    sprintf(cfg_path, "%s/dotdot.conf", base_dir);       (void)unlink(cfg_path);
    (void)rmdir(jail_dir);
    (void)rmdir(base_dir);
}

static void test_phase5_regex_and_dep_solver(void) {
    unsigned char buf[4096];
    utility_arena_t arena;
    utility_slice_t ere;
    utility_diag_t diag;
    utility_error_t rc;
    int sat = 0;
    int cmp = 0;

    CHECK(utility_arena_init_fixed(&arena, buf, sizeof(buf)) == UTILITY_SUCCESS,
          "init stack arena for BRE test");

    /* BRE backreference fail-closed */
    rc = utility_regex_bre_to_ere(
        utility_slice_from_cstr("\\(a\\)\\1"), &arena, &ere, &diag);
    CHECK(rc == UTILITY_ERR_NOT_IMPLEMENTED,
          "BRE in-pattern backreference \\1 fails closed with UTILITY_ERR_NOT_IMPLEMENTED");

    /* RPM dep solver release-omission relaxation vs strict EVR comparator */
    CHECK(utility_tri_vercmp_ex(RPM_PKG, "1.0-3", "1.0", &cmp) == UTILITY_SUCCESS && cmp == 1,
          "RPM strict EVR: 1.0-3 > 1.0");
    CHECK(utility_tri_pkg_dep_satisfies(RPM_PKG, "1.0-3", "=", "1.0", &sat) == UTILITY_SUCCESS && sat == 1,
          "RPM dep solver: installed 1.0-3 satisfies '= 1.0'");
    CHECK(utility_tri_pkg_dep_satisfies(RPM_PKG, "1.0-3", "=", "1.0-2", &sat) == UTILITY_SUCCESS && sat == 0,
          "RPM dep solver: installed 1.0-3 does NOT satisfy '= 1.0-2'");

    /* Debian dep solver checks */
    CHECK(utility_tri_pkg_dep_satisfies(DEB_PKG, "1.0-0", "=", "1.0", &sat) == UTILITY_SUCCESS && sat == 1,
          "DEB dep solver: 1.0-0 satisfies '= 1.0'");
    CHECK(utility_tri_pkg_dep_satisfies(DEB_PKG, "1.0-~", "<<", "1.0", &sat) == UTILITY_SUCCESS && sat == 1,
          "DEB dep solver: 1.0-~ satisfies '<< 1.0'");
    CHECK(utility_tri_pkg_dep_satisfies(DEB_PKG, "1.0", "??", "1.0", &sat) == UTILITY_ERROR_INVALID_INPUT,
          "dep solver rejects unknown operator '?\?'");
}

int main(void) {
    printf("=== Omnivault / arch-utils Text & Comparator Realignment Test Suite ===\n");
    test_phase1_debian();
    test_phase1_rpm();
    test_phase1_arch();
    test_phase1_faults_and_probe();
    test_phase2_config_confinement();
    test_phase5_regex_and_dep_solver();

    printf("RESULT: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
