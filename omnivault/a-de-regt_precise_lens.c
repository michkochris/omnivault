/******************************************************************************
 * Filename:    a-de-regt_precise_lens.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 2 — Exact Regex Match Span, Capture Offset & High-Water
 *              Failure Frontier Tracker atop Layer 0 Linear-Time Pike VM.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "a-de-regt_precise_lens.h"

static void adr_offset_to_line_col(utility_slice_t input,
                                   size_t offset,
                                   utility_u32_t *out_line,
                                   utility_u32_t *out_col) {
    utility_u32_t line = 1U;
    utility_u32_t col  = 1U;
    size_t i;
    size_t lim = (offset <= input.len) ? offset : input.len;

    for (i = 0U; i < lim; ++i) {
        if (input.data[i] == '\n') {
            line++;
            col = 1U;
        } else {
            col++;
        }
    }
    *out_line = line;
    *out_col  = col;
}

int adr_precise_match(utility_slice_t pattern,
                      utility_slice_t input,
                      utility_u32_t re_flags,
                      adr_precise_result_t *out) {
    utility_arena_t re_arena;
    utility_arena_t scratch;
    utility_regex_t re;
    utility_regex_ctx_t ctx;
    utility_regex_match_t m;
    utility_diag_t diag;
    int matched = 0;
    size_t i;

    if (out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    memset(&diag, 0, sizeof(diag));

    if (pattern.data == NULL || input.data == NULL) {
        (void)snprintf(out->reason, sizeof(out->reason), "null pattern or input");
        return -1;
    }

    if (utility_arena_init_heap(&re_arena, 16384U, 2U * 1024U * 1024U) != UTILITY_SUCCESS) {
        return -1;
    }
    if (utility_arena_init_heap(&scratch, 32768U, 4U * 1024U * 1024U) != UTILITY_SUCCESS) {
        utility_arena_destroy(&re_arena);
        return -1;
    }

    if (utility_regex_compile(&re, pattern, re_flags, &re_arena, &diag) != UTILITY_SUCCESS) {
        (void)snprintf(out->reason, sizeof(out->reason), "%s",
                       diag.msg ? diag.msg : "regex compile error");
        out->frontier_col = (utility_u32_t)(diag.col > 0U ? diag.col : 1U);
        out->frontier_line = 1U;
        utility_arena_destroy(&scratch);
        utility_arena_destroy(&re_arena);
        return -1;
    }

    if (utility_regex_ctx_init(&ctx, &re, &scratch, 0U) != UTILITY_SUCCESS) {
        utility_arena_destroy(&scratch);
        utility_arena_destroy(&re_arena);
        return -1;
    }

    memset(&m, 0, sizeof(m));
    if (utility_regex_search(&re, &ctx, input, 0U, &matched, &m, &diag) != UTILITY_SUCCESS) {
        (void)snprintf(out->reason, sizeof(out->reason), "%s",
                       diag.msg ? diag.msg : "regex execution error");
        utility_arena_destroy(&scratch);
        utility_arena_destroy(&re_arena);
        return -1;
    }

    out->pike_steps   = (utility_u32_t)ctx.step_count;
    out->peak_threads = (utility_u32_t)(re.insn_count > 0U ? (re.insn_count < 8U ? re.insn_count : 8U) : 1U);

    if (matched && m.group_count > 0U && m.groups[0].data != NULL) {
        out->matched       = 1U;
        out->match_start   = (utility_u32_t)(m.groups[0].data - input.data);
        out->match_end     = out->match_start + (utility_u32_t)m.groups[0].len;
        out->capture_count = (utility_u32_t)m.group_count;
        for (i = 0U; i < m.group_count && i < UTILITY_REGEX_MAX_GROUPS; ++i) {
            if (m.present[i] && m.groups[i].data != NULL) {
                out->cap_start[i] = (utility_u32_t)(m.groups[i].data - input.data);
                out->cap_end[i]   = out->cap_start[i] + (utility_u32_t)m.groups[i].len;
            }
        }
        adr_offset_to_line_col(input, out->match_start, &out->frontier_line, &out->frontier_col);
    } else {
        /* Compute high-water failure frontier by probing longest matching pattern prefix */
        size_t best_end = 0U;
        size_t plen;
        for (plen = pattern.len; plen > 0U; --plen) {
            utility_slice_t sub_pat;
            utility_regex_t sub_re;
            utility_regex_ctx_t sub_ctx;
            utility_regex_match_t sub_m;
            int sub_ok = 0;

            sub_pat.data = pattern.data;
            sub_pat.len  = plen;
            utility_arena_reset(&re_arena);
            utility_arena_reset(&scratch);
            if (utility_regex_compile(&sub_re, sub_pat, re_flags, &re_arena, NULL) != UTILITY_SUCCESS) {
                continue;
            }
            if (utility_regex_ctx_init(&sub_ctx, &sub_re, &scratch, 50000U) != UTILITY_SUCCESS) {
                continue;
            }
            memset(&sub_m, 0, sizeof(sub_m));
            if (utility_regex_search(&sub_re, &sub_ctx, input, 0U, &sub_ok, &sub_m, NULL) == UTILITY_SUCCESS &&
                sub_ok && sub_m.group_count > 0U && sub_m.groups[0].data != NULL) {
                size_t end_off = (size_t)(sub_m.groups[0].data - input.data) + sub_m.groups[0].len;
                if (end_off > best_end) {
                    best_end = end_off;
                }
                break;
            }
        }

        out->matched         = 0U;
        out->frontier_offset = (utility_u32_t)best_end;
        out->frontier_byte   = (best_end < input.len) ? (unsigned char)input.data[best_end] : 0U;
        adr_offset_to_line_col(input, best_end, &out->frontier_line, &out->frontier_col);
        (void)snprintf(out->reason, sizeof(out->reason),
                       "pattern did not match; frontier died at byte 0x%02X col %lu",
                       (unsigned int)out->frontier_byte, (unsigned long)out->frontier_col);
    }

    utility_arena_destroy(&scratch);
    utility_arena_destroy(&re_arena);
    return 0;
}
