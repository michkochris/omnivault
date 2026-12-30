/******************************************************************************
- Filename:    test_phase4b_gen2.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Phase [4b] Standalone C89 Functional & Adversarial
               Verification Suite for utility_diff.h / utility_diff.c.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_diff.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass_count = 0;
static int g_fail_count = 0;

static void check_cond(int cond, const char *name) {
    if (cond) {
        g_pass_count++;
        printf("  [PASS] %s\n", name);
    } else {
        g_fail_count++;
        printf("  [FAIL] %s\n", name);
    }
}

static utility_slice_t S(const char *cstr) {
    return utility_slice_from_cstr(cstr);
}

/* ============================================================================
 * 1. Diff Generation, Fast Paths, Coordinates, & EOL/No-EOL Round-Trip
 * ========================================================================== */

static void test_diff_identical_and_empty_coords(void) {
    utility_arena_t scratch;
    utility_arena_t out;
    utility_diff_opts_t opts;
    utility_diff_stats_t stats;
    utility_slice_t diff_out;
    utility_slice_t patched;
    utility_patch_opts_t popts;
    utility_patch_result_t pres;
    utility_sec_symlink_table_t syms;
    utility_diag_t diag;
    utility_error_t rc;

    utility_arena_init_heap(&scratch, 65536U, 0U);
    utility_arena_init_heap(&out, 65536U, 0U);
    utility_sec_symlink_init(&syms);
    utility_diff_opts_defaults(&opts);
    utility_patch_opts_defaults(&popts);

    /* Identical files -> empty diff slice */
    rc = utility_diff_unified(S("alpha\nbeta\n"), S("alpha\nbeta\n"), &opts,
                              &scratch, &out, &diff_out, &stats, &diag);
    check_cond(rc == UTILITY_SUCCESS && diff_out.len == 0U && stats.identical == 1U &&
               stats.hunks_emitted == 0U,
               "diff_identical_returns_empty_slice");

    /* Empty -> non-empty (0,0 create coordinate + fast path zero-trace) */
    opts.old_label = S("/dev/null");
    opts.new_label = S("src/new.txt");
    rc = utility_diff_unified(S(""), S("one\ntwo\n"), &opts,
                              &scratch, &out, &diff_out, &stats, &diag);
    check_cond(rc == UTILITY_SUCCESS && stats.hunks_emitted == 1U &&
               stats.lines_added == 2U && stats.lines_deleted == 0U &&
               utility_slice_find_slice(diff_out, S("@@ -0,0 +1,2 @@\n"), NULL) == 1,
               "diff_empty_to_nonempty_0_0_coords");

    rc = utility_diff_patch_apply(S(""), diff_out, &popts, &syms,
                                  &scratch, &out, &patched, NULL, &pres, &diag);
    check_cond(rc == UTILITY_SUCCESS && pres.file_action == UTILITY_DIFF_ACTION_CREATE &&
               utility_slice_eq_cstr(pres.target_path, "src/new.txt") &&
               utility_slice_eq_cstr(patched, "one\ntwo\n"),
               "patch_create_from_dev_null_roundtrip");

    /* Non-empty -> empty (0,0 delete coordinate + fast path zero-trace) */
    opts.old_label = S("src/old.txt");
    opts.new_label = S("/dev/null");
    rc = utility_diff_unified(S("one\ntwo\n"), S(""), &opts,
                              &scratch, &out, &diff_out, &stats, &diag);
    check_cond(rc == UTILITY_SUCCESS && stats.hunks_emitted == 1U &&
               stats.lines_added == 0U && stats.lines_deleted == 2U &&
               utility_slice_find_slice(diff_out, S("@@ -1,2 +0,0 @@\n"), NULL) == 1,
               "diff_nonempty_to_empty_0_0_coords");

    rc = utility_diff_patch_apply(S("one\ntwo\n"), diff_out, &popts, &syms,
                                  &scratch, &out, &patched, NULL, &pres, &diag);
    check_cond(rc == UTILITY_SUCCESS && pres.file_action == UTILITY_DIFF_ACTION_DELETE &&
               utility_slice_eq_cstr(pres.target_path, "src/old.txt") &&
               patched.len == 0U,
               "patch_delete_to_dev_null_roundtrip");

    utility_arena_destroy(&scratch);
    utility_arena_destroy(&out);
}

