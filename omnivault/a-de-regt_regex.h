/******************************************************************************
 * Filename:    a-de-regt_regex.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Co-Equal Layer 0 `a-de-regt` Linear-Time Pike-VM Regex Wrapper
 *              & Color-Coded Regex Syntax Highlighter (Anchors/Quantifiers=WHITE,
 *              Groups/Alt=CYAN, Classes/Shorthand=BLUE, Escapes=PURPLE,
 *              Broken Delims=RED).
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef A_DE_REGT_REGEX_H
#define A_DE_REGT_REGEX_H

#include "utility_regex.h"
#include "a-de-regt_color.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Paint a regex pattern directly from its syntactic atoms into `out`.
 * Returns 0 if pattern delimiters are balanced, or 1 if a broken delim/escape
 * was highlighted in RED.
 */
int adr_regex_highlight_pattern(FILE *out, utility_slice_t pattern, int use_color);

/* Validate regex syntax & delimiter balance (returns 0 if valid, -1 on error) */
int adr_regex_validate_pattern(utility_slice_t pattern,
                               utility_u32_t *out_err_col,
                               char *out_msg,
                               size_t msg_cap);

#ifdef __cplusplus
}
#endif

#endif /* A_DE_REGT_REGEX_H */
