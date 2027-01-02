/******************************************************************************
 * Filename:    a-de-regt_xray.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 3 — Flat Classic-GCC X-Ray Renderer (SUCCESS capture/step
 *              telemetry + FAIL frontier caret) and Fault-Tolerant Structural
 *              + `-Wshadow` / `-Wregex` / `-Werror` Scanner for C89, Perl, Lua,
 *              and POSIX sh. Pure ANSI C89, Zero getenv(), Zero <ctype.h>.
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef A_DE_REGT_XRAY_H
#define A_DE_REGT_XRAY_H

#include "a-de-regt_diag.h"
#include "a-de-regt_overkill.h"
#include "a-de-regt_precise_lens.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    utility_u32_t error_count;
    utility_u32_t warning_count;
    utility_u32_t shadow_count;
    utility_u32_t balanced;
    utility_u32_t line_count;
    utility_u32_t byte_count;
    utility_u32_t token_count;
    utility_u32_t regex_count;
    utility_u32_t pair_count;
} adr_scan_summary_t;

/*
 * Run `a-de-regt xray`: highlights `pattern`, executes `adr_precise_match()`,
 * and emits flat classic-GCC `ok:` (with capture spans + Pike-VM steps) or
 * `error:` (with failure frontier caret `^~~~!` and `note:`).
 * Returns 0 on match, 1 on failure.
 */
int adr_xray_run_pattern(FILE *out,
                         const char *file_label,
                         utility_slice_t pattern,
                         utility_slice_t input,
                         utility_u32_t werror_mask,
                         int use_color);

/*
 * Fault-tolerant structural balance & `-Wshadow` / `-Wregex` scanner emitting
 * classic GCC diagnostics (ZERO ASCII boxes).
 * Returns 0 if zero errors (including `-Werror` escalations), else 1.
 */
int adr_xray_scan_source(FILE *out,
                         const char *file_label,
                         utility_slice_t src,
                         adr_lang_id_t lang,
                         utility_u32_t warn_mask,
                         utility_u32_t werror_mask,
                         int use_color,
                         adr_scan_summary_t *summary);

#ifdef __cplusplus
}
#endif

#endif /* A_DE_REGT_XRAY_H */