static void test_eol_and_no_newline_roundtrip(void) {
    utility_arena_t scratch;
    utility_arena_t out;
    utility_diff_opts_t opts;
    utility_patch_opts_t popts;
    utility_diff_stats_t stats;
    utility_patch_result_t pres;
    utility_sec_symlink_table_t syms;
    utility_slice_t diff_out;
    utility_slice_t patched;
    utility_diag_t diag;
    utility_error_t rc;

    utility_arena_init_heap(&scratch, 65536U, 0U);
    utility_arena_init_heap(&out, 65536U, 0U);
    utility_sec_symlink_init(&syms);
    utility_diff_opts_defaults(&opts);
    utility_patch_opts_defaults(&popts);

    /* 1-line no-EOL create */
    opts.old_label = S("/dev/null");
    opts.new_label = S("single.txt");
    rc = utility_diff_unified(S(""), S("hello"), &opts,
                              &scratch, &out, &diff_out, &stats, &diag);
    check_cond(rc == UTILITY_SUCCESS &&
               utility_slice_find_slice(diff_out, S("\\ No newline at end of file\n"), NULL) == 1,
               "diff_1line_noeol_create_emits_marker");
    rc = utility_diff_patch_apply(S(""), diff_out, &popts, &syms,
                                  &scratch, &out, &patched, NULL, &pres, &diag);
    check_cond(rc == UTILITY_SUCCESS && utility_slice_eq_cstr(patched, "hello"),
               "patch_1line_noeol_create_roundtrip");

    /* 1-line no-EOL delete */
    opts.old_label = S("single.txt");
    opts.new_label = S("/dev/null");
    rc = utility_diff_unified(S("hello"), S(""), &opts,
                              &scratch, &out, &diff_out, &stats, &diag);
    check_cond(rc == UTILITY_SUCCESS &&
               utility_slice_find_slice(diff_out, S("\\ No newline at end of file\n"), NULL) == 1,
               "diff_1line_noeol_delete_emits_marker");
    rc = utility_diff_patch_apply(S("hello"), diff_out, &popts, &syms,
                                  &scratch, &out, &patched, NULL, &pres, &diag);
    check_cond(rc == UTILITY_SUCCESS && patched.len == 0U,
               "patch_1line_noeol_delete_roundtrip");

    /* "foo\n" vs "foo" MUST NOT collapse as equal in prefix/suffix trim or Myers */
    opts.old_label = S("a/file.txt");
    opts.new_label = S("b/file.txt");
    popts.strip_components = 1U;
    rc = utility_diff_unified(S("foo\n"), S("foo"), &opts,
                              &scratch, &out, &diff_out, &stats, &diag);
    check_cond(rc == UTILITY_SUCCESS && stats.identical == 0U && stats.hunks_emitted == 1U,
               "diff_lf_vs_noeol_not_collapsed");
    rc = utility_diff_patch_apply(S("foo\n"), diff_out, &popts, &syms,
                                  &scratch, &out, &patched, NULL, &pres, &diag);
    check_cond(rc == UTILITY_SUCCESS && utility_slice_eq_cstr(patched, "foo") &&
               utility_slice_eq_cstr(pres.target_path, "file.txt"),
               "patch_lf_to_noeol_roundtrip_exact");

    /* Mixed LF / CRLF byte-exact round-trip */
    {
        utility_slice_t old_mix = S("head\r\nkeep_lf\nchange_crlf\r\ntail_noeol");
        utility_slice_t new_mix = S("head\r\nkeep_lf\nchange_lf\ntail_crlf\r\n");
        rc = utility_diff_unified(old_mix, new_mix, &opts,
                                  &scratch, &out, &diff_out, &stats, &diag);
        check_cond(rc == UTILITY_SUCCESS && stats.identical == 0U,
                   "diff_mixed_lf_crlf_noeol_generates");
        rc = utility_diff_patch_apply(old_mix, diff_out, &popts, &syms,
                                      &scratch, &out, &patched, NULL, &pres, &diag);
        check_cond(rc == UTILITY_SUCCESS && utility_slice_eq(patched, new_mix),
                   "patch_mixed_lf_crlf_noeol_roundtrip_exact");
    }

    /* "foo\n" vs "foo\r\n" MUST NOT collapse as equal */
    rc = utility_diff_unified(S("foo\n"), S("foo\r\n"), &opts,
                              &scratch, &out, &diff_out, &stats, &diag);
    check_cond(rc == UTILITY_SUCCESS && stats.identical == 0U,
               "diff_lf_vs_crlf_not_collapsed");
    rc = utility_diff_patch_apply(S("foo\n"), diff_out, &popts, &syms,
                                  &scratch, &out, &patched, NULL, &pres, &diag);
    check_cond(rc == UTILITY_SUCCESS && utility_slice_eq_cstr(patched, "foo\r\n"),
               "patch_lf_to_crlf_roundtrip_exact");

    /* Enforce eol_kind == NONE matching on '-' line: patch expects no-EOL, base has LF -> reject */
    {
        const char *noeol_patch =
            "--- a/f.txt\n"
            "+++ b/f.txt\n"
            "@@ -1,1 +1,1 @@\n"
            "-foo\n"
            "\\ No newline at end of file\n"
            "+bar\n";
        rc = utility_diff_patch_apply(S("foo\n"), S(noeol_patch), &popts, &syms,
                                      &scratch, &out, &patched, NULL, &pres, &diag);
        check_cond(rc == UTILITY_ERROR_INVALID_INPUT && pres.hunks_rejected == 1U,
                   "patch_noeol_mismatch_against_lf_rejected");
    }

    /* Reject leading, orphan, and duplicate '\ No newline at end of file' markers */
    {
        const char *lead_marker =
            "--- a/f.txt\n"
            "+++ b/f.txt\n"
            "@@ -1,1 +1,1 @@\n"
            "\\ No newline at end of file\n"
            "-foo\n"
            "+bar\n";
        const char *dup_marker =
            "--- a/f.txt\n"
            "+++ b/f.txt\n"
            "@@ -1,1 +1,1 @@\n"
            "-foo\n"
            "\\ No newline at end of file\n"
            "\\ No newline at end of file\n"
            "+bar\n";
        const char *orphan_marker =
            "--- a/f.txt\n"
            "+++ b/f.txt\n"
            "\\ No newline at end of file\n"
            "@@ -1,1 +1,1 @@\n"
            "-foo\n"
            "+bar\n";
        check_cond(utility_diff_patch_apply(S("foo"), S(lead_marker), &popts, &syms,
                                            &scratch, &out, &patched, NULL, &pres, &diag) == UTILITY_ERROR_INVALID_INPUT,
                   "patch_reject_leading_no_newline_marker");
        check_cond(utility_diff_patch_apply(S("foo"), S(dup_marker), &popts, &syms,
                                            &scratch, &out, &patched, NULL, &pres, &diag) == UTILITY_ERROR_INVALID_INPUT,
                   "patch_reject_duplicate_no_newline_marker");
        check_cond(utility_diff_patch_apply(S("foo"), S(orphan_marker), &popts, &syms,
                                            &scratch, &out, &patched, NULL, &pres, &diag) == UTILITY_ERROR_INVALID_INPUT,
                   "patch_reject_orphan_no_newline_marker");
    }

    utility_arena_destroy(&scratch);
    utility_arena_destroy(&out);
}

