/******************************************************************************
 * Filename:    test_perlz_rescue.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 2 & Phase 3 Dual-Engine `perlz` Lexer/Parser Rescue
 *              & Differential Sanity Suite ([PLEX-01..06], [PPAR-01..06]).
 *              Pure ANSI C89, zero <ctype.h>, zero external libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_api_abi.h"
#include "perlz_internal.h"
#include "perlz_lexer.h"
#include "utility_aderegt_lens.h"

static int g_pass = 0;
static int g_fail = 0;

static void check_out(int cond, const char *name, const char *got) {
    if (cond) {
        printf("  [PASS] %s\n", name);
        g_pass++;
    } else {
        printf("  [FAIL] %s (got='%s')\n", name, got ? got : "<null>");
        g_fail++;
    }
}

static void check(int cond, const char *name) {
    check_out(cond, name, "");
}

static int run_perlz_str(const char *code, char *out_buf, size_t out_cap) {
    perlz_cfg_t cfg;
    perlz_prog_t *prog = NULL;
    perlz_result_t res;
    FILE *fp;
    utility_i32_t rc;
    size_t n;

    perlz_cfg_init(&cfg);
    rc = perlz_compile(&cfg, code, strlen(code), &prog, &res);
    if (rc != PERLZ_OK) {
        if (out_buf && out_cap > 0U) {
            (void)snprintf(out_buf, out_cap, "COMPILE_ERR:%lu:%lu:%s",
                           (unsigned long)res.err_line, (unsigned long)res.err_col,
                           res.err_msg);
        }
        return -1;
    }

    fp = tmpfile();
    if (fp == NULL) {
        perlz_prog_destroy(prog);
        return -1;
    }

    rc = perlz_vm_run_ex(prog, &cfg, NULL, fp, NULL, stderr, NULL, 0U, &res);
    rewind(fp);
    if (out_buf && out_cap > 0U) {
        n = fread(out_buf, 1U, out_cap - 1U, fp);
        out_buf[n] = '\0';
    }
    fclose(fp);
    perlz_prog_destroy(prog);
    return (rc == PERLZ_OK) ? 0 : -1;
}

static void test_phase2_dual_stage_lexer(void) {
    char out[256];
    FILE *fp;
    char dump_buf[2048];
    size_t n;

    /* PLEX-01: Division `/` vs regex `/pat/` disambiguation */
    check(run_perlz_str(
        "my $a = 20; my $b = 4; my $q = $a / $b; "
        "my $s = 'foo123'; my $m = ($s =~ /([0-9]+)/) ? $1 : 'no'; "
        "print \"$q:$m\";",
        out, sizeof(out)) == 0 && strcmp(out, "5:123") == 0,
        "[PLEX-01] division '/' and regex '/pat/' disambiguated cleanly");

    /* PLEX-02: Nested paired delimiters m{a{b}c}, s{foo{1}}{bar{2}}g */
    check_out(run_perlz_str(
        "my $x = 'a{b}c'; my $ok = ($x =~ m{a\\{b\\}c}) ? 1 : 0; "
        "my $y = 'foo{1} and foo{1}'; $y =~ s{foo\\{1\\}}{bar{2}}g; "
        "print \"$ok:$y\";",
        out, sizeof(out)) == 0 && strcmp(out, "1:bar{2} and bar{2}") == 0,
        "[PLEX-02] nested paired delimiters m{} and s{}{}g", out);

    /* PLEX-03: q[...] and qq{...} quote-like operators with nested brackets */
    check(run_perlz_str(
        "my $name = 'perlz'; "
        "my $lit = q[a[b]c $name]; "
        "my $interp = qq{hi $name!}; "
        "print \"$lit|$interp\";",
        out, sizeof(out)) == 0 && strcmp(out, "a[b]c $name|hi perlz!") == 0,
        "[PLEX-03] q[...] literal and qq{...} interpolated quote-like ops");

    /* PLEX-04: X-ray --dump-tokens emits REGEX & QUOTELIKE cleanly */
    fp = tmpfile();
    check(fp != NULL && perlz_lexer_dump_tokens(
        "my $x = 10 / 2; if ($s =~ m{a{b}c}i) { my $t = q[ok]; }\n",
        strlen("my $x = 10 / 2; if ($s =~ m{a{b}c}i) { my $t = q[ok]; }\n"),
        fp) == 0,
        "[PLEX-04] perlz_lexer_dump_tokens succeeded");
    if (fp != NULL) {
        rewind(fp);
        n = fread(dump_buf, 1U, sizeof(dump_buf) - 1U, fp);
        dump_buf[n] = '\0';
        fclose(fp);
        check(strstr(dump_buf, "REGEX") != NULL && strstr(dump_buf, "QUOTELIKE") != NULL &&
              strstr(dump_buf, "SUMMARY tokens=") != NULL,
              "[PLEX-05] --dump-tokens distinguishes REGEX, QUOTELIKE, and SUMMARY");
    }
}

