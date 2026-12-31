#define _POSIX_C_SOURCE 200809L
/******************************************************************************
- Filename:    test_layer0_lockdown.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Strict ANSI C89 Unit & Adversarial Test Suite for Layer 0
               Lockdown Solo-Rescue CLI Applets (diff, patch, grep/egrep/fgrep,
               expr) and single-source utility_cmd_* / utility_nullmatter APIs.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "utility_command.h"
#include "utility_nullmatter.h"

static unsigned long g_pass = 0UL;
static unsigned long g_fail = 0UL;

#define CHECK(cond, msg) do { \
    if (cond) { \
        g_pass++; \
    } else { \
        fprintf(stderr, "  [FAIL] %s (line %d)\n", (msg), __LINE__); \
        g_fail++; \
    } \
} while (0)

static int write_file_bytes(const char *path, const char *data, size_t len) {
    FILE *fp = fopen(path, "wb");
    if (!fp) return 0;
    if (len > 0U && fwrite(data, 1U, len, fp) != len) {
        fclose(fp);
        return 0;
    }
    return (fclose(fp) == 0) ? 1 : 0;
}

static int read_file_str(const char *path, char *buf, size_t cap, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    size_t n;
    if (!fp) return 0;
    n = fread(buf, 1U, cap - 1U, fp);
    fclose(fp);
    buf[n] = '\0';
    if (out_len) *out_len = n;
    return 1;
}

/* Capture stdout while invoking a utility_cmd_*_ctx function cleanly. */
static int run_capture(
    int (*fn)(const utility_nullmatter_ctx_t *, int, char **),
    const utility_nullmatter_ctx_t *ctx,
    int argc,
    char **argv,
    const char *tmp_out_path,
    char *out_buf,
    size_t out_cap
) {
    int saved_out = -1;
    int fd = -1;
    int rc;

    fflush(stdout);
    saved_out = dup(STDOUT_FILENO);
    fd = open(tmp_out_path, O_WRONLY | O_CREAT | O_TRUNC, (mode_t)0600);
    if (saved_out < 0 || fd < 0) {
        if (saved_out >= 0) close(saved_out);
        if (fd >= 0) close(fd);
        return -99;
    }
    (void)dup2(fd, STDOUT_FILENO);
    close(fd);

    rc = fn(ctx, argc, argv);
    fflush(stdout);

    (void)dup2(saved_out, STDOUT_FILENO);
    close(saved_out);

    if (out_buf && out_cap > 0U) {
        out_buf[0] = '\0';
        (void)read_file_str(tmp_out_path, out_buf, out_cap, NULL);
    }
    (void)unlink(tmp_out_path);
    return rc;
}

static void test_nullmatter_registry(void) {
    const char **flags = NULL;
    CHECK(utility_nullmatter_is_applet("diff") == 1, "registry has diff");
    CHECK(utility_nullmatter_is_applet("patch") == 1, "registry has patch");
    CHECK(utility_nullmatter_is_applet("grep") == 1, "registry has grep");
    CHECK(utility_nullmatter_is_applet("egrep") == 1, "registry has egrep");
    CHECK(utility_nullmatter_is_applet("fgrep") == 1, "registry has fgrep");
    CHECK(utility_nullmatter_is_applet("expr") == 1, "registry has expr");
    CHECK(utility_nullmatter_get_applet_flags("diff", &flags) >= 4, "diff flags registered");
    CHECK(utility_nullmatter_get_applet_flags("patch", &flags) >= 5, "patch flags registered");
    CHECK(utility_nullmatter_get_applet_flags("grep", &flags) >= 9, "grep flags registered");
    CHECK(utility_nullmatter_get_applet_flags("expr", &flags) >= 3, "expr flags registered");
}

