/******************************************************************************
 * Filename:    a-de-regt_main.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Standalone CLI entrypoint for `a-de-regt` (A Decent Regex Recker)
 *              Co-Equal Layer 0 `-Wshadow` Language, Regex & Diagnostic Engine
 *              (stream | scan | xray | wrap | prompt | --version | -h).
 *              Pure ANSI C89, zero ncurses, zero -lutil, zero <ctype.h>.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "a-de-regt_color.h"
#include "a-de-regt_overkill.h"
#include "a-de-regt_diag.h"
#include "a-de-regt_xray.h"
#include "a-de-regt_stream.h"
#include "a-de-regt_pty.h"
#include "a-de-regt_prompt.h"

static int adr_cli_use_color(FILE *out, int color_mode) {
    const char *no_color;
    const char *term;
    if (color_mode > 0) return 1;
    if (color_mode < 0) return 0;
    no_color = getenv("NO_COLOR");
    term     = getenv("TERM");
    if (no_color != NULL && no_color[0] != '\0') return 0;
    if (term != NULL && strcmp(term, "dumb") == 0) return 0;
    return isatty(fileno(out)) ? 1 : 0;
}

static void adr_print_version(FILE *out, int use_color) {
    const adr_palette_t *p = adr_palette_get(use_color);
    fprintf(out, "%s   /\\%s\n", p->white, p->reset);
    fprintf(out, "%s  /  \\%s     %s_     _|  _     _ _   _  _|_%s\n",
            p->white, p->reset, p->cyan, p->reset);
    fprintf(out, "%s / /| \\%s   %s(_| - (_| (/_ - | (/_ (_|  |_%s\n",
            p->cyan, p->reset, p->cyan, p->reset);
    fprintf(out, "%s/__||__\\%s                        %s__|%s\n",
            p->cyan, p->reset, p->cyan, p->reset);
    fprintf(out, "%s[ %sa-de-regt%s | %sA Decent Regex Recker (-Wshadow)%s | %spure ANSI C89%s | %sGPLv3%s ]%s\n",
            p->cyan, p->white, p->cyan, p->white, p->cyan, p->white, p->cyan, p->white, p->cyan, p->reset);
}

static void adr_print_help(FILE *out, int use_color) {
    const adr_palette_t *p = adr_palette_get(use_color);
    adr_print_version(out, use_color);
    fprintf(out, "\n%sUsage:%s %sa-de-regt%s %s<command> [options] [args...]%s\n\n",
            p->white, p->reset, p->cyan, p->reset, p->white, p->reset);
    fprintf(out, "  %sstream%s  [--lang=auto|c89|perl|lua|sh|regex|diff|log|tokens] [--color=...] [--strip-ansi] [file ...]\n", p->cyan, p->reset);
    fprintf(out, "  %sscan%s    [--trace] [-Wall] [-Wtoken] [-Wop] [-Wsigil] [-Wregex] [-Wdelim] [-Wshadow] [-Wno-<cat>] [-Werror] [-q] [--lang=...] [file ...]\n", p->cyan, p->reset);
    fprintf(out, "  %sxray%s    --pattern=<re> [--lang=...] [file | -]\n", p->cyan, p->reset);
    fprintf(out, "  %swrap%s    [--pipe] [--raw] [--lang=...] [--expect=<re> --send=<str>]... [--timeout=<ms>] [--log=<path>] -- <cmd> [args...]\n", p->cyan, p->reset);
    fprintf(out, "  %sprompt%s  [--ps1=<fmt>] [--history=<N>] [--no-color] [--demo]\n", p->cyan, p->reset);
}

static int adr_read_all(const char *path, char **out_buf, size_t *out_len) {
    FILE *fp = stdin;
    int is_file = 0;
    char *buf;
    size_t cap = 65536U;
    size_t len = 0U;
    size_t nread;

    if (path != NULL && strcmp(path, "-") != 0) {
        fp = fopen(path, "rb");
        if (fp == NULL) return -1;
        is_file = 1;
    }
    buf = (char *)malloc(cap);
    if (buf == NULL) {
        if (is_file) fclose(fp);
        return -1;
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
                return -1;
            }
            buf = nb;
        }
    }
    buf[len] = '\0';
    if (is_file) fclose(fp);
    *out_buf = buf;
    *out_len = len;
    return 0;
}

static int cmd_stream(int argc, char **argv) {
    adr_overkill_cfg_t cfg;
    adr_lang_id_t lang = ADR_LANG_AUTO;
    int strip_ansi = 0;
    int file_count = 0;
    int rc = 0;
    int i;
    int use_color;

    adr_overkill_cfg_init(&cfg);
    for (i = 2; i < argc; ++i) {
        if (strncmp(argv[i], "--lang=", 7) == 0) {
            lang = adr_overkill_parse_lang(argv[i] + 7);
        } else if (strncmp(argv[i], "--config=", 9) == 0) {
            (void)adr_overkill_load_config(&cfg, argv[i] + 9);
        } else if (strcmp(argv[i], "--color=always") == 0 || strcmp(argv[i], "--force-color") == 0) {
            cfg.color_mode = 1;
        } else if (strcmp(argv[i], "--color=never") == 0 || strcmp(argv[i], "--no-color") == 0) {
            cfg.color_mode = -1;
        } else if (strcmp(argv[i], "--color=auto") == 0) {
            cfg.color_mode = 0;
        } else if (strcmp(argv[i], "--strip-ansi") == 0) {
            strip_ansi = 1;
        } else {
            file_count++;
        }
    }

    use_color = adr_cli_use_color(stdout, cfg.color_mode);
    if (file_count == 0) {
        return adr_stream_path("-", lang, use_color, strip_ansi, stdout);
    }

    for (i = 2; i < argc; ++i) {
        if (argv[i][0] == '-' && argv[i][1] != '\0') continue;
        if (adr_stream_path(argv[i], lang, use_color, strip_ansi, stdout) != 0) {
            rc = 1;
        }
    }
    return rc;
}

static int cmd_scan(int argc, char **argv) {
    adr_overkill_cfg_t cfg;
    adr_lang_id_t lang = ADR_LANG_AUTO;
    int file_count = 0;
    int explicit_filter = 0;
    utility_u32_t filter_mask = ADR_WARN_NONE;
    utility_u32_t disable_mask = ADR_WARN_NONE;
    int quiet = 0;
    int rc = 0;
    int i;
    int use_color;

    adr_overkill_cfg_init(&cfg);
    /* Default: Semantic IDE Mode (high-signal [func:*], [type:*], [data:*], [regex:*], [quotelike:*] + warnings/errors) */
    cfg.warn_mask = ADR_WARN_SEMANTIC | ADR_WARN_SHADOW | ADR_WARN_REGEX;

    for (i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "-Wall") == 0) {
            explicit_filter = 0;
            cfg.warn_mask = ADR_WARN_ALL | ADR_WARN_SEMANTIC;
            disable_mask = ADR_WARN_NONE;
        } else if (strcmp(argv[i], "--trace") == 0) {
            explicit_filter = 1;
            filter_mask |= ADR_WARN_TOKEN | ADR_WARN_OP | ADR_WARN_SIGIL | ADR_WARN_DELIM | ADR_WARN_REGEX | ADR_WARN_SHADOW;
        } else if (strcmp(argv[i], "-Wshadow") == 0) {
            explicit_filter = 1;
            filter_mask |= ADR_WARN_SHADOW;
        } else if (strcmp(argv[i], "-Wregex") == 0) {
            explicit_filter = 1;
            filter_mask |= ADR_WARN_REGEX;
        } else if (strcmp(argv[i], "-Wundef") == 0) {
            explicit_filter = 1;
            filter_mask |= ADR_WARN_UNDEF;
        } else if (strcmp(argv[i], "-Wunused") == 0) {
            explicit_filter = 1;
            filter_mask |= ADR_WARN_UNUSED;
        } else if (strcmp(argv[i], "-Wtoken") == 0) {
            explicit_filter = 1;
            filter_mask |= ADR_WARN_TOKEN | ADR_WARN_OP | ADR_WARN_SIGIL | ADR_WARN_DELIM | ADR_WARN_REGEX | ADR_WARN_SHADOW;
        } else if (strcmp(argv[i], "-Wdelim") == 0) {
            explicit_filter = 1;
            filter_mask |= ADR_WARN_DELIM;
        } else if (strcmp(argv[i], "-Wsigil") == 0) {
            explicit_filter = 1;
            filter_mask |= ADR_WARN_SIGIL;
        } else if (strcmp(argv[i], "-Wop") == 0) {
            explicit_filter = 1;
            filter_mask |= ADR_WARN_OP;
        } else if (strcmp(argv[i], "-Wno-token") == 0) {
            disable_mask |= ADR_WARN_TOKEN;
        } else if (strcmp(argv[i], "-Wno-regex") == 0) {
            disable_mask |= ADR_WARN_REGEX;
        } else if (strcmp(argv[i], "-Wno-delim") == 0) {
            disable_mask |= ADR_WARN_DELIM;
        } else if (strcmp(argv[i], "-Wno-sigil") == 0) {
            disable_mask |= ADR_WARN_SIGIL;
        } else if (strcmp(argv[i], "-Wno-op") == 0) {
            disable_mask |= ADR_WARN_OP;
        } else if (strcmp(argv[i], "-Wno-shadow") == 0) {
            disable_mask |= ADR_WARN_SHADOW;
        } else if (strcmp(argv[i], "-Werror") == 0) {
            cfg.werror_mask |= ADR_WARN_ALL;
        } else if (strcmp(argv[i], "-q") == 0 || strcmp(argv[i], "--quiet") == 0) {
            quiet = 1;
        } else if (strncmp(argv[i], "--lang=", 7) == 0) {
            lang = adr_overkill_parse_lang(argv[i] + 7);
        } else if (strncmp(argv[i], "--config=", 9) == 0) {
            (void)adr_overkill_load_config(&cfg, argv[i] + 9);
        } else if (strcmp(argv[i], "--no-color") == 0 || strcmp(argv[i], "--color=never") == 0) {
            cfg.color_mode = -1;
        } else if (strcmp(argv[i], "--force-color") == 0 || strcmp(argv[i], "--color=always") == 0) {
            cfg.color_mode = 1;
        } else {
            file_count++;
        }
    }

    if (explicit_filter) {
        cfg.warn_mask = filter_mask;
    }
    cfg.warn_mask &= ~disable_mask;
    if (quiet) {
        cfg.warn_mask |= ADR_WARN_QUIET;
    }

    use_color = adr_cli_use_color(stdout, cfg.color_mode);
    if (file_count == 0) {
        char *buf = NULL;
        size_t len = 0U;
        utility_slice_t sl;
        if (adr_read_all("-", &buf, &len) != 0) return 1;
        sl.data = buf; sl.len = len;
        rc = adr_xray_scan_source(stdout, "<stdin>", sl, lang, cfg.warn_mask, cfg.werror_mask, use_color, NULL);
        free(buf);
        return rc;
    }

    for (i = 2; i < argc; ++i) {
        char *buf = NULL;
        size_t len = 0U;
        utility_slice_t sl;
        if (argv[i][0] == '-' && argv[i][1] != '\0') continue;
        if (adr_read_all(argv[i], &buf, &len) != 0) {
            fprintf(stderr, "a-de-regt scan: cannot open '%s'\n", argv[i]);
            rc = 1;
            continue;
        }
        sl.data = buf; sl.len = len;
        if (adr_xray_scan_source(stdout, argv[i], sl, lang, cfg.warn_mask, cfg.werror_mask, use_color, NULL) != 0) {
            rc = 1;
        }
        free(buf);
    }
    return rc;
}