static void test_phase3_parser_rescue(void) {
    char out[256];

    /* PPAR-01: Secondary double-quote interpolation: $u->{name}, $a->[0], ${var} */
    check_out(run_perlz_str(
        "my $u = { name => 'chris', scores => [10, 42] }; "
        "my $tag = 'v1'; "
        "print \"hi $u->{name} ${tag} $u->{scores}->[1]\";",
        out, sizeof(out)) == 0 && strcmp(out, "hi chris v1 42") == 0,
        "[PPAR-01] secondary \"...\" interpolation desugars $u->{name}, ${tag}, $u->{scores}->[1]", out);

    /* PPAR-02: Unified postfix chains $a->{k}[0]->($x) & bareword hash keys $h{bare} */
    check_out(run_perlz_str(
        "my %h = (bare => 7); "
        "my $fn = sub ($v) { return $v * 3; }; "
        "my $a = { k => [ $fn ] }; "
        "my $r = $a->{k}[0]->($h{bare}); "
        "print $r;",
        out, sizeof(out)) == 0 && strcmp(out, "21") == 0,
        "[PPAR-02] unified postfix chain $a->{k}[0]->($h{bare}) == 21", out);

    /* PPAR-03: keys %$ref, values %$ref, and @$ref deref */
    check_out(run_perlz_str(
        "my $href = { alpha => 1, beta => 2 }; "
        "my @ks = keys %$href; "
        "my $aref = [ 10, 20, 30 ]; "
        "my @copy = @$aref; "
        "print scalar(@ks) . ':' . scalar(@copy);",
        out, sizeof(out)) == 0 && strcmp(out, "2:3") == 0,
        "[PPAR-03] keys %$ref and @$ref arrayref deref", out);

    /* PPAR-04: Trailing statement modifiers (next if, last unless, assignment if/unless) */
    check_out(run_perlz_str(
        "my $sum = 0; "
        "my $i = 0; "
        "while ($i < 6) { "
        "  $i = $i + 1; "
        "  next if $i == 3; "
        "  $sum = $sum + $i if $i <= 5; "
        "} "
        "my $flag = 1; "
        "$flag = 99 unless $sum == 12; "
        "print \"$sum:$flag\";",
        out, sizeof(out)) == 0 && strcmp(out, "12:1") == 0,
        "[PPAR-04] trailing statement modifiers (next if, assign if/unless)", out);

    /* FIX-05: Unified simple-statement modifiers (condition evaluated strictly BEFORE body) */
    check_out(run_perlz_str(
        "my $line = 'status: clean_perlz'; "
        "say $line if $line =~ m{clean_perlz}; "
        "print 'nope' if 0; "
        "say 'yes' unless 0;",
        out, sizeof(out)) == 0 && strcmp(out, "status: clean_perlz\nyes\n") == 0,
        "[FIX-05a] say/print trailing if/unless evaluates condition before body", out);

    check_out(run_perlz_str(
        "my @a = (1); "
        "my $flag = 1; "
        "push @a, 99 if $flag; "
        "push @a, 77 unless $flag; "
        "my $s = 'aaa'; "
        "$s =~ s/a/b/g unless $flag; "
        "my $t = 'aaa'; "
        "$t =~ s/a/b/g if $flag; "
        "print scalar(@a) . ':' . $a[1] . ':' . $s . ':' . $t;",
        out, sizeof(out)) == 0 && strcmp(out, "2:99:aaa:bbb") == 0,
        "[FIX-05b] push @a, 99 if $flag and $s =~ s/a/b/ unless/if $flag", out);

    check_out(run_perlz_str(
        "my $a = 1; my $b = 2; say $a $b;",
        out, sizeof(out)) != 0,
        "[FIX-05c] malformed 'say $a $b;' still rejected cleanly", out);
}

