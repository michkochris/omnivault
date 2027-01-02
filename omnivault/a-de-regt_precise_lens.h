/******************************************************************************
 * Filename:    a-de-regt_precise_lens.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 2 — Exact Regex Match Span, Capture Offset & High-Water
 *              Failure Frontier Tracker atop Layer 0 Linear-Time Pike VM.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef A_DE_REGT_PRECISE_LENS_H
#define A_DE_REGT_PRECISE_LENS_H

#include "a-de-regt_regex.h"
#include "utility_arena.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Fixed-size LP64-predictable precise match / frontier result (248 bytes) */
typedef struct {
    utility_u32_t matched;
    utility_u32_t match_start;
    utility_u32_t match_end;
    utility_u32_t capture_count;
    utility_u32_t cap_start[UTILITY_REGEX_MAX_GROUPS];
    utility_u32_t cap_end[UTILITY_REGEX_MAX_GROUPS];
    utility_u32_t frontier_offset;
    utility_u32_t frontier_line;
    utility_u32_t frontier_col;
    utility_u32_t pike_steps;
    utility_u32_t peak_threads;
    unsigned char frontier_byte;
    unsigned char reserved[3];
    char          reason[80];
} adr_precise_result_t;

/*
 * Run `pattern` against `input` using Layer 0 Pike VM.
 * - On match: populates exact byte offsets, capture spans, and Pike-VM steps.
 * - On failure: computes high-water failure frontier offset/line/col/byte.
 * Returns 0 on valid execution (check `out->matched`), -1 on invalid regex.
 */
int adr_precise_match(utility_slice_t pattern,
                      utility_slice_t input,
                      utility_u32_t re_flags,
                      adr_precise_result_t *out);

#ifdef __cplusplus
}
#endif

#endif /* A_DE_REGT_PRECISE_LENS_H */
