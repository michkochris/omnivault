/******************************************************************************
 * Filename:    a-de-regt_color.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Co-Equal Layer 0 `a-de-regt` Shared Zero-ncurses ANSI Palette
 *              (White/Cyan/Blue/Purple/Red) & Safe CSI Escape Stripper.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "a-de-regt_color.h"

const adr_palette_t adr_palette_ansi = {
    ADR_COL_WHITE,
    ADR_COL_CYAN,
    ADR_COL_BLUE,
    ADR_COL_PURPLE,
    ADR_COL_RED,
    ADR_COL_GREEN,
    ADR_COL_RESET
};

const adr_palette_t adr_palette_plain = {
    "",
    "",
    "",
    "",
    "",
    "",
    ""
};

const adr_palette_t *adr_palette_get(int use_color) {
    return use_color ? &adr_palette_ansi : &adr_palette_plain;
}

size_t adr_color_strip_csi(const char *src, size_t len, char *dst, size_t dst_cap) {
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

int adr_color_emit(FILE *out,
                   const char *col,
                   const char *rst,
                   const char *data,
                   size_t len) {
    if (out == NULL) {
        return -1;
    }
    if (col != NULL && col[0] != '\0') {
        fputs(col, out);
    }
    if (data != NULL && len > 0U) {
        (void)fwrite(data, 1U, len, out);
    }
    if (rst != NULL && rst[0] != '\0' && col != NULL && col[0] != '\0') {
        fputs(rst, out);
    }
    return 0;
}