static int cmd_xray(int argc, char **argv) {
    const char *pattern = NULL;
    const char *path = "-";
    int color_mode = 0;
    utility_u32_t werror_mask = 0U;
    char *buf = NULL;
    size_t len = 0U;
    utility_slice_t pat_sl, in_sl;
    int i, rc;

    for (i = 2; i < argc; ++i) {
        if (strncmp(argv[i], "--pattern=", 10) == 0) {
            pattern = argv[i] + 10;
        } else if (strcmp(argv[i], "--pattern") == 0 && i + 1 < argc) {
            pattern = argv[++i];
        } else if (strcmp(argv[i], "-Werror") == 0) {
            werror_mask |= ADR_WARN_ALL;
        } else if (strcmp(argv[i], "--no-color") == 0 || strcmp(argv[i], "--color=never") == 0) {
            color_mode = -1;
        } else if (strcmp(argv[i], "--force-color") == 0 || strcmp(argv[i], "--color=always") == 0) {
            color_mode = 1;
        } else if (strncmp(argv[i], "--lang=", 7) == 0) {
            /* accepted */
        } else {
            path = argv[i];
        }
    }

    if (pattern == NULL) {
        fprintf(stderr, "a-de-regt xray: --pattern=<re> is required\n");
        return 1;
    }
    if (adr_read_all(path, &buf, &len) != 0) {
        fprintf(stderr, "a-de-regt xray: cannot open '%s'\n", path);
        return 1;
    }

    pat_sl.data = pattern; pat_sl.len = strlen(pattern);
    in_sl.data  = buf;     in_sl.len  = len;
    rc = adr_xray_run_pattern(stdout, path, pat_sl, in_sl, werror_mask,
                              adr_cli_use_color(stdout, color_mode));
    free(buf);
    return rc;
}