static void test_differential_lib_perlz_scan(void) {
    static const char *const pm_files[] = {
        "lib/perlz/strict.pm",
        "lib/perlz/warnings.pm",
        "lib/perlz/Exporter.pm",
        "lib/perlz/Carp.pm",
        "lib/perlz/Cwd.pm",
        "lib/perlz/File/Basename.pm",
        "lib/perlz/File/Spec.pm",
        "lib/perlz/File/Path.pm",
        "lib/perlz/File/Copy.pm",
        "lib/perlz/File/Find.pm",
        "lib/perlz/List/Util.pm",
        "lib/perlz/Scalar/Util.pm",
        "lib/perlz/Data/Dumper.pm",
        "lib/perlz/Text/ParseWords.pm",
        "lib/perlz/Getopt/Long.pm",
        "lib/perlz/FFI/C89.pm",
        "lib/perlz/Perlz/ExtBuild.pm"
    };
    size_t i;
    size_t nfiles = sizeof(pm_files) / sizeof(pm_files[0]);
    size_t balanced_ok = 0U;
    size_t dump_ok = 0U;

    for (i = 0U; i < nfiles; ++i) {
        FILE *fp = fopen(pm_files[i], "rb");
        long sz;
        char *buf;
        size_t got;
        utility_slice_t sl;
        ade_lens_scan_report_t rep;
        FILE *sink;

        if (fp == NULL) continue;
        (void)fseek(fp, 0L, SEEK_END);
        sz = ftell(fp);
        rewind(fp);
        buf = (char *)malloc((size_t)sz + 1U);
        if (buf == NULL) { fclose(fp); continue; }
        got = (sz > 0L) ? fread(buf, 1U, (size_t)sz, fp) : 0U;
        buf[got] = '\0';
        fclose(fp);

        sl.data = buf;
        sl.len  = got;
        if (ade_lens_scan_struct(sl, 1, &rep) == 0 && rep.balanced == 1U) {
            balanced_ok++;
        } else {
            printf("  [DIAG] %s unbalanced at %lu:%lu (%s)\n",
                   pm_files[i], (unsigned long)rep.first_anomaly.line,
                   (unsigned long)rep.first_anomaly.col, rep.first_anomaly.message);
        }

        sink = tmpfile();
        if (sink != NULL) {
            if (perlz_lexer_dump_tokens(buf, got, sink) == 0) {
                dump_ok++;
            }
            fclose(sink);
        }
        free(buf);
    }

    check(balanced_ok == nfiles,
          "[PPAR-05] a-de-regt structural scan balanced on all 17 lib/perlz/*.pm modules");
    check(dump_ok == nfiles,
          "[PLEX-06] perlz --dump-tokens clean on all 17 lib/perlz/*.pm modules");
}

int main(void) {
    printf("=== Phase 2 & 3 perlz Dual-Stage Lexer/Parser Rescue Suite ===\n");
    test_phase2_dual_stage_lexer();
    test_phase3_parser_rescue();
    test_differential_lib_perlz_scan();
    printf("Summary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
