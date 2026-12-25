/******************************************************************************
- Filename:    test_pkg_vercmp_ux.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-25
- Description: Strict ANSI C89 Unit Test for Tri-Distro Version Comparison
               (deb / rpm / arch) and Blue/Cyan/White UX + NO_COLOR Hygiene.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_tri_pkg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(void) {
    int failed = 0;

    /* 1. [VERCMP] deb-pkg epoch / tilde / revision ordering */
    {
        int ok = 1;
        if (utility_tri_vercmp(UTILITY_DISTRO_DEBIAN, "1:1.0-1", "2.0-1") <= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_DEBIAN, "1.0~rc1-1", "1.0-1") >= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_DEBIAN, "1.0~beta1", "1.0~rc1") >= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_DEBIAN, "1.0~rc1", "1.0") >= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_DEBIAN, "1:1.3.dfsg-3", "1:1.3.dfsg-3.1") >= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_DEBIAN, "1.0-1", "1.0-1") != 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_DEBIAN, "1.0-1", "1.0-2") >= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_DEBIAN, "2.10-1", "2.2-1") <= 0) ok = 0;

        if (ok) {
            printf("[VERCMP]  deb-pkg  epoch/tilde/revision ordering     : PASS\n");
        } else {
            printf("[VERCMP]  deb-pkg  epoch/tilde/revision ordering     : FAIL\n");
            failed++;
        }
    }

    /* 2. [VERCMP] rpm-pkg EVR / tilde / caret ordering */
    {
        int ok = 1;
        if (utility_tri_vercmp(UTILITY_DISTRO_FEDORA, "1:1.0-1.fc43", "2.0-1.fc43") <= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_FEDORA, "1.0~beta1-1", "1.0-1") >= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_FEDORA, "1.0-1", "1.0^20260101-1") >= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_FEDORA, "1.0-1.fc43", "1.0-2.fc43") >= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_FEDORA, "1.0-1.fc43", "1.0-1.fc43") != 0) ok = 0;

        if (ok) {
            printf("[VERCMP]  rpm-pkg  EVR/tilde/caret ordering          : PASS\n");
        } else {
            printf("[VERCMP]  rpm-pkg  EVR/tilde/caret ordering          : FAIL\n");
            failed++;
        }
    }

    /* 3. [VERCMP] arch-pkg pacman vercmp ordering */
    {
        int ok = 1;
        if (utility_tri_vercmp(UTILITY_DISTRO_ARCH, "1:1.0-1", "2.0-1") <= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_ARCH, "1.0a-1", "1.0-1") >= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_ARCH, "1.0-1", "1.0-2") >= 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_ARCH, "1.0-1", "1.0-1") != 0) ok = 0;
        if (utility_tri_vercmp(UTILITY_DISTRO_ARCH, "2.10-1", "2.2-1") <= 0) ok = 0;

        if (ok) {
            printf("[VERCMP]  arch-pkg pacman vercmp ordering            : PASS\n");
        } else {
            printf("[VERCMP]  arch-pkg pacman vercmp ordering            : FAIL\n");
            failed++;
        }
    }

    /* 4. [UX] Blue/Cyan/White palette + NO_COLOR / non-TTY strip check */
    {
        utility_ui_theme_t theme;
        char ansi_buf[256];
        char plain_buf[256];
        char tmp_path[128];
        FILE *fp;
        char file_buf[2048];
        size_t nread = 0U;
        int ok = 1;

        utility_ui_theme_arch_utils(&theme);
        if (!theme.color_primary || strcmp(theme.color_primary, "\033[1;34m") != 0) ok = 0;
        if (!theme.color_accent  || strcmp(theme.color_accent,  "\033[1;36m") != 0) ok = 0;
        if (!theme.color_text    || strcmp(theme.color_text,    "\033[1;37m") != 0) ok = 0;
        if (!theme.arrow_glyph   || strcmp(theme.arrow_glyph,   "->") != 0) ok = 0;

        utility_ui_format_progress(&theme, "deb-pkg", 50.0, 1, ansi_buf, sizeof(ansi_buf));
        utility_ui_format_progress(&theme, "deb-pkg", 50.0, 0, plain_buf, sizeof(plain_buf));
        if (strchr(ansi_buf, '\033') == NULL) ok = 0;
        if (strchr(plain_buf, '\033') != NULL) ok = 0;

        /* Verify non-TTY file output & NO_COLOR=1 emit zero ANSI escapes */
        setenv("NO_COLOR", "1", 1);
        if (utility_ui_use_color(stdout) != 0) ok = 0;

        sprintf(tmp_path, "/tmp/test_ux_nocolor_%lu.txt", (unsigned long)getpid());
        fp = fopen(tmp_path, "wb+");
        if (!fp) {
            ok = 0;
        } else {
            utility_ui_print_batch_header(&theme, fp, "deb-pkg", "batch install", "/tmp/alt");
            utility_ui_print_batch_stage(&theme, fp, "Resolving batch (1 requested) ...");
            utility_ui_print_batch_row(&theme, fp, "zlib1g", "1:1.3.dfsg-3", "1:1.3.dfsg-3.1", "UPGRADE");
            utility_ui_print_batch_complete(&theme, fp, 1U, 0U);
            rewind(fp);
            nread = fread(file_buf, 1U, sizeof(file_buf) - 1U, fp);
            file_buf[nread] = '\0';
            fclose(fp);
            (void)unlink(tmp_path);

            if (memchr(file_buf, '\033', nread) != NULL) ok = 0;
            if (strstr(file_buf, "-> Resolving batch") == NULL) ok = 0;
            if (strstr(file_buf, "[UPGRADE]") == NULL) ok = 0;
            if (strstr(file_buf, "[OK] Batch complete:") == NULL) ok = 0;
        }

        if (ok) {
            printf("[UX]      Blue/Cyan/White TTY + NO_COLOR strip check : PASS\n");
        } else {
            printf("[UX]      Blue/Cyan/White TTY + NO_COLOR strip check : FAIL\n");
            failed++;
        }
    }

    return (failed == 0) ? 0 : 1;
}
