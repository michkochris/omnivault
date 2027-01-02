/******************************************************************************
 * Filename:    a-de-regt_diag.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Classic Linux GCC `-Werror` / `-Wshadow` / `-Wundef` / `-Wunused`
 *              / `-Wregex` Diagnostic Emitter (ZERO ASCII boxes; flat
 *              file:line:col + ^~~~ carets + note: back-links).
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef A_DE_REGT_DIAG_H
#define A_DE_REGT_DIAG_H

#include "utility_portable.h"
#include "utility_slice.h"
#include "a-de-regt_color.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Unified warning & forensic trace flag bitmask */
#define ADR_WARN_NONE   ((utility_u32_t)0U)
#define ADR_WARN_SHADOW ((utility_u32_t)(1U << 0))
#define ADR_WARN_UNDEF  ((utility_u32_t)(1U << 1))
#define ADR_WARN_UNUSED ((utility_u32_t)(1U << 2))
#define ADR_WARN_REGEX  ((utility_u32_t)(1U << 3))
#define ADR_WARN_TOKEN  ((utility_u32_t)(1U << 4))
#define ADR_WARN_DELIM  ((utility_u32_t)(1U << 5))
#define ADR_WARN_SIGIL  ((utility_u32_t)(1U << 6))
#define ADR_WARN_OP       ((utility_u32_t)(1U << 7))
#define ADR_WARN_QUIET    ((utility_u32_t)(1U << 8))
#define ADR_WARN_SEMANTIC ((utility_u32_t)(1U << 9))
#define ADR_WARN_ALL      ((utility_u32_t)0xFFU)

typedef enum {
    ADR_SEV_OK      = 0,
    ADR_SEV_NOTE    = 1,
    ADR_SEV_WARNING = 2,
    ADR_SEV_ERROR   = 3,
    ADR_SEV_ENTITY  = 4
} adr_diag_sev_t;

/* Fixed-size LP64-predictable diagnostic record (192 bytes) */
typedef struct {
    utility_u32_t severity;
    utility_u32_t warn_flag;
    utility_u32_t line;
    utility_u32_t col;
    utility_u32_t span_len;
    utility_u32_t prev_line;
    utility_u32_t prev_col;
    utility_u32_t bang_tail; /* 1 -> emit trailing '!' on failure frontier caret */
    char          file[64];
    char          message[96];
} adr_diag_entry_t;

const char *adr_diag_warn_name(utility_u32_t warn_flag);

/* Extract 1-based line `target_line` from full source slice (zero-copy) */
utility_slice_t adr_diag_extract_line(utility_slice_t full_src, utility_u32_t target_line);

/*
 * Unified classic GCC-format diagnostic emitter (ZERO ASCII boxes):
 *   <file>:<line>:<col>: <error|warning|note|ok>: <message> [-W<flag>]
 *    <line> | <source line>
 *           | <spaces><caret ^~~~>
 *   <file>:<prev_line>:<prev_col>: note: <note_msg>
 *    <prev> | <prev_src_line> (when prev_src_line is non-empty)
 *           | <spaces><caret ^~~~>
 * Returns 1 if effective severity is ADR_SEV_ERROR (or escalated via werror_mask), else 0.
 */
int adr_diag_emit_semantic(FILE *out,
                           const adr_diag_entry_t *e,
                           const char *tag_label,
                           utility_slice_t src_line,
                           const char *note_msg,
                           utility_slice_t prev_src_line,
                           utility_u32_t note_span_len,
                           int use_color);

int adr_diag_emit_full(FILE *out,
                       const adr_diag_entry_t *e,
                       utility_slice_t src_line,
                       const char *note_msg,
                       utility_slice_t prev_src_line,
                       utility_u32_t note_span_len,
                       utility_u32_t werror_mask,
                       int use_color);

int adr_diag_emit(FILE *out,
                  const adr_diag_entry_t *e,
                  utility_slice_t src_line,
                  const char *note_msg,
                  utility_slice_t prev_src_line,
                  utility_u32_t werror_mask,
                  int use_color);

#ifdef __cplusplus
}
#endif

#endif /* A_DE_REGT_DIAG_H */