/* ============================================================================
 * 2. Multi-Hunk Merging, Pure Insertion, Removed "-- foo", & Parser Traps
 * ========================================================================== */

static void test_parser_traps_and_multihunk(void) {
    utility_arena_t scratch;
    utility_arena_t out;
    utility_diff_opts_t opts;
    utility_patch_opts_t popts;
    utility_diff_stats_t stats;
    utility_patch_result_t pres;
    utility_sec_symlink_table_t syms;
    utility_slice_t diff_out;
    utility_slice_t patched;
    utility_diag_t diag;
    utility_error_t rc;

    utility_arena_init_heap(&scratch, 65536U, 0U);
    utility_arena_init_heap(&out, 65536U, 0U);
    utility_sec_symlink_init(&syms);
    utility_diff_opts_defaults(&opts);
    utility_patch_opts_defaults(&popts);

    /* Multi-hunk diff + round-trip with separated edits */
    {
        const char *old_doc =
            "L01\nL02\nL03\nL04\nL05\nL06\nL07\nL08\nL09\nL10\n"
            "L11\nL12\nL13\nL14\nL15\nL16\nL17\nL18\nL19\nL20\n";
        const char *new_doc =
            "L01\nL02_MOD\nL03\nL04\nL05\nL06\nL07\nL08\nL09\nL10\n"
            "L11\nL12\nL13\nL14\nL15\nL16\nL17\nL18_MOD\nL19\nL20\n";
        opts.old_label = S("a/doc.txt");
        opts.new_label = S("b/doc.txt");
        opts.context_lines = 2U;
        popts.strip_components = 1U;
        rc = utility_diff_unified(S(old_doc), S(new_doc), &opts,
                                  &scratch, &out, &diff_out, &stats, &diag);
        check_cond(rc == UTILITY_SUCCESS && stats.hunks_emitted == 2U,
                   "diff_two_separated_hunks_emitted");
        rc = utility_diff_patch_apply(S(old_doc), diff_out, &popts, &syms,
                                      &scratch, &out, &patched, NULL, &pres, &diag);
        check_cond(rc == UTILITY_SUCCESS && pres.hunks_applied == 2U &&
                   utility_slice_eq_cstr(patched, new_doc),
                   "patch_two_hunks_roundtrip");
    }

    /* Pure insertion after line 5 (-5,0 -> index 5, NOT 4) + consecutive hunk after old_count==0 */
    {
        const char *base_five = "1\n2\n3\n4\n5\n6\n";
        const char *ins_patch =
            "--- a/num.txt\t2026-12-29 12:00:00 +0000\n"
            "+++ b/num.txt\t2026-12-29 12:01:00 +0000\n"
            "@@ -5,0 +6,2 @@\n"
            "+5a\n"
            "+5b\n"
            "@@ -6 +8 @@\n"
            "-6\n"
            "+6_end\n";
        rc = utility_diff_patch_apply(S(base_five), S(ins_patch), &popts, &syms,
                                      &scratch, &out, &patched, NULL, &pres, &diag);
        check_cond(rc == UTILITY_SUCCESS && pres.hunks_applied == 2U &&
                   utility_slice_eq_cstr(patched, "1\n2\n3\n4\n5\n5a\n5b\n6_end\n") &&
                   utility_slice_eq_cstr(pres.target_path, "num.txt"),
                   "patch_pure_insert_at_5_tab_strip_and_omitted_count_1");
    }

    /* Removed literal line "-- foo" renders as "--- foo" inside active hunk -> MUST NOT fail as multi-file */
    {
        const char *dash_base = "keep\n-- foo\nend\n";
        const char *dash_patch =
            "--- a/dash.txt\n"
            "+++ b/dash.txt\n"
            "@@ -1,3 +1,3 @@\n"
            " keep\n"
            "--- foo\n"
            "+-- bar\n"
            " end\n";
        rc = utility_diff_patch_apply(S(dash_base), S(dash_patch), &popts, &syms,
                                      &scratch, &out, &patched, NULL, &pres, &diag);
        check_cond(rc == UTILITY_SUCCESS && utility_slice_eq_cstr(patched, "keep\n-- bar\nend\n"),
                   "patch_removed_double_dash_line_inside_active_hunk_ok");
    }

    /* Multi-file patch outside active hunk -> MUST fail closed */
    {
        const char *multi_patch =
            "--- a/one.txt\n"
            "+++ b/one.txt\n"
            "@@ -1,1 +1,1 @@\n"
            "-a\n"
            "+b\n"
            "--- a/two.txt\n"
            "+++ b/two.txt\n"
            "@@ -1,1 +1,1 @@\n"
            "-c\n"
            "+d\n";
        rc = utility_diff_patch_apply(S("a\n"), S(multi_patch), &popts, &syms,
                                      &scratch, &out, &patched, NULL, &pres, &diag);
        check_cond(rc == UTILITY_ERROR_INVALID_INPUT,
                   "patch_multifile_rejected");
    }

    /* Reject invalid hunk coords: old_start==0 && old_count>0, 0/0 empty hunk, out-of-order, overflow */
    {
        const char *bad_zero =
            "--- a/f.txt\n+++ b/f.txt\n@@ -0,1 +1,1 @@\n-a\n+b\n";
        const char *bad_empty =
            "--- a/f.txt\n+++ b/f.txt\n@@ -1,0 +1,0 @@\n";
        const char *bad_order =
            "--- a/f.txt\n+++ b/f.txt\n"
            "@@ -3,1 +3,1 @@\n-3\n+THREE\n"
            "@@ -1,1 +1,1 @@\n-1\n+ONE\n";
        const char *bad_overflow =
            "--- a/f.txt\n+++ b/f.txt\n"
            "@@ -999999999999999999999999999999,1 +1,1 @@\n-a\n+b\n";
        check_cond(utility_diff_patch_apply(S("a\n"), S(bad_zero), &popts, &syms,
                                            &scratch, &out, &patched, NULL, &pres, &diag) == UTILITY_ERROR_INVALID_INPUT,
                   "patch_reject_old_start_0_with_count_gt_0");
        check_cond(utility_diff_patch_apply(S("a\n"), S(bad_empty), &popts, &syms,
                                            &scratch, &out, &patched, NULL, &pres, &diag) == UTILITY_ERROR_INVALID_INPUT,
                   "patch_reject_empty_0_0_hunk");
        check_cond(utility_diff_patch_apply(S("1\n2\n3\n"), S(bad_order), &popts, &syms,
                                            &scratch, &out, &patched, NULL, &pres, &diag) == UTILITY_ERROR_INVALID_INPUT,
                   "patch_reject_out_of_order_hunks");
        check_cond(utility_diff_patch_apply(S("a\n"), S(bad_overflow), &popts, &syms,
                                            &scratch, &out, &patched, NULL, &pres, &diag) == UTILITY_ERR_SEC_OVERFLOW,
                   "patch_reject_hunk_coordinate_overflow");
    }

    utility_arena_destroy(&scratch);
    utility_arena_destroy(&out);
}

