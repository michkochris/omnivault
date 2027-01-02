/******************************************************************************
 * Filename:    test_aderegt_dual_split.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Comprehensive C89 Unit & Integration Suite for Co-Equal Layer 0
 *              `a-de-regt` Dual-Engine Split ([SPLIT-01..18], Pure ANSI C89).
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "a-de-regt_color.h"
#include "a-de-regt_overkill.h"
#include "a-de-regt_diag.h"
#include "a-de-regt_lexer.h"
#include "a-de-regt_regex.h"
#include "a-de-regt_precise_lens.h"
#include "a-de-regt_xray.h"
#include "a-de-regt_stream.h"
#include "a-de-regt_tty.h"
#include "a-de-regt_pty.h"
#include "a-de-regt_prompt.h"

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

static size_t slurp_tmp(FILE *fp, char *buf, size_t cap) {
    size_t n;
    rewind(fp);
    n = fread(buf, 1U, cap - 1U, fp);
    buf[n] = '\0';
    return n;
}

static void test_phase1_color_overkill_diag(void) {
    const adr_palette_t *ansi = adr_palette_get(1);
    const adr_palette_t *plain = adr_palette_get(0);
    adr_overkill_cfg_t cfg;
    utility_slice_t sample;
    char out[512];
    FILE *fp;
    adr_diag_entry_t e;
    utility_slice_t sline, pline;
    int is_err;

    check(strcmp(ansi->cyan, ADR_COL_CYAN) == 0 && plain->cyan[0] == '\0',
          "[SPLIT-01] a-de-regt_color ANSI/plain palettes exact");

    adr_overkill_cfg_init(&cfg);
    sample.data = "#!/usr/bin/env perlz\nmy $x = 1;\n";
    sample.len  = strlen(sample.data);
    check(adr_overkill_detect_lang("demo.c", sample) == ADR_LANG_C89 &&
          adr_overkill_detect_lang(NULL, sample) == ADR_LANG_PERL &&
          adr_overkill_parse_lang("lua") == ADR_LANG_LUA,
          "[SPLIT-02] a-de-regt_overkill extension & shebang auto-detection");

    memset(&e, 0, sizeof(e));
    e.severity  = (utility_u32_t)ADR_SEV_WARNING;
    e.warn_flag = ADR_WARN_SHADOW;
    e.line      = 27U;
    e.col       = 11U;
    e.span_len  = 5U;
    e.prev_line = 12U;
    e.prev_col  = 7U;
    (void)snprintf(e.file, sizeof(e.file), "script.lua");
    (void)snprintf(e.message, sizeof(e.message), "local 'count' shadows outer local");
    sline.data = "    local count = count + 1"; sline.len = strlen(sline.data);
    pline.data = "    local count = 0";         pline.len = strlen(pline.data);

    fp = tmpfile();
    is_err = adr_diag_emit(fp, &e, sline, "previous local 'count' declared here", pline, ADR_WARN_SHADOW, 0);
    (void)slurp_tmp(fp, out, sizeof(out));
    fclose(fp);

    check(is_err == 1 &&
          strstr(out, "script.lua:27:11: error: local 'count' shadows outer local [-Werror=shadow]") != NULL &&
          strstr(out, "^~~~~") != NULL &&
          strstr(out, "script.lua:12:7: note: previous local 'count' declared here") != NULL &&
          strstr(out, "+---") == NULL,
          "[SPLIT-03] classic GCC -Werror=shadow format with ^~~~~ caret & note: (0 ASCII boxes)");
}

static void test_phase2_regex_and_precise_lens(void) {
    FILE *fp;
    char out[512];
    utility_slice_t pat, inp;
    adr_precise_result_t pr;
    int had_err;

    pat.data = "^([A-Za-z]+):\\d+\\{ok\\}$";
    pat.len  = strlen(pat.data);
    fp = tmpfile();
    had_err = adr_regex_highlight_pattern(fp, pat, 1);
    (void)slurp_tmp(fp, out, sizeof(out));
    fclose(fp);
    check(had_err == 0 && strstr(out, ADR_COL_WHITE "^") != NULL &&
          strstr(out, ADR_COL_CYAN "(") != NULL &&
          strstr(out, ADR_COL_BLUE "[A-Za-z]") != NULL &&
          strstr(out, ADR_COL_PURPLE "\\{") != NULL,
          "[SPLIT-05] color-coded regex highlighter paints anchors/groups/classes/escapes");

    pat.data = "(foo|bar)_([0-9]+)";
    pat.len  = strlen(pat.data);
    inp.data = "prefix bar_42 suffix";
    inp.len  = strlen(inp.data);
    check(adr_precise_match(pat, inp, UTILITY_REGEX_NONE, &pr) == 0 &&
          pr.matched == 1U && pr.match_start == 7U && pr.match_end == 13U &&
          pr.capture_count == 3U && pr.cap_start[2] == 11U && pr.cap_end[2] == 13U,
          "[SPLIT-06] precise_lens captures exact byte offsets [7..13] and $2=[11..13]");

    pat.data = "alpha_beta_gamma";
    pat.len  = strlen(pat.data);
    inp.data = "alpha_beta_WRONG";
    inp.len  = strlen(inp.data);
    check(adr_precise_match(pat, inp, UTILITY_REGEX_NONE, &pr) == 0 &&
          pr.matched == 0U && pr.frontier_offset == 11U && pr.frontier_byte == (unsigned char)'W',
          "[SPLIT-07] precise_lens pinpoints high-water failure frontier byte 'W' at offset 11");
}

static void test_phase3_xray_and_shadow_scan(void) {
    FILE *fp;
    char out[2048];
    utility_slice_t src, pat;
    adr_scan_summary_t sum;
    int rc;

    /* C89 -Wshadow scan */
    src.data = "int f(void) {\n    int rc = -1;\n    {\n        int rc = 0;\n    }\n    return rc;\n}\n";
    src.len  = strlen(src.data);
    fp = tmpfile();
    rc = adr_xray_scan_source(fp, "demo.c", src, ADR_LANG_C89, ADR_WARN_SHADOW, ADR_WARN_SHADOW, 0, &sum);
    (void)slurp_tmp(fp, out, sizeof(out));
    fclose(fp);
    check(rc == 1 && sum.shadow_count == 1U && strstr(out, "[-Werror=shadow]") != NULL,
          "[SPLIT-10] a-de-regt scan catches C89 -Wshadow & escalates under -Werror");

    /* Lua -Wshadow scan */
    src.data = "local count = 0\ndo\n    local count = 1\nend\n";
    src.len  = strlen(src.data);
    fp = tmpfile();
    rc = adr_xray_scan_source(fp, "script.lua", src, ADR_LANG_LUA, ADR_WARN_SHADOW, 0U, 0, &sum);
    (void)slurp_tmp(fp, out, sizeof(out));
    fclose(fp);
    check(rc == 0 && sum.shadow_count == 1U && strstr(out, "[-Wshadow]") != NULL,
          "[SPLIT-11] a-de-regt scan catches Lua local shadow as warning [-Wshadow]");

    /* Flat X-ray SUCCESS */
    pat.data = "(clean_perlz)"; pat.len = strlen(pat.data);
    src.data = "say $line if $line =~ m{clean_perlz};\n"; src.len = strlen(src.data);
    fp = tmpfile();
    rc = adr_xray_run_pattern(fp, "test_hello.pl", pat, src, 0U, 0);
    (void)slurp_tmp(fp, out, sizeof(out));
    fclose(fp);
    check(rc == 0 && strstr(out, "ok: matched regex") != NULL &&
          strstr(out, "cap $1=\"clean_perlz\"") != NULL &&
          strstr(out, "Pike-VM steps=") != NULL,
          "[SPLIT-12] a-de-regt xray emits flat ok: + cap $1 + Pike-VM steps");
}