static int cmd_wrap(int argc, char **argv) {
    adr_pty_cfg_t cfg;
    adr_pty_result_t res;
    int color_mode = 0;
    int cmd_idx = -1;
    int i;

    adr_pty_cfg_init(&cfg, 1);
    for (i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--") == 0) {
            cmd_idx = i + 1;
            break;
        } else if (strcmp(argv[i], "--pipe") == 0) {
            cfg.pipe_mode = 1;
        } else if (strcmp(argv[i], "--raw") == 0) {
            cfg.raw_mode = 1;
        } else if (strcmp(argv[i], "--no-color") == 0 || strcmp(argv[i], "--color=never") == 0) {
            color_mode = -1;
        } else if (strcmp(argv[i], "--force-color") == 0 || strcmp(argv[i], "--color=always") == 0) {
            color_mode = 1;
        } else if (strncmp(argv[i], "--lang=", 7) == 0) {
            cfg.lang = adr_overkill_parse_lang(argv[i] + 7);
        } else if (strncmp(argv[i], "--timeout=", 10) == 0) {
            cfg.timeout_ms = atoi(argv[i] + 10);
        } else if (strcmp(argv[i], "--timeout") == 0 && i + 1 < argc) {
            cfg.timeout_ms = atoi(argv[++i]);
        } else if (strncmp(argv[i], "--log=", 6) == 0) {
            cfg.log_path = argv[i] + 6;
        } else if (strncmp(argv[i], "--expect=", 9) == 0 && i + 1 < argc &&
                   strncmp(argv[i + 1], "--send=", 7) == 0) {
            (void)adr_pty_cfg_add_rule(&cfg, argv[i] + 9, argv[i + 1] + 7, 1);
            i++;
        } else if (strcmp(argv[i], "--expect") == 0 && i + 3 < argc &&
                   strcmp(argv[i + 2], "--send") == 0) {
            (void)adr_pty_cfg_add_rule(&cfg, argv[i + 1], argv[i + 3], 1);
            i += 3;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "a-de-regt wrap: unknown option '%s'\n", argv[i]);
            return 1;
        } else {
            cmd_idx = i;
            break;
        }
    }

    if (cmd_idx < 0 || cmd_idx >= argc) {
        fprintf(stderr, "a-de-regt wrap: usage: a-de-regt wrap [opts] -- <cmd> [args...]\n");
        return 1;
    }

    cfg.use_color = adr_cli_use_color(stdout, color_mode);
    (void)adr_tty_get_size(STDOUT_FILENO, &cfg.init_rows, &cfg.init_cols);
    if (adr_pty_run(&cfg, &argv[cmd_idx], stdout, stderr, &res) != 0) {
        fprintf(stderr, "a-de-regt wrap: PTY/pipe execution failed\n");
        return 1;
    }
    return res.child_exit_code;
}