/* ============================================================================
 * 3. Fuzz Minimum-Context Guard, Partial-Reject & DRY_RUN Arena Preservation
 * ========================================================================== */

static void test_fuzz_dryrun_and_partial_reject(void) {
    utility_arena_t scratch;
    utility_arena_t out;
    utility_patch_opts_t popts;
    utility_patch_result_t pres;
    utility_sec_symlink_table_t syms;
    utility_slice_t patched;
    utility_slice_t rejects;
    utility_diag_t diag;
    utility_error_t rc;

    utility_arena_init_heap(&scratch, 65536U, 0U);
    utility_arena_init_heap(&out, 65536U, 0U);
    utility_sec_symlink_init(&syms);

    /* Fuzz = 1 succeeds on 2-line context when outer line drifted, keeping drifted base line untouched */
    {
        const char *base_drift = "DRIFT_TOP\nctx2\nold_val\nctx3\nDRIFT_BOT\n";
        const char *fuzz_patch =
            "--- a/cfg.txt\n"
            "+++ b/cfg.txt\n"
            "@@ -1,5 +1,5 @@\n"
            " orig_top\n"
            " ctx2\n"
            "-old_val\n"
            "+new_val\n"
            " ctx3\n"
            " orig_bot\n";
        utility_patch_opts_defaults(&popts);
        popts.strip_components = 1U;
        popts.max_fuzz = 0U;
        rc = utility_diff_patch_apply(S(base_drift), S(fuzz_patch), &popts, &syms,
                                      &scratch, &out, &patched, &rejects, &pres, &diag);
        check_cond(rc == UTILITY_ERROR_INVALID_INPUT && pres.hunks_rejected == 1U &&
                   patched.len == 0U && rejects.len > 0U,
                   "patch_strict_rejects_drifted_outer_context_and_preserves_rej");

        popts.max_fuzz = 1U;
        rc = utility_diff_patch_apply(S(base_drift), S(fuzz_patch), &popts, &syms,
                                      &scratch, &out, &patched, &rejects, &pres, &diag);
        check_cond(rc == UTILITY_SUCCESS && pres.fuzz_used == 1U &&
                   utility_slice_eq_cstr(patched, "DRIFT_TOP\nctx2\nnew_val\nctx3\nDRIFT_BOT\n"),
                   "patch_fuzz_1_applies_and_preserves_trimmed_base_lines");
    }

    /* Minimum-context guard: 1-line context hunk MUST NOT fuzz away its last surviving context line */
    {
        const char *base_min = "CHANGED_CTX\nold_val\nCHANGED_BOT\n";
        const char *min_patch =
            "--- a/min.txt\n"
            "+++ b/min.txt\n"
            "@@ -1,3 +1,3 @@\n"
            " orig_ctx\n"
            "-old_val\n"
            "+new_val\n"
            " orig_bot\n";
        utility_patch_opts_defaults(&popts);
        popts.strip_components = 1U;
        popts.max_fuzz = 2U;
        rc = utility_diff_patch_apply(S(base_min), S(min_patch), &popts, &syms,
                                      &scratch, &out, &patched, &rejects, &pres, &diag);
        check_cond(rc == UTILITY_ERROR_INVALID_INPUT && pres.hunks_rejected == 1U,
                   "patch_fuzz_minimum_context_guard_blocks_zero_context_strip");
    }

    /* ALLOW_PARTIAL and DRY_RUN preserve out_arena on clean-parse rejects */
    {
        const char *base_part = "A1\nA2\nA3\nB1\nB2\nB3\n";
        const char *part_patch =
            "--- a/part.txt\n"
            "+++ b/part.txt\n"
            "@@ -1,3 +1,3 @@\n"
            " A1\n"
            "-A2\n"
            "+A2_OK\n"
            " A3\n"
            "@@ -4,3 +4,3 @@\n"
            " B1\n"
            "-WRONG_LINE\n"
            "+B2_NEW\n"
            " B3\n";
        /* ALLOW_PARTIAL: preserves BOTH out_patched and out_rejects in out_arena */
        utility_patch_opts_defaults(&popts);
        popts.strip_components = 1U;
        popts.flags = UTILITY_PATCH_ALLOW_PARTIAL;
        rc = utility_diff_patch_apply(S(base_part), S(part_patch), &popts, &syms,
                                      &scratch, &out, &patched, &rejects, &pres, &diag);
        check_cond(rc == UTILITY_ERROR_INVALID_INPUT && pres.hunks_total == 2U &&
                   pres.hunks_applied == 1U && pres.hunks_rejected == 1U &&
                   utility_slice_eq_cstr(patched, "A1\nA2_OK\nA3\nB1\nB2\nB3\n") &&
                   utility_slice_find_slice(rejects, S("-WRONG_LINE\n"), NULL) == 1,
                   "patch_allow_partial_preserves_patched_and_rejects");

        /* DRY_RUN with reject: out_patched == {NULL, 0}, out_rejects preserved */
        utility_patch_opts_defaults(&popts);
        popts.strip_components = 1U;
        popts.flags = UTILITY_PATCH_DRY_RUN;
        rc = utility_diff_patch_apply(S(base_part), S(part_patch), &popts, &syms,
                                      &scratch, &out, &patched, &rejects, &pres, &diag);
        check_cond(rc == UTILITY_ERROR_INVALID_INPUT && patched.data == NULL && patched.len == 0U &&
                   pres.hunks_applied == 1U && pres.hunks_rejected == 1U &&
                   utility_slice_find_slice(rejects, S("-WRONG_LINE\n"), NULL) == 1,
                   "patch_dry_run_sets_empty_patched_and_preserves_rejects");
    }

    utility_arena_destroy(&scratch);
    utility_arena_destroy(&out);
}

