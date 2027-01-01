/******************************************************************************
 * Filename:    utility_aderegt_lens.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Layer 0 Dual-Purpose `a-de-regt` Structural Scanner (brace,
 *              bracket, paren, quote/delimiter balance + anomaly reporting)
 *              and Live stdout / `perlz --dump-tokens` Color Lens
 *              (Pure ANSI C89, Zero getenv(), Zero ncurses, Zero <ctype.h>).
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_ADEREGT_LENS_H
#define ARCH_UTILS_UTILITY_ADEREGT_LENS_H

#include "utility_portable.h"
#include "utility_slice.h"
#include "utility_aderegt_color.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ADE_LENS_MAX_STACK_DEPTH 256U

typedef enum {
    ADE_ANOMALY_NONE                = 0,
    ADE_ANOMALY_UNCLOSED_DELIM      = 1,
    ADE_ANOMALY_UNEXPECTED_CLOSE    = 2,
    ADE_ANOMALY_MISMATCHED_CLOSE    = 3,
    ADE_ANOMALY_UNTERMINATED_STRING = 4,
    ADE_ANOMALY_DEPTH_OVERFLOW      = 5
} ade_lens_anomaly_kind_t;

/* Fixed-size LP64-predictable anomaly record (96 bytes) */
typedef struct {
    utility_u32_t kind;
    utility_u32_t line;
    utility_u32_t col;
    char          expected;
    char          found;
    char          reserved[2];
    char          message[80];
} ade_lens_anomaly_t;

/* Fixed-size LP64-predictable structural scan report (128 bytes) */
typedef struct {
    utility_u32_t      lines;
    utility_u32_t      parens_count;
    utility_u32_t      brackets_count;
    utility_u32_t      braces_count;
    utility_u32_t      max_depth;
    utility_u32_t      anomaly_count;
    ade_lens_anomaly_t first_anomaly;
    utility_u32_t      balanced;
    utility_u32_t      reserved;
} ade_lens_scan_report_t;

/*
 * Independent, fault-tolerant structural scanner.
 * - `perl_mode != 0`: recognizes Perl `#` comments, `$#` / `$"`, single/double
 *   quotes, and paired quote-like delimiters (`q{}`, `qq{}`, `qw()`, `m{}`, `s{}{}`).
 * - `perl_mode == 0`: recognizes C89 block comments and C strings/chars.
 * Returns 0 on valid call (`out->balanced == 1` iff zero structural anomalies).
 */
int ade_lens_scan_struct(utility_slice_t src,
                         int perl_mode,
                         ade_lens_scan_report_t *out);

/*
 * Line-buffered live colorizer for `perlz --dump-tokens`, compiler diagnostics
 * (`file:line:col: error:`), `[PASS]`/`[FAIL]`, sigils (`$a`, `@b`, `%c`),
 * regexes, hex/numbers, and quoted strings. Strips incoming CSI escapes first.
 */
void ade_lens_stream_line(FILE *out, utility_slice_t line, int use_color);

/* Print formatted structural scan summary to `out` */
void ade_lens_print_report(FILE *out,
                           const char *label,
                           const ade_lens_scan_report_t *rep,
                           int use_color);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_ADEREGT_LENS_H */