static int cmd_prompt(int argc, char **argv) {
    adr_prompt_cfg_t cfg;
    int color_mode = 0;
    int i;

    memset(&cfg, 0, sizeof(cfg));
    cfg.ps1         = "a-de-regt$ ";
    cfg.history_cap = 32U;

    for (i = 2; i < argc; ++i) {
        if (strncmp(argv[i], "--ps1=", 6) == 0) {
            cfg.ps1 = argv[i] + 6;
        } else if (strncmp(argv[i], "--history=", 10) == 0) {
            cfg.history_cap = (unsigned int)atoi(argv[i] + 10);
        } else if (strcmp(argv[i], "--no-color") == 0) {
            color_mode = -1;
        } else if (strcmp(argv[i], "--force-color") == 0) {
            color_mode = 1;
        } else if (strcmp(argv[i], "--demo") == 0) {
            cfg.demo_mode = 1;
        }
    }
    cfg.use_color = adr_cli_use_color(stdout, color_mode);
    return adr_prompt_run(&cfg);
}

int a_de_regt_main(int argc, char **argv) {
    int use_color = adr_cli_use_color(stdout, 0);

    if (argc >= 2 && (strcmp(argv[1], "-v") == 0 || strcmp(argv[1], "--version") == 0)) {
        adr_print_version(stdout, use_color);
        return 0;
    }
    if (argc < 2 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        adr_print_help(stdout, use_color);
        return 0;
    }

    if (strcmp(argv[1], "stream") == 0) return cmd_stream(argc, argv);
    if (strcmp(argv[1], "scan") == 0)   return cmd_scan(argc, argv);
    if (strcmp(argv[1], "xray") == 0)   return cmd_xray(argc, argv);
    if (strcmp(argv[1], "wrap") == 0)   return cmd_wrap(argc, argv);
    if (strcmp(argv[1], "prompt") == 0) return cmd_prompt(argc, argv);

    fprintf(stderr, "a-de-regt: unknown command '%s' (try -h)\n", argv[1]);
    return 1;
}

#ifndef A_DE_REGT_EMBEDDED
int main(int argc, char **argv) {
    return a_de_regt_main(argc, argv);
}
#endif