/* ============================================================================
 * 4. Security Gates: NUL Bytes, Aliased Arenas, Path Traversal, Symlink Swaps,
 *    Bomb Caps, & +2B Leaf-Probe Headroom
 * ========================================================================== */

static void test_security_confinement_and_bomb_caps(void) {
    utility_arena_t scratch;
    utility_arena_t out;
    utility_sec_symlink_table_t syms;
    utility_slice_t resolved;
    utility_slice_t diff_out;
    utility_slice_t patched;
    utility_diff_opts_t dopts;
    utility_patch_opts_t popts;
    utility_patch_result_t pres;
    utility_diag_t diag;
    utility_error_t rc;
    size_t out_used_before;

    utility_arena_init_heap(&scratch, 65536U, 0U);
    utility_arena_init_heap(&out, 65536U, 0U);
    utility_sec_symlink_init(&syms);
    utility_diff_opts_defaults(&dopts);
    utility_patch_opts_defaults(&popts);

    /* Record symlink at "src/link" -> "real_dir" */
    rc = utility_sec_symlink_record(&syms, "src/link", "real_dir");
    check_cond(rc == UTILITY_SUCCESS, "symlink_table_record_src_link");

    /* 1. Fail-closed on symlinks == NULL */
    rc = utility_diff_resolve_target_path(S("a/src/file.c"), 1U, NULL, &out, &resolved, &diag);
    check_cond(rc == UTILITY_ERR_SEC_SYMLINK_ESCAPE, "resolve_path_fail_closed_null_symlinks");

    rc = utility_diff_patch_apply(S("a\n"), S("--- a/f.c\n+++ b/f.c\n@@ -1,1 +1,1 @@\n-a\n+b\n"),
                                  &popts, NULL, &scratch, &out, &patched, NULL, &pres, &diag);
    check_cond(rc == UTILITY_ERR_SEC_SYMLINK_ESCAPE, "patch_apply_fail_closed_null_symlinks");

    /* 2. Reject leading '/' BEFORE -pN */
    rc = utility_diff_resolve_target_path(S("/etc/passwd"), 1U, &syms, &out, &resolved, &diag);
    check_cond(rc == UTILITY_ERR_SEC_TRAVERSAL, "resolve_path_reject_leading_slash_before_pN");

    /* 3. Reject '..' BEFORE -pN and AFTER -pN */
    rc = utility_diff_resolve_target_path(S("../etc/passwd"), 1U, &syms, &out, &resolved, &diag);
    check_cond(rc == UTILITY_ERR_SEC_TRAVERSAL, "resolve_path_reject_dotdot_before_pN");
    rc = utility_diff_resolve_target_path(S("a/src/../etc/passwd"), 1U, &syms, &out, &resolved, &diag);
    check_cond(rc == UTILITY_ERR_SEC_TRAVERSAL, "resolve_path_reject_dotdot_after_pN");

    /* 4. Reject trailing '/', '//', and '.' segments consistently */
    check_cond(utility_diff_resolve_target_path(S("a/src/dir/"), 1U, &syms, &out, &resolved, &diag) == UTILITY_ERR_SEC_TRAVERSAL,
               "resolve_path_reject_trailing_slash");
    check_cond(utility_diff_resolve_target_path(S("a/src//file.c"), 1U, &syms, &out, &resolved, &diag) == UTILITY_ERR_SEC_TRAVERSAL,
               "resolve_path_reject_double_slash");
    check_cond(utility_diff_resolve_target_path(S("a/./file.c"), 1U, &syms, &out, &resolved, &diag) == UTILITY_ERR_SEC_TRAVERSAL,
               "resolve_path_reject_dot_segment");

    /* 5. Intermediate-directory symlink swap & direct-leaf symlink blocked; sibling allowed */
    rc = utility_diff_resolve_target_path(S("a/src/link/evil.c"), 1U, &syms, &out, &resolved, &diag);
    check_cond(rc == UTILITY_ERR_SEC_SYMLINK_ESCAPE, "resolve_path_blocks_intermediate_symlink");

    rc = utility_diff_resolve_target_path(S("a/src/link"), 1U, &syms, &out, &resolved, &diag);
    check_cond(rc == UTILITY_ERR_SEC_SYMLINK_ESCAPE, "resolve_path_blocks_direct_leaf_symlink");

    rc = utility_diff_resolve_target_path(S("a/src/link_sibling.c"), 1U, &syms, &out, &resolved, &diag);
    check_cond(rc == UTILITY_SUCCESS && utility_slice_eq_cstr(resolved, "src/link_sibling.c"),
               "resolve_path_allows_sibling_prefix");

    /* 6. Near UTILITY_MAX_PATH_LEN (+2B probe headroom boundary) */
    {
        char near_max[UTILITY_MAX_PATH_LEN];
        utility_slice_t s_ok;
        utility_slice_t s_over;
        size_t len_ok = UTILITY_MAX_PATH_LEN - 3U;   /* fits < UTILITY_MAX_PATH_LEN - 2 */
        size_t len_over = UTILITY_MAX_PATH_LEN - 2U; /* rejected */
        memset(near_max, 'x', sizeof(near_max));
        s_ok.data = near_max;
        s_ok.len  = len_ok;
        s_over.data = near_max;
        s_over.len  = len_over;
        check_cond(utility_diff_resolve_target_path(s_ok, 0U, &syms, &out, &resolved, &diag) == UTILITY_SUCCESS,
                   "resolve_path_headroom_max_minus_3_ok");
        check_cond(utility_diff_resolve_target_path(s_over, 0U, &syms, &out, &resolved, &diag) == UTILITY_ERR_SEC_TRAVERSAL,
                   "resolve_path_headroom_max_minus_2_rejected");
    }

    /* 7. Reject both sides /dev/null */
    out_used_before = utility_arena_used_bytes(&out);
    rc = utility_diff_patch_apply(S(""), S("--- /dev/null\n+++ /dev/null\n@@ -0,0 +1,1 @@\n+x\n"),
                                  &popts, &syms, &scratch, &out, &patched, NULL, &pres, &diag);
    check_cond(rc == UTILITY_ERROR_INVALID_INPUT && utility_arena_used_bytes(&out) == out_used_before,
               "patch_reject_both_dev_null_and_rewind_out_arena");

    /* 8. Reject scratch_arena == out_arena */
    rc = utility_diff_unified(S("a\n"), S("b\n"), &dopts, &scratch, &scratch, &diff_out, NULL, &diag);
    check_cond(rc == UTILITY_ERROR_INVALID_INPUT, "diff_reject_aliased_arenas");
    rc = utility_diff_patch_apply(S("a\n"), S("--- a/f\n+++ b/f\n@@ -1,1 +1,1 @@\n-a\n+b\n"),
                                  &popts, &syms, &scratch, &scratch, &patched, NULL, &pres, &diag);
    check_cond(rc == UTILITY_ERROR_INVALID_INPUT, "patch_reject_aliased_arenas");

    /* 9. Reject binary NUL bytes in old, new, base, and patch */
    {
        const char bin_buf[5] = { 'a', 'b', '\0', 'c', '\n' };
        utility_slice_t bin_s;
        bin_s.data = bin_buf;
        bin_s.len  = 5U;
        check_cond(utility_diff_unified(bin_s, S("ab\n"), &dopts, &scratch, &out, &diff_out, NULL, &diag) == UTILITY_ERROR_INVALID_INPUT,
                   "diff_reject_binary_nul_old");
        check_cond(utility_diff_unified(S("ab\n"), bin_s, &dopts, &scratch, &out, &diff_out, NULL, &diag) == UTILITY_ERROR_INVALID_INPUT,
                   "diff_reject_binary_nul_new");
        check_cond(utility_diff_patch_apply(bin_s, S("--- a/f\n+++ b/f\n@@ -1,1 +1,1 @@\n-a\n+b\n"),
                                            &popts, &syms, &scratch, &out, &patched, NULL, &pres, &diag) == UTILITY_ERROR_INVALID_INPUT,
                   "patch_reject_binary_nul_base");
        check_cond(utility_diff_patch_apply(S("ab\n"), bin_s,
                                            &popts, &syms, &scratch, &out, &patched, NULL, &pres, &diag) == UTILITY_ERROR_INVALID_INPUT,
                   "patch_reject_binary_nul_patch");
    }

    /* 10. Myers |N_mid - M_mid| > max_edit_distance rejected BEFORE trace allocation */
    {
        utility_diff_opts_t cap_opts;
        utility_diff_opts_defaults(&cap_opts);
        cap_opts.max_edit_distance = 2U;
        rc = utility_diff_unified(S("a\n"), S("b\nc\nd\ne\nf\n"), &cap_opts,
                                  &scratch, &out, &diff_out, NULL, &diag);
        check_cond(rc == UTILITY_ERR_SEC_BOMB_CAP, "diff_myers_len_diff_bomb_cap_rejected");

        /* Equal length but edit distance 6 > max_edit_distance 2 */
        rc = utility_diff_unified(S("1\n2\n3\n"), S("x\ny\nz\n"), &cap_opts,
                                  &scratch, &out, &diff_out, NULL, &diag);
        check_cond(rc == UTILITY_ERR_SEC_BOMB_CAP, "diff_myers_search_bomb_cap_rejected");
    }

    utility_arena_destroy(&scratch);
    utility_arena_destroy(&out);
}

int main(void) {
    printf("========================================================================\n");
    printf("ARCH-UTILS GEN 2 PHASE [4b] TEST SUITE (utility_diff)\n");
    printf("========================================================================\n");

    test_diff_identical_and_empty_coords();
    test_eol_and_no_newline_roundtrip();
    test_parser_traps_and_multihunk();
    test_fuzz_dryrun_and_partial_reject();
    test_security_confinement_and_bomb_caps();

    printf("------------------------------------------------------------------------\n");
    printf("SUMMARY: %d PASSED, %d FAILED\n", g_pass_count, g_fail_count);
    printf("========================================================================\n");
    return (g_fail_count == 0) ? 0 : 1;
}
