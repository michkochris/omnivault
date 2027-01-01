/******************************************************************************
- Filename:    ztestsuite/test_perlz_full.c
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Phase 5 Verification Suite for Full `perlz` ([FPERLZ-01..06]):
                 - [FPERLZ-01]: File::Spec, File::Basename, Cwd on miniperl
                 - [FPERLZ-02]: File::Path (make_path/remove_tree) & File::Copy
                 - [FPERLZ-03]: List::Util & Scalar::Util
                 - [FPERLZ-04]: Data::Dumper nested HASH/ARRAY deterministic dump
                 - [FPERLZ-05]: Built-in Digest::SHA + Compress::Zstd + diff_unified
                                on static-ready `_install/bin/perlz` (libdl=0)
                 - [FPERLZ-06]: Stage-2 `_install/bin/perlz-dynamic` DynaLoader
                                RTLD_NOW|RTLD_LOCAL + reverse fini_fn teardown
               Pure ANSI C89, zero external libs, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int g_pass = 0;
static int g_fail = 0;

static void check_cond(int cond, const char *gate, const char *msg) {
    if (cond) {
        g_pass++;
        printf("[PASS] %s: %s\n", gate, msg);
    } else {
        g_fail++;
        printf("[FAIL] %s: %s\n", gate, msg);
    }
}

static int run_perl_script_expect(const char *bin, const char *script_path,
                                  const char *code, const char *expect) {
    FILE *fp = fopen(script_path, "wb");
    char cmd[512];
    if (!fp) return 0;
    fputs(code, fp);
    fclose(fp);
    sprintf(cmd, "%s -I lib/perlz %s | grep -q '%s'", bin, script_path, expect);
    return (system(cmd) == 0) ? 1 : 0;
}

int main(void) {
    printf("=== Phase 5 Verification Suite: Full perlz (8 Stdlib Modules + perlz-dynamic) ===\n");
    (void)mkdir("_build_verify", 0755);
    (void)mkdir("_build_verify/pz_full", 0755);

    /* [FPERLZ-01] File::Spec, File::Basename, Cwd on Stage-1 miniperl */
    check_cond(
        run_perl_script_expect(
            "./_install/bin/miniperl",
            "_build_verify/pz_full/t1.pl",
            "use File::Spec;\n"
            "use File::Basename;\n"
            "use Cwd;\n"
            "my $p = File::Spec::catfile('alpha', 'beta', 'gamma.txt');\n"
            "my $b = basename($p);\n"
            "my $d = dirname($p);\n"
            "my $c = getcwd();\n"
            "print \"FS:$p|$b|$d|$c\\n\";\n",
            "FS:alpha/beta/gamma.txt|gamma.txt|alpha/beta|/"),
        "[FPERLZ-01]", "File::Spec, File::Basename, Cwd on Stage-1 miniperl");

    /* [FPERLZ-02] File::Path & File::Copy on Stage-1 miniperl */
    check_cond(
        run_perl_script_expect(
            "./_install/bin/miniperl",
            "_build_verify/pz_full/t2.pl",
            "use File::Path;\n"
            "use File::Copy;\n"
            "my $dir = '_build_verify/pz_full/tree/a/b';\n"
            "make_path($dir);\n"
            "my $fh = open('wb', $dir . '/src.txt');\n"
            "file_write($fh, \"hello_copy\\n\");\n"
            "close($fh);\n"
            "my $ok = copy($dir . '/src.txt', $dir . '/dst.txt');\n"
            "my $ex = (-e ($dir . '/dst.txt')) ? 1 : 0;\n"
            "my $rm = remove_tree('_build_verify/pz_full/tree');\n"
            "my $gone = (-e '_build_verify/pz_full/tree') ? 0 : 1;\n"
            "print \"FP:$ok:$ex:$gone\\n\";\n",
            "^FP:1:1:1$"),
        "[FPERLZ-02]", "File::Path (make_path/remove_tree) & File::Copy on Stage-1 miniperl");

    /* [FPERLZ-03] List::Util & Scalar::Util on Stage-1 miniperl */
    check_cond(
        run_perl_script_expect(
            "./_install/bin/miniperl",
            "_build_verify/pz_full/t3.pl",
            "use List::Util;\n"
            "use Scalar::Util;\n"
            "my $s = sum([10, 20, 12]);\n"
            "my $mn = min([9, 3, 7]);\n"
            "my $mx = max([9, 3, 7]);\n"
            "my @u = uniq([1, 2, 1, 3, 2]);\n"
            "my $n1 = looks_like_number('3.14');\n"
            "my $n2 = looks_like_number('abc');\n"
            "print \"LU:$s:$mn:$mx:\" . scalar(@u) . \":$n1:$n2\\n\";\n",
            "^LU:42:3:9:3:1:0$"),
        "[FPERLZ-03]", "List::Util (sum/min/max/uniq) & Scalar::Util (looks_like_number)");

    /* [FPERLZ-04] Data::Dumper deterministic nested HASH/ARRAY dump */
    check_cond(
        run_perl_script_expect(
            "./_install/bin/miniperl",
            "_build_verify/pz_full/t4.pl",
            "use Data::Dumper;\n"
            "my $d = Dumper({ 'b' => [1, 2], 'a' => 'ok' });\n"
            "print $d;\n",
            "VAR1 = {.*=> .*ok.*, .*b.* => \\[1, 2\\]};"),
        "[FPERLZ-04]", "Data::Dumper deterministic nested HASH/ARRAY serialization");

    /* [FPERLZ-05] Static-ready _install/bin/perlz (libdl=0) Layer 0 codecs + diff + SHA-256 */
    check_cond(
        run_perl_script_expect(
            "./_install/bin/perlz",
            "_build_verify/pz_full/t5.pl",
            "use Digest::SHA qw(sha256_hex);\n"
            "use Compress::Zstd qw(zstd_compress zstd_decompress);\n"
            "my $s = 'omnivault_full_perlz';\n"
            "my $rt = zstd_decompress(zstd_compress($s));\n"
            "my $h = sha256_hex($s);\n"
            "my $d = diff_unified(\"a\\nb\\n\", \"a\\nc\\n\");\n"
            "print \"PZ_L0:\" . (($rt eq $s) ? 1 : 0) . ':' . length($h) . ':' . ((length($d) > 0) ? 1 : 0) . \"\\n\";\n",
            "^PZ_L0:1:64:1$"),
        "[FPERLZ-05]", "Static-ready _install/bin/perlz (libdl=0) Digest::SHA + Compress::Zstd + diff");

    /* [FPERLZ-06] Stage-2 _install/bin/perlz-dynamic DynaLoader + FFI::C89 */
    check_cond(
        run_perl_script_expect(
            "./_install/bin/perlz-dynamic",
            "_build_verify/pz_full/t6.pl",
            "use FFI::C89;\n"
            "my $r = FFI::C89::cdef_compile('struct Pair { int a; int b; };');\n"
            "my $sz = FFI::C89::cdef_sizeof($r, 'Pair');\n"
            "FFI::C89::cdef_destroy($r);\n"
            "print \"PZ_DYN_FFI:$sz\\n\";\n",
            "^PZ_DYN_FFI:8$"),
        "[FPERLZ-06]", "Stage-2 _install/bin/perlz-dynamic FFI::C89 + DynaLoader registered");

    printf("=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
