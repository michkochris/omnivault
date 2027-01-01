/******************************************************************************
 * Filename:    aderegt_main.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Standalone CLI wrapper for Layer 0 `a-de-regt` structural
 *              scanner and live stdout / `--dump-tokens` color lens.
 *              Pure ANSI C89, zero ncurses, zero <ctype.h>, zero external libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "utility_aderegt_color.h"
#include "utility_aderegt_lens.h"

static int adr_cli_use_color(FILE *out) {
    const char *no_color = getenv("NO_COLOR");
    const char *term     = getenv("TERM");
    if (no_color != NULL && no_color[0] != '\0') return 0;
    if (term != NULL && strcmp(term, "dumb") == 0) return 0;
    return isatty(fileno(out)) ? 1 : 0;
}

static void adr_cli_usage(FILE *out, int color) {
    const ade_color_theme_t *th = ade_color_theme_get(color);
    fprintf(out, "%s==============================================================%s\n",
            th->cyan_bold, th->reset);
    fprintf(out, "  %sa-de-regt%s  %sLayer 0 Structural Scanner & Color Lens%s\n",
            th->cyan_bold, th->reset, th->white_bold, th->reset);
    fprintf(out, "%s==============================================================%s\n",
            th->cyan_bold, th->reset);
    fprintf(out, "Usage:\n");
    fprintf(out, "  a-de-regt scan [--perl|--c89] [--no-color|--force-color] <file|->\n");
    fprintf(out, "  a-de-regt stream [--no-color|--force-color] [file|-]\n");
}

int main(int argc, char **argv) {
    int color = adr_cli_use_color(stdout);
    const char *sub;
    int perl_mode = 1;
    const char *path = NULL;
    int i;

    if (argc < 2 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        adr_cli_usage(stdout, color);
        return 0;
    }

    sub = argv[1];
    for (i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--perl") == 0) {
            perl_mode = 1;
        } else if (strcmp(argv[i], "--c89") == 0) {
            perl_mode = 0;
        } else if (strcmp(argv[i], "--no-color") == 0) {
            color = 0;
        } else if (strcmp(argv[i], "--force-color") == 0) {
            color = 1;
        } else if (path == NULL) {
            path = argv[i];
        }
    }

    if (strcmp(sub, "stream") == 0) {
        FILE *fp = stdin;
        int is_file = 0;
        char line_buf[4096];

        if (path != NULL && strcmp(path, "-") != 0) {
            fp = fopen(path, "rb");
            if (fp == NULL) {
                fprintf(stderr, "a-de-regt stream: cannot open '%s'\n", path);
                return 1;
            }
            is_file = 1;
        }
        while (fgets(line_buf, (int)sizeof(line_buf), fp) != NULL) {
            utility_slice_t sl;
            sl.data = line_buf;
            sl.len  = strlen(line_buf);
            ade_lens_stream_line(stdout, sl, color);
        }
        fflush(stdout);
        if (is_file) {
            fclose(fp);
        }
        return 0;
    }

    if (strcmp(sub, "scan") == 0) {
        FILE *fp = stdin;
        int is_file = 0;
        char *buf = NULL;
        size_t cap = 65536U;
        size_t len = 0U;
        size_t nread;
        utility_slice_t sl;
        ade_lens_scan_report_t rep;

        if (path != NULL && strcmp(path, "-") != 0) {
            fp = fopen(path, "rb");
            if (fp == NULL) {
                fprintf(stderr, "a-de-regt scan: cannot open '%s'\n", path);
                return 1;
            }
            is_file = 1;
        }
        buf = (char *)malloc(cap);
        if (buf == NULL) {
            if (is_file) fclose(fp);
            return 1;
        }
        while ((nread = fread(buf + len, 1U, cap - len, fp)) > 0U) {
            len += nread;
            if (len == cap) {
                char *nb;
                if (cap >= 8U * 1024U * 1024U) break;
                cap *= 2U;
                nb = (char *)realloc(buf, cap);
                if (nb == NULL) {
                    free(buf);
                    if (is_file) fclose(fp);
                    return 1;
                }
                buf = nb;
            }
        }
        if (is_file) {
            fclose(fp);
        }
        sl.data = buf;
        sl.len  = len;
        (void)ade_lens_scan_struct(sl, perl_mode, &rep);
        ade_lens_print_report(stdout, path ? path : "<stdin>", &rep, color);
        free(buf);
        return rep.balanced ? 0 : 1;
    }

    fprintf(stderr, "a-de-regt: unknown subcommand '%s' (try -h)\n", sub);
    return 1;
}