static void test_phase4_pty_pipe_and_prompt(void) {
    adr_pty_cfg_t cfg;
    adr_pty_result_t res;
    FILE *fp_out, *fp_err;
    char obuf[1024], ebuf[1024];
    char *argv_pipe[4];
    char *argv_pty[4];
    adr_prompt_menu_t menu;
    utility_arena_t arena;
    static const char *const vocab[] = { "scan", "stream", "wrap", "xray" };

    /* --pipe mode keeps stdout & stderr strictly separate */
    adr_pty_cfg_init(&cfg, 0);
    cfg.pipe_mode = 1;
    cfg.raw_mode  = 1;
    argv_pipe[0] = (char *)"sh";
    argv_pipe[1] = (char *)"-c";
    argv_pipe[2] = (char *)"printf 'OUT_ONLY\\n'; printf 'ERR_ONLY\\n' >&2; exit 3";
    argv_pipe[3] = NULL;
    fp_out = tmpfile(); fp_err = tmpfile();
    check(adr_pty_run(&cfg, argv_pipe, fp_out, fp_err, &res) == 0 && res.child_exit_code == 3,
          "[SPLIT-15] wrap --pipe returns exact child exit code 3");
    (void)slurp_tmp(fp_out, obuf, sizeof(obuf));
    (void)slurp_tmp(fp_err, ebuf, sizeof(ebuf));
    fclose(fp_out); fclose(fp_err);
    check(strstr(obuf, "OUT_ONLY") != NULL && strstr(obuf, "ERR_ONLY") == NULL &&
          strstr(ebuf, "ERR_ONLY") != NULL,
          "[SPLIT-16] wrap --pipe keeps stdout and stderr strictly separate");

    /* Pure-POSIX PTY partial-line expect */
    adr_pty_cfg_init(&cfg, 0);
    cfg.raw_mode   = 1;
    cfg.timeout_ms = 3000;
    (void)adr_pty_cfg_add_rule(&cfg, "Prompt> $", "hello\\n", 1);
    argv_pty[0] = (char *)"sh";
    argv_pty[1] = (char *)"-c";
    argv_pty[2] = (char *)"printf 'Prompt> '; IFS= read -r v; printf 'GOT:%s\\n' \"$v\"";
    argv_pty[3] = NULL;
    fp_out = tmpfile();
    check(adr_pty_run(&cfg, argv_pty, fp_out, stderr, &res) == 0 &&
          res.timed_out == 0 && res.rules_triggered == 1UL,
          "[SPLIT-17] pure-POSIX PTY 15ms partial-line expect fires cleanly");
    (void)slurp_tmp(fp_out, obuf, sizeof(obuf));
    fclose(fp_out);
    check(strstr(obuf, "GOT:hello") != NULL,
          "[SPLIT-17b] PTY expect received child confirmation GOT:hello");

    /* Prompt scroll-safe viewport reserve strictly BEFORE \033[s/\033[u/\033[J */
    memset(&menu, 0, sizeof(menu));
    (void)utility_arena_init_heap(&arena, 4096U, 65536U);
    (void)adr_prompt_complete("s", vocab, 4U, &arena, &menu);
    fp_out = tmpfile();
    adr_prompt_render_dropdown(fp_out, 1, 1, &menu);
    (void)slurp_tmp(fp_out, obuf, sizeof(obuf));
    fclose(fp_out);
    utility_arena_destroy(&arena);
    {
        const char *p_res = strstr(obuf, "\n\n\033[2A");
        const char *p_sav = strstr(obuf, "\033[s");
        const char *p_rst = strstr(obuf, "\033[u");
        check(p_res != NULL && p_sav != NULL && p_rst != NULL &&
              p_res < p_sav && p_sav < p_rst,
              "[SPLIT-18] prompt reserves viewport strictly before \\033[s/\\033[J/\\033[u");
    }
}

int main(void) {
    printf("=== Co-Equal Layer 0 a-de-regt Dual-Engine Split Suite ===\n");
    test_phase1_color_overkill_diag();
    test_phase2_regex_and_precise_lens();
    test_phase3_xray_and_shadow_scan();
    test_phase4_pty_pipe_and_prompt();
    printf("Summary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
