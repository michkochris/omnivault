/******************************************************************************
 * Filename:    test_aderegt_lens.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 1 Unit Suite for Layer 0 `utility_aderegt_color` &
 *              `utility_aderegt_lens` ([ADE-01..05], Pure ANSI C89).
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_aderegt_color.h"
#include "utility_aderegt_lens.h"

static int g_pass = 0;
static int g_fail = 0;

static void check(int cond, const char *name) {
    if (cond) {
        printf("  [PASS] %s\n", name);
        g_pass++;
    } else {
        printf("  [FAIL] %s\n", name);
        g_fail++;
    }
}

static void test_color_and_csi_strip(void) {
    const ade_color_theme_t *ansi = ade_color_theme_get(1);
    const ade_color_theme_t *plain = ade_color_theme_get(0);
    const char *raw = "\033[1;36m[PASS]\033[0m value=\033[95m42\033[0m";
    char out[128];
    size_t n;

    check(ansi->cyan_bold[0] == '\033', "ANSI theme provides cyan_bold escape");
    check(plain->cyan_bold[0] == '\0', "Plain theme emits empty strings");
    n = ade_color_strip_csi(raw, strlen(raw), out, sizeof(out));
    check(n == 15U && strcmp(out, "[PASS] value=42") == 0,
          "CSI stripper removes SGR escapes cleanly");
}

static void test_structural_scanner_perl_and_c89(void) {
    ade_lens_scan_report_t rep;
    utility_slice_t sl;
    const char *perl_ok =
        "my @a = qw(alpha beta gamma);\n"
        "my $last = $#a; # comment with unbalanced ( [ {\n"
        "if ($x =~ m{a{b}c} && $y =~ s{foo}{bar}g) { print \"ok\\n\"; }\n";
    const char *perl_bad = "sub f {\n  my @x = (1, 2];\n}\n";
    const char *perl_unterm = "my $s = \"unterminated;\n";
    const char *c89_ok = "/* unbalanced ( [ { */\nint f(void) { return 0; }\n";

    sl.data = perl_ok;
    sl.len  = strlen(perl_ok);
    check(ade_lens_scan_struct(sl, 1, &rep) == 0 && rep.balanced == 1U && rep.anomaly_count == 0U,
          "Perl balanced scan handles qw(), $#arr, # comments, nested m{a{b}c}, s{foo}{bar}");

    sl.data = perl_bad;
    sl.len  = strlen(perl_bad);
    check(ade_lens_scan_struct(sl, 1, &rep) == 0 && rep.balanced == 0U &&
          rep.first_anomaly.kind == ADE_ANOMALY_MISMATCHED_CLOSE &&
          rep.first_anomaly.line == 2U && rep.first_anomaly.expected == ')' &&
          rep.first_anomaly.found == ']',
          "Perl mismatch scan pinpoints line 2 expected ')' found ']'");

    sl.data = perl_unterm;
    sl.len  = strlen(perl_unterm);
    check(ade_lens_scan_struct(sl, 1, &rep) == 0 && rep.balanced == 0U &&
          rep.first_anomaly.kind == ADE_ANOMALY_UNTERMINATED_STRING,
          "Perl scan detects unterminated string literal");

    sl.data = c89_ok;
    sl.len  = strlen(c89_ok);
    check(ade_lens_scan_struct(sl, 0, &rep) == 0 && rep.balanced == 1U,
          "C89 balanced scan ignores delimiters inside /* ... */ comments");
}

static void test_stream_lens(void) {
    FILE *fp;
    char buf[512];
    size_t n;
    const char *line = "TOK 12:4 SIGIL $foo ERROR PASS 42 \"hi\"\n";
    utility_slice_t sl;

    sl.data = line;
    sl.len  = strlen(line);

    fp = tmpfile();
    ade_lens_stream_line(fp, sl, 1);
    rewind(fp);
    n = fread(buf, 1U, sizeof(buf) - 1U, fp);
    buf[n] = '\0';
    fclose(fp);
    check(strstr(buf, "\033[1;36m$") != NULL &&
          strstr(buf, "\033[1;91mERROR") != NULL &&
          strstr(buf, "\033[1;92mPASS") != NULL,
          "Stream lens colorizes sigils, ERROR, and PASS");

    fp = tmpfile();
    ade_lens_stream_line(fp, sl, 0);
    rewind(fp);
    n = fread(buf, 1U, sizeof(buf) - 1U, fp);
    buf[n] = '\0';
    fclose(fp);
    check(strstr(buf, "\033[") == NULL && strcmp(buf, line) == 0,
          "Stream lens emits zero escapes when use_color=0");
}

int main(void) {
    printf("=== Phase 1 Layer 0 a-de-regt Lens Suite ===\n");
    test_color_and_csi_strip();
    test_structural_scanner_perl_and_c89();
    test_stream_lens();
    printf("Summary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
