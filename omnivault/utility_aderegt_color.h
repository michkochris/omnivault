/******************************************************************************
 * Filename:    utility_aderegt_color.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Layer 0 Shared Zero-ncurses ANSI Color Palette & Safe CSI
 *              Escape Stripper (Pure ANSI C89, Zero getenv(), Zero <ctype.h>,
 *              Zero External Libs).
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_ADEREGT_COLOR_H
#define ARCH_UTILS_UTILITY_ADEREGT_COLOR_H

#include "utility_portable.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *reset;
    const char *cyan_bold;
    const char *white_bold;
    const char *red_bold;
    const char *green_bold;
    const char *blue_bold;
    const char *magenta;
    const char *dim_cyan;
    const char *reverse_cyan;
} ade_color_theme_t;

/* Shared read-only themes defined once in utility_aderegt_color.c */
extern const ade_color_theme_t ade_color_theme_ansi;
extern const ade_color_theme_t ade_color_theme_plain;

/* Select ANSI or plain theme explicitly (caller checks isatty/NO_COLOR in CLI) */
const ade_color_theme_t *ade_color_theme_get(int use_color);

/*
 * Strip ANSI CSI escape sequences (\033[...<0x40..0x7E>) from `src` into `dst`.
 * Always NUL-terminates `dst` when `dst_cap > 0`. Returns stripped byte count.
 */
size_t ade_color_strip_csi(const char *src, size_t len, char *dst, size_t dst_cap);

/* Write `data[0..len)` wrapped in optional `prefix` and `reset` sequences */
int ade_color_write_styled(FILE *out,
                           const char *prefix,
                           const char *reset,
                           const char *data,
                           size_t len);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_ADEREGT_COLOR_H */