static void test_diff_suite(const char *dir) {
    char f1[512];
    char f2[512];
    char fbin[512];
    char capfile[512];
    char out[4096];
    utility_nullmatter_ctx_t ctx;
    char *av1[4];
    char *av2[5];
    char *av3[9];
    char *av4[4];
    char *av5[4];
    int rc;

    memset(&ctx, 0, sizeof(ctx));
    ctx.sysroot = dir;

    sprintf(f1, "%s/a.txt", dir);
    sprintf(f2, "%s/b.txt", dir);
    sprintf(fbin, "%s/bin.dat", dir);
    sprintf(capfile, "%s/.cap", dir);

    CHECK(write_file_bytes(f1, "alpha\nbeta\ngamma\n", 17U), "write a.txt");
    CHECK(write_file_bytes(f2, "alpha\nBETA\ngamma\n", 17U), "write b.txt");
    CHECK(write_file_bytes(fbin, "abc\0def", 7U), "write bin.dat");

    /* 1. Identical files -> rc=0, empty output */
    av1[0] = (char *)"diff"; av1[1] = (char *)"a.txt"; av1[2] = (char *)"a.txt"; av1[3] = NULL;
    rc = run_capture(utility_cmd_diff_ctx, &ctx, 3, av1, capfile, out, sizeof(out));
    CHECK(rc == 0 && out[0] == '\0', "diff identical files returns 0");

    /* 2. diff - - -> rc=0 (and --sysroot does NOT prefix '-') */
    av1[0] = (char *)"diff"; av1[1] = (char *)"-"; av1[2] = (char *)"-"; av1[3] = NULL;
    rc = run_capture(utility_cmd_diff_ctx, &ctx, 3, av1, capfile, out, sizeof(out));
    CHECK(rc == 0, "diff - - returns 0 under sysroot");

    /* 3. Unified diff -> rc=1, contains expected hunk */
    av2[0] = (char *)"diff"; av2[1] = (char *)"-u"; av2[2] = (char *)"a.txt"; av2[3] = (char *)"b.txt"; av2[4] = NULL;
    rc = run_capture(utility_cmd_diff_ctx, &ctx, 4, av2, capfile, out, sizeof(out));
    CHECK(rc == 1 && strstr(out, "-beta") != NULL && strstr(out, "+BETA") != NULL,
          "diff -u detects change and returns 1");

    /* 4. -q brief mode -> rc=1 */
    av2[1] = (char *)"-q";
    rc = run_capture(utility_cmd_diff_ctx, &ctx, 4, av2, capfile, out, sizeof(out));
    CHECK(rc == 1 && strstr(out, "differ") != NULL, "diff -q reports differ");

    /* 5. More than 2 -L flags rejected with rc=2 */
    av3[0] = (char *)"diff";
    av3[1] = (char *)"-L"; av3[2] = (char *)"one";
    av3[3] = (char *)"-L"; av3[4] = (char *)"two";
    av3[5] = (char *)"-L"; av3[6] = (char *)"three";
    av3[7] = (char *)"a.txt"; av3[8] = (char *)"b.txt";
    rc = run_capture(utility_cmd_diff_ctx, &ctx, 9, av3, capfile, out, sizeof(out));
    CHECK(rc == 2, "diff rejects >2 -L labels with rc=2");

    /* 6. Binary NUL file rejected with rc=2 */
    av4[0] = (char *)"diff"; av4[1] = (char *)"a.txt"; av4[2] = (char *)"bin.dat"; av4[3] = NULL;
    rc = run_capture(utility_cmd_diff_ctx, &ctx, 3, av4, capfile, out, sizeof(out));
    CHECK(rc == 2, "diff rejects binary NUL input with rc=2");

    /* 7. Traversal blocked under sysroot with rc=2 */
    av5[0] = (char *)"diff"; av5[1] = (char *)"../etc/passwd"; av5[2] = (char *)"a.txt"; av5[3] = NULL;
    rc = run_capture(utility_cmd_diff_ctx, &ctx, 3, av5, capfile, out, sizeof(out));
    CHECK(rc == 2, "diff blocks .. traversal under sysroot");
}

