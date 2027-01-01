/******************************************************************************
 * Filename:    utility_aderegt_color.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Layer 0 Shared Zero-ncurses ANSI Color Palette & Safe CSI
 *              Escape Stripper (Pure ANSI C89, Zero getenv(), Zero <ctype.h>,
 *              Zero External Libs).
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_aderegt_color.h"

const ade_color_theme_t ade_color_theme_ansi = {
    "\033[0m",
    "\033[1;36m",
    "\033[1;97m",
    "\033[1;91m",
    "\033[1;92m",
    "\033[1;94m",
    "\033[95m",
    "\033[2;36m",
    "\033[1;7;36m"
};

const ade_color_theme_t ade_color_theme_plain = {
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    ""
};

const ade_color_theme_t *ade_color_theme_get(int use_color) {
    return use_color ? &ade_color_theme_ansi : &ade_color_theme_plain;
}

size_t ade_color_strip_csi(const char *src, size_t len, char *dst, size_t dst_cap) {
    size_t i = 0U;
    size_t out = 0U;

    if (dst == NULL || dst_cap == 0U) {
        return 0U;
    }
    if (src == NULL || len == 0U) {
        dst[0] = '\0';
        return 0U;
    }

    while (i < len && out + 1U < dst_cap) {
        if ((unsigned char)src[i] == 27U && i + 1U < len && src[i + 1U] == '[') {
            i += 2U;
            while (i < len) {
                unsigned char b = (unsigned char)src[i++];
                if (b >= 0x40U && b <= 0x7EU) {
                    break;
                }
            }
            continue;
        }
        dst[out++] = src[i++];
    }

    dst[out] = '\0';
    return out;
}

int ade_color_write_styled(FILE *out,
                           const char *prefix,
                           const char *reset,
                           const char *data,
                           size_t len) {
    if (out == NULL) {
        return -1;
    }
    if (prefix != NULL && prefix[0] != '\0') {
        fputs(prefix, out);
    }
    if (data != NULL && len > 0U) {
        (void)fwrite(data, 1U, len, out);
    }
    if (reset != NULL && reset[0] != '\0' && prefix != NULL && prefix[0] != '\0') {
        fputs(reset, out);
    }
    return 0;
}
