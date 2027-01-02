/******************************************************************************
 * Filename:    a-de-regt_color.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Co-Equal Layer 0 `a-de-regt` Shared Zero-ncurses ANSI Palette
 *              (White/Cyan/Blue/Purple/Red) & Safe CSI Escape Stripper.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef A_DE_REGT_COLOR_H
#define A_DE_REGT_COLOR_H

#include "utility_portable.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ADR_COL_WHITE  "\033[1;37m"
#define ADR_COL_CYAN   "\033[1;36m"
#define ADR_COL_BLUE   "\033[1;34m"
#define ADR_COL_PURPLE "\033[1;35m"
#define ADR_COL_RED    "\033[1;31m"
#define ADR_COL_GREEN  "\033[1;32m"
#define ADR_COL_RESET  "\033[0m"

typedef struct {
    const char *white;
    const char *cyan;
    const char *blue;
    const char *purple;
    const char *red;
    const char *green;
    const char *reset;
} adr_palette_t;

/* Shared read-only palettes defined once in a-de-regt_color.c */
extern const adr_palette_t adr_palette_ansi;
extern const adr_palette_t adr_palette_plain;

/* Caller performs isatty()/NO_COLOR check in CLI and passes use_color=0|1 */
const adr_palette_t *adr_palette_get(int use_color);

/* Strip ANSI CSI sequences (\033[...<0x40..0x7E>) into NUL-terminated dst */
size_t adr_color_strip_csi(const char *src, size_t len, char *dst, size_t dst_cap);

/* Emit data[0..len) wrapped in optional color prefix + reset */
int adr_color_emit(FILE *out,
                   const char *col,
                   const char *rst,
                   const char *data,
                   size_t len);

#ifdef __cplusplus
}
#endif

#endif /* A_DE_REGT_COLOR_H */