static void test_patch_suite(const char *dir) {
    char p_file[512];
    char target1[512];
    char target2[512];
    char target_create[512];
    char target_rej[512];
    char sym_dir[512];
    char sym_rej[512];
    char buf[4096];
    utility_nullmatter_ctx_t ctx;
    struct stat st;
    char *av[8];
    int rc;

    const char *multi_patch =
        "diff --git a/sub/f1.txt b/sub/f1.txt\n"
        "index 1111111..2222222 100644\n"
        "--- a/sub/f1.txt\t2026-12-30 09:00:00 +0000\n"
        "+++ b/sub/f1.txt\t2026-12-30 09:01:00 +0000\n"
        "@@ -1,2 +1,2 @@\n"
        " hello\n"
        "-world\n"
        "\\ No newline at end of file\n"
        "+layer0\n"
        "\\ No newline at end of file\n"
        "diff --git a/sub/new.txt b/sub/new.txt\n"
        "new file mode 100644\n"
        "--- /dev/null\n"
        "+++ b/sub/new.txt\t2026-12-30 09:01:00 +0000\n"
        "@@ -0,0 +1,2 @@\n"
        "+created1\n"
        "+created2\n";

    const char *bad_hunk_patch =
        "--- a/sub/f1.txt\n"
        "+++ b/sub/f1.txt\n"
        "@@ -1,2 +1,2 @@\n"
        " hello\n"
        "-DOES_NOT_EXIST\n"
        "+BROKEN\n";

    const char *sym_escape_patch =
        "--- a/evil_link/secret.txt\n"
        "+++ b/evil_link/secret.txt\n"
        "@@ -1,1 +1,1 @@\n"
        "-x\n"
        "+y\n";

    memset(&ctx, 0, sizeof(ctx));
    ctx.sysroot = dir;

    sprintf(target1, "%s/sub", dir);
    (void)mkdir(target1, (mode_t)0755);
    sprintf(target1, "%s/sub/f1.txt", dir);
    sprintf(target_create, "%s/sub/new.txt", dir);
    sprintf(target_rej, "%s/sub/f1.txt.rej", dir);
    sprintf(p_file, "%s/multi.patch", dir);

    CHECK(write_file_bytes(target1, "hello\nworld", 11U), "write sub/f1.txt without trailing LF");
    /* Set sticky/setgid bits if permitted to verify fchmod(mode & 0777) strips special bits. */
    (void)chmod(target1, (mode_t)01750);
    CHECK(write_file_bytes(p_file, multi_patch, strlen(multi_patch)), "write multi.patch");

    /* 1. --dry-run succeeds without touching disk */
    av[0] = (char *)"patch"; av[1] = (char *)"-p1"; av[2] = (char *)"--dry-run";
    av[3] = (char *)"-i"; av[4] = p_file; av[5] = NULL;
    rc = utility_cmd_patch_ctx(&ctx, 5, av);
    CHECK(rc == 0, "patch --dry-run succeeds on multi-file git-preamble patch");
    CHECK(read_file_str(target1, buf, sizeof(buf), NULL) && strcmp(buf, "hello\nworld") == 0,
          "patch --dry-run leaves target untouched");
    CHECK(lstat(target_create, &st) != 0, "patch --dry-run does not create new file");

    /* 2. Real apply updates f1.txt (preserving no-EOL), strips sticky/special bits, creates new.txt */
    av[0] = (char *)"patch"; av[1] = (char *)"-p1"; av[2] = (char *)"-i"; av[3] = p_file; av[4] = NULL;
    rc = utility_cmd_patch_ctx(&ctx, 4, av);
    CHECK(rc == 0, "patch -p1 applies multi-file patch cleanly");
    CHECK(read_file_str(target1, buf, sizeof(buf), NULL) && strcmp(buf, "hello\nlayer0") == 0,
          "patch preserves no-EOL byte-exact content");
    CHECK(lstat(target1, &st) == 0 && ((st.st_mode & (mode_t)07000) == 0),
          "patch strips special mode bits (setuid/setgid/sticky)");
    CHECK(read_file_str(target_create, buf, sizeof(buf), NULL) && strcmp(buf, "created1\ncreated2\n") == 0,
          "patch creates /dev/null new file");

    /* 3. Rejected hunk without --allow-partial leaves target untouched, writes .rej, exits 1 */
    sprintf(p_file, "%s/bad.patch", dir);
    CHECK(write_file_bytes(p_file, bad_hunk_patch, strlen(bad_hunk_patch)), "write bad.patch");
    av[0] = (char *)"patch"; av[1] = (char *)"-p1"; av[2] = (char *)"-i"; av[3] = p_file; av[4] = NULL;
    rc = utility_cmd_patch_ctx(&ctx, 4, av);
    CHECK(rc == 1, "patch returns 1 on rejected hunk");
    CHECK(read_file_str(target1, buf, sizeof(buf), NULL) && strcmp(buf, "hello\nlayer0") == 0,
          "rejected hunk without --allow-partial leaves target untouched");
    CHECK(read_file_str(target_rej, buf, sizeof(buf), NULL) && strstr(buf, "DOES_NOT_EXIST") != NULL,
          "rejected hunk writes .rej file");

    /* 4. Pre-existing symlink at -r reject file is blocked (O_NOFOLLOW + lstat -> rc=2) */
    sprintf(sym_rej, "%s/rej_link.rej", dir);
    sprintf(target2, "%s/sub/new.txt", dir);
    (void)unlink(sym_rej);
    CHECK(symlink(target2, sym_rej) == 0, "create reject symlink");
    av[0] = (char *)"patch"; av[1] = (char *)"-p1"; av[2] = (char *)"-i"; av[3] = p_file;
    av[4] = (char *)"-r"; av[5] = (char *)"rej_link.rej"; av[6] = NULL;
    rc = utility_cmd_patch_ctx(&ctx, 6, av);
    CHECK(rc == 2, "patch blocks symlink at -r reject file with rc=2");
    CHECK(read_file_str(target2, buf, sizeof(buf), NULL) && strcmp(buf, "created1\ncreated2\n") == 0,
          "symlink target not overwritten via -r");

    /* 5. Real on-disk intermediate-directory symlink escape is blocked with rc=2 */
    sprintf(sym_dir, "%s/evil_link", dir);
    (void)unlink(sym_dir);
    CHECK(symlink("/tmp", sym_dir) == 0, "create evil_link -> /tmp");
    sprintf(p_file, "%s/sym.patch", dir);
    CHECK(write_file_bytes(p_file, sym_escape_patch, strlen(sym_escape_patch)), "write sym.patch");
    av[0] = (char *)"patch"; av[1] = (char *)"-p1"; av[2] = (char *)"-i"; av[3] = p_file; av[4] = NULL;
    rc = utility_cmd_patch_ctx(&ctx, 4, av);
    CHECK(rc == 2, "patch blocks on-disk intermediate symlink escape with rc=2");
}

static void test_grep_suite(const char *dir) {
    char gf[512];
    char gnul[512];
    char glong[512];
    char capfile[512];
    char out[4096];
    char *big_line;
    utility_nullmatter_ctx_t ctx;
    char *av[8];
    int rc;

    memset(&ctx, 0, sizeof(ctx));
    ctx.sysroot = dir;
    sprintf(gf, "%s/sample.txt", dir);
    sprintf(gnul, "%s/nul.txt", dir);
    sprintf(glong, "%s/long.txt", dir);
    sprintf(capfile, "%s/.gcap", dir);

    /* Final line intentionally lacks trailing '\n'. */
    CHECK(write_file_bytes(gf, "Alpha 100\nbeta 200\nGAMMA_LAST", 29U), "write sample.txt");
    /* Embedded NUL byte before match token. */
    CHECK(write_file_bytes(gnul, "pre\0NEEDLE_AFTER_NUL\n", 21U), "write nul.txt");

    /* Long line > 20 KiB with match near the very end. */
    big_line = (char *)malloc(24000U);
    CHECK(big_line != NULL, "alloc big_line");
    if (big_line) {
        memset(big_line, 'x', 23980U);
        memcpy(big_line + 23980U, "TAIL_HIT_99\n", 12U);
        CHECK(write_file_bytes(glong, big_line, 23992U), "write long.txt");
        free(big_line);
    }

    /* 1. Basic match + -n on final line without trailing '\n' */
    av[0] = (char *)"grep"; av[1] = (char *)"-n"; av[2] = (char *)"GAMMA_LAST"; av[3] = (char *)"sample.txt"; av[4] = NULL;
    rc = run_capture(utility_cmd_grep_ctx, &ctx, 4, av, capfile, out, sizeof(out));
    CHECK(rc == 0 && strstr(out, "3:GAMMA_LAST") != NULL, "grep -n matches final no-LF line");

    /* 2. argv[0] == "egrep" activates ERE alternation without -E */
    av[0] = (char *)"/usr/bin/egrep"; av[1] = (char *)"-c"; av[2] = (char *)"Alpha|beta"; av[3] = (char *)"sample.txt"; av[4] = NULL;
    rc = run_capture(utility_cmd_grep_ctx, &ctx, 4, av, capfile, out, sizeof(out));
    CHECK(rc == 0 && strcmp(out, "2\n") == 0, "argv[0] egrep enables ERE alternation");

    /* 3. argv[0] == "fgrep" treats regex metachars literally */
    av[0] = (char *)"fgrep"; av[1] = (char *)"-q"; av[2] = (char *)"Alpha|beta"; av[3] = (char *)"sample.txt"; av[4] = NULL;
    rc = run_capture(utility_cmd_grep_ctx, &ctx, 4, av, capfile, out, sizeof(out));
    CHECK(rc == 1, "argv[0] fgrep treats | literally");

    /* 4. Empty pattern -e "" matches every line */
    av[0] = (char *)"grep"; av[1] = (char *)"-c"; av[2] = (char *)"-e"; av[3] = (char *)""; av[4] = (char *)"sample.txt"; av[5] = NULL;
    rc = run_capture(utility_cmd_grep_ctx, &ctx, 5, av, capfile, out, sizeof(out));
    CHECK(rc == 0 && strcmp(out, "3\n") == 0, "grep -e \"\" matches all 3 lines");

    /* 5. Embedded NUL byte does NOT truncate line before match */
    av[0] = (char *)"grep"; av[1] = (char *)"-q"; av[2] = (char *)"NEEDLE_AFTER_NUL"; av[3] = (char *)"nul.txt"; av[4] = NULL;
    rc = run_capture(utility_cmd_grep_ctx, &ctx, 4, av, capfile, out, sizeof(out));
    CHECK(rc == 0, "grep fread() matches past embedded NUL byte");

    /* 6. Long line >20 KiB matches without false splitting */
    av[0] = (char *)"grep"; av[1] = (char *)"-c"; av[2] = (char *)"TAIL_HIT_99"; av[3] = (char *)"long.txt"; av[4] = NULL;
    rc = run_capture(utility_cmd_grep_ctx, &ctx, 4, av, capfile, out, sizeof(out));
    CHECK(rc == 0 && strcmp(out, "1\n") == 0, "grep matches >20KiB line cleanly");

    /* 7. BRE backreference \1 fails closed with rc=2 */
    av[0] = (char *)"grep"; av[1] = (char *)"\\(a\\)\\1"; av[2] = (char *)"sample.txt"; av[3] = NULL;
    rc = run_capture(utility_cmd_grep_ctx, &ctx, 3, av, capfile, out, sizeof(out));
    CHECK(rc == 2, "grep rejects unsupported BRE backreference \\1 with rc=2");

    /* 8. Open error returns rc=2 even when another file matched */
    av[0] = (char *)"grep"; av[1] = (char *)"Alpha"; av[2] = (char *)"sample.txt"; av[3] = (char *)"missing_nope.txt"; av[4] = NULL;
    rc = run_capture(utility_cmd_grep_ctx, &ctx, 4, av, capfile, out, sizeof(out));
    CHECK(rc == 2, "grep returns rc=2 if any file fails to open");

    /* 9. -q short-circuits immediately with rc=0 before failing on second file */
    av[0] = (char *)"grep"; av[1] = (char *)"-q"; av[2] = (char *)"Alpha"; av[3] = (char *)"sample.txt"; av[4] = (char *)"missing_nope.txt"; av[5] = NULL;
    rc = run_capture(utility_cmd_grep_ctx, &ctx, 5, av, capfile, out, sizeof(out));
    CHECK(rc == 0, "grep -q short-circuits with rc=0 on first match");
}

static void test_expr_suite(const char *dir) {
    char capfile[512];
    char out[256];
    char *av[8];
    int rc;

    sprintf(capfile, "%s/.ecap", dir);

    /* 1. -- before negative operand: expr -- -5 + 3 => -2 (rc=0) */
    av[0] = (char *)"expr"; av[1] = (char *)"--"; av[2] = (char *)"-5"; av[3] = (char *)"+"; av[4] = (char *)"3"; av[5] = NULL;
    rc = run_capture(utility_cmd_expr_ctx, NULL, 5, av, capfile, out, sizeof(out));
    CHECK(rc == 0 && strcmp(out, "-2\n") == 0, "expr -- -5 + 3 prints -2 and returns 0");

    /* 2. Zero result returns rc=1 */
    av[0] = (char *)"expr"; av[1] = (char *)"5"; av[2] = (char *)"-"; av[3] = (char *)"5"; av[4] = NULL;
    rc = run_capture(utility_cmd_expr_ctx, NULL, 4, av, capfile, out, sizeof(out));
    CHECK(rc == 1 && strcmp(out, "0\n") == 0, "expr 5 - 5 prints 0 and returns 1");

    /* 3. --wrap32 wraps 0x7FFFFFFF + 1 to -2147483648 (rc=0), and 0xFFFFFFFF + 1 to 0 (rc=1) */
    av[0] = (char *)"expr"; av[1] = (char *)"--wrap32"; av[2] = (char *)"0xFFFFFFFF"; av[3] = (char *)"+"; av[4] = (char *)"1"; av[5] = NULL;
    rc = run_capture(utility_cmd_expr_ctx, NULL, 5, av, capfile, out, sizeof(out));
    CHECK(rc == 1 && strcmp(out, "0\n") == 0, "expr --wrap32 wrapped zero returns rc=1");

    /* 4. --u64 formats large 64-bit unsigned without %llu */
    av[0] = (char *)"expr"; av[1] = (char *)"--u64"; av[2] = (char *)"0"; av[3] = (char *)"-"; av[4] = (char *)"1"; av[5] = NULL;
    rc = run_capture(utility_cmd_expr_ctx, NULL, 5, av, capfile, out, sizeof(out));
    CHECK(rc == 0 && strcmp(out, "18446744073709551615\n") == 0, "expr --u64 formats UINT64_MAX cleanly");

    /* 5. Empty arguments -> rc=2 */
    av[0] = (char *)"expr"; av[1] = NULL;
    rc = run_capture(utility_cmd_expr_ctx, NULL, 1, av, capfile, out, sizeof(out));
    CHECK(rc == 2, "expr empty args returns rc=2");

    /* 6. Unsupported string operator -> rc=2 */
    av[0] = (char *)"expr"; av[1] = (char *)"length"; av[2] = (char *)"abc"; av[3] = NULL;
    rc = run_capture(utility_cmd_expr_ctx, NULL, 3, av, capfile, out, sizeof(out));
    CHECK(rc == 2, "expr rejects unsupported string op with rc=2");

    /* 7. Signed 64-bit overflow -> rc=2 */
    av[0] = (char *)"expr"; av[1] = (char *)"9223372036854775807"; av[2] = (char *)"+"; av[3] = (char *)"1"; av[4] = NULL;
    rc = run_capture(utility_cmd_expr_ctx, NULL, 4, av, capfile, out, sizeof(out));
    CHECK(rc == 2, "expr checked64 overflow returns rc=2");
}

int main(void) {
    char workdir[256];
    sprintf(workdir, "/tmp/arch_utils_lockdown_test_%lu", (unsigned long)getpid());
    (void)mkdir(workdir, (mode_t)0700);

    test_nullmatter_registry();
    test_diff_suite(workdir);
    test_patch_suite(workdir);
    test_grep_suite(workdir);
    test_expr_suite(workdir);

    printf("[LOCKDOWN] Passed: %lu | Failed: %lu\n", g_pass, g_fail);
    return (g_fail == 0UL) ? 0 : 1;
}
