/******************************************************************************
- Filename:    perlz_command.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Standalone CLI entrypoint for perlz (Clean-Room, Multi-Threaded
               Micro-Perl Systems Runtime on Layer 0 arch-utils).
               Supports -e, -n, -p, -ne, -pe one-liner loops with lexical $_,
               multi-file + "-" / stdin streaming, and PERLZ_CFG_FLAG_ALLOW_IO.
               Pure ANSI C89, zero <ctype.h>, zero external libs.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "perlz_api_abi.h"
#include "perlz_internal.h"
#include "perlz_lexer.h"
#ifdef PERLZ_USE_ADEREGT_DIAG
#include "a-de-regt_diag.h"
#endif

#ifdef PERLZ_USE_ADEREGT_DIAG
static utility_u32_t perlz_measure_tok_span(utility_slice_t line_sl, utility_u32_t col) {
    size_t idx;
    size_t n = 0U;
    unsigned char c;
    if (line_sl.data == NULL || line_sl.len == 0U || col == 0U) return 1U;
    idx = (size_t)(col - 1U);
    if (idx >= line_sl.len) return 1U;
    c = (unsigned char)line_sl.data[idx];
    /* 3-char operators: **=, //=, ||=, &&=, <=>, <<=, >>= */
    if (idx + 2U < line_sl.len) {
        char c1 = line_sl.data[idx + 1U];
        char c2 = line_sl.data[idx + 2U];
        if ((c == '*' && c1 == '*' && c2 == '=') ||
            (c == '/' && c1 == '/' && c2 == '=') ||
            (c == '|' && c1 == '|' && c2 == '=') ||
            (c == '&' && c1 == '&' && c2 == '=') ||
            (c == '<' && c1 == '=' && c2 == '>') ||
            (c == '<' && c1 == '<' && c2 == '=') ||
            (c == '>' && c1 == '>' && c2 == '=') ||
            (c == '.' && c1 == '.' && c2 == '.')) {
            return 3U;
        }
    }
    /* Sigil + variable name ($foo, @arr, %hash, $#arr) */
    if (c == '$' || c == '@' || c == '%') {
        n = 1U;
        if (c == '$' && idx + 1U < line_sl.len && line_sl.data[idx + 1U] == '#') n = 2U;
        while (idx + n < line_sl.len) {
            unsigned char ch = (unsigned char)line_sl.data[idx + n];
            if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                (ch >= '0' && ch <= '9') || ch == '_') {
                n++;
            } else {
                break;
            }
        }
        return (utility_u32_t)(n > 0U ? n : 1U);
    }
    /* Identifier or number */
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (c >= '0' && c <= '9')) {
        while (idx + n < line_sl.len) {
            unsigned char ch = (unsigned char)line_sl.data[idx + n];
            if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                (ch >= '0' && ch <= '9') || ch == '_') {
                n++;
            } else {
                break;
            }
        }
        return (utility_u32_t)(n > 0U ? n : 1U);
    }
    /* 2-char operators */
    if (idx + 1U < line_sl.len) {
        char c1 = line_sl.data[idx + 1U];
        if ((c == '*' && (c1 == '*' || c1 == '=')) ||
            (c == '/' && (c1 == '/' || c1 == '=')) ||
            (c == '=' && (c1 == '=' || c1 == '~' || c1 == '>')) ||
            (c == '!' && (c1 == '=' || c1 == '~')) ||
            (c == '-' && (c1 == '>' || c1 == '-' || c1 == '=')) ||
            (c == '+' && (c1 == '+' || c1 == '=')) ||
            (c == '<' && (c1 == '=' || c1 == '<')) ||
            (c == '>' && (c1 == '=' || c1 == '>')) ||
            (c == '&' && (c1 == '&' || c1 == '=')) ||
            (c == '|' && (c1 == '|' || c1 == '=')) ||
            (c == '.' && (c1 == '.' || c1 == '=')) ||
            (c == '^' && c1 == '=') ||
            (c == '%' && c1 == '=')) {
            return 2U;
        }
    }
    return 1U;
}
#endif

static int perlz_use_color(FILE *out) {
    const char *no_color = getenv("NO_COLOR");
    const char *term = getenv("TERM");
    if (no_color != NULL && no_color[0] != '\0') return 0;
    if (term != NULL && strcmp(term, "dumb") == 0) return 0;
    return isatty(fileno(out)) ? 1 : 0;
}

static void perlz_print_banner(FILE *out) {
    int color = perlz_use_color(out);
    const char *c_hi  = color ? "\033[1;36m" : "";
    const char *c_wht = color ? "\033[1;37m" : "";
    const char *c_rst = color ? "\033[0m"    : "";

    fprintf(out, "%s _=_   _  _  _ | _%s\n", c_hi, c_rst);
    fprintf(out, "%s( / ) |_)(/_|  | /_%s\n", c_hi, c_rst);
    fprintf(out, "%s `-'  |%s\n", c_hi, c_rst);
    fprintf(out, "%s[%s %sperlz_v1.0.0%s %s|%s %smulti-thread%s %s|%s %sGPLv3%s %s]%s\n",
            c_hi, c_rst, c_wht, c_rst, c_hi, c_rst, c_wht, c_rst,
            c_hi, c_rst, c_wht, c_rst, c_hi, c_rst);
}

static void perlz_print_version(FILE *out) {
    perlz_print_banner(out);
}

static void perlz_print_help(FILE *out) {
    int color = perlz_use_color(out);
    const char *c_hi  = color ? "\033[1;36m" : "";
    const char *c_wht = color ? "\033[1;37m" : "";
    const char *c_rst = color ? "\033[0m"    : "";

    perlz_print_banner(out);
    fprintf(out, "\n%sUsage: perlz [options] [script.pl] [files...]%s\n\n",
            c_wht, c_rst);
    fprintf(out, "  %s-e <code>%s       %srun one-liner code%s\n", c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s-n%s              %sloop over input lines (lexical $_)%s\n", c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s-p%s              %sloop and auto-print $_%s\n", c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s-I <dir>%s        %sadd module search path%s\n", c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s--no-env%s        %signore PERLZ_PATH%s\n", c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s--no-net%s        %sdisable network access%s\n", c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s--dump-tokens%s   %sdump Stage A/B tokens (X-ray mode)%s\n", c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s--parse-only%s    %scompile/syntax-check without executing%s\n", c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s-v, --version%s   %sprint version%s\n", c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s-h, --help%s      %sprint this help%s\n", c_hi, c_rst, c_wht, c_rst);
}

static int perlz_read_file(const char *path, char **out_buf, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    long sz;
    char *buf;
    size_t got;
    if (!fp) return -1;
    if (fseek(fp, 0L, SEEK_END) != 0) { fclose(fp); return -1; }
    sz = ftell(fp);
    if (sz < 0L || (size_t)sz > (size_t)(4U * 1024U * 1024U)) { fclose(fp); return -1; }
    rewind(fp);
    buf = (char *)malloc((size_t)sz + 1U);
    if (!buf) { fclose(fp); return -1; }
    got = (sz > 0L) ? fread(buf, 1U, (size_t)sz, fp) : 0U;
    buf[got] = '\0';
    fclose(fp);
    *out_buf = buf;
    *out_len = got;
    return 0;
}

static char *perlz_wrap_line_loop(const char *code, size_t code_len, int auto_print, size_t *out_len) {
    const char *prefix = "while (1) { my $_ = readline(); if (!defined($_)) { last; } ";
    const char *suffix = auto_print ? "; print $_; }" : "; }";
    size_t plen = strlen(prefix);
    size_t slen = strlen(suffix);
    size_t total = plen + code_len + slen;
    char *buf = (char *)malloc(total + 1U);
    if (!buf) return NULL;
    memcpy(buf, prefix, plen);
    memcpy(buf + plen, code, code_len);
    memcpy(buf + plen + code_len, suffix, slen);
    buf[total] = '\0';
    if (out_len) *out_len = total;
    return buf;
}

PERLZ_API int perlz_main_with_xs_init(
    int argc,
    char **argv,
    perlz_stage_xs_init_fn xs_init_fn
) {
    const char *inline_code = NULL;
    const char *script_path = NULL;
    char *file_buf = NULL;
    char *wrapped_buf = NULL;
    size_t file_len = 0U;
    const char *src = NULL;
    size_t src_len = 0U;
    int flag_n = 0;
    int flag_p = 0;
    int flag_dump_tokens = 0;
    int flag_parse_only = 0;
    int allow_net = 1;
    int allow_env = 1;
    char *env_path_buf = NULL;
    const char *inc_dirs[16];
    utility_u32_t inc_count = 0U;
    int first_file_arg = argc;
    perlz_prog_t *prog = NULL;
    perlz_cfg_t cfg;
    perlz_result_t res;
    utility_i32_t rc;
    int i;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            perlz_print_help(stdout);
            return 0;
        } else if (strcmp(a, "-v") == 0 || strcmp(a, "--version") == 0) {
            perlz_print_version(stdout);
            return 0;
        } else if (strcmp(a, "--no-net") == 0) {
            allow_net = 0;
        } else if (strcmp(a, "--no-env") == 0) {
            allow_env = 0;
        } else if (strcmp(a, "--dump-tokens") == 0) {
            flag_dump_tokens = 1;
        } else if (strcmp(a, "--parse-only") == 0) {
            flag_parse_only = 1;
        } else if (strcmp(a, "--") == 0) {
            first_file_arg = i + 1;
            break;
        } else if (a[0] == '-' && a[1] != '\0') {
            const char *p = a + 1;
            while (*p != '\0') {
                if (*p == 'n') {
                    flag_n = 1;
                    p++;
                } else if (*p == 'p') {
                    flag_p = 1;
                    p++;
                } else if (*p == 'I') {
                    const char *dir = NULL;
                    if (p[1] != '\0') {
                        dir = p + 1;
                    } else if (i + 1 < argc) {
                        dir = argv[++i];
                    } else {
                        fprintf(stderr, "perlz: -I requires directory argument\n");
                        return 2;
                    }
                    if (dir && dir[0] != '\0' && inc_count < 16U) {
                        inc_dirs[inc_count++] = dir;
                    }
                    break;
                } else if (*p == 'e') {
                    if (p[1] != '\0') {
                        inline_code = p + 1;
                    } else if (i + 1 < argc) {
                        inline_code = argv[++i];
                    } else {
                        fprintf(stderr, "perlz: -e requires code argument\n");
                        return 2;
                    }
                    break;
                } else {
                    fprintf(stderr, "perlz: unknown option '-%c'\n", *p);
                    return 2;
                }
            }
        } else {
            if (!inline_code && !script_path) {
                script_path = a;
                first_file_arg = i + 1;
            } else {
                first_file_arg = i;
            }
            break;
        }
    }

    if (inline_code) {
        src = inline_code;
        src_len = strlen(inline_code);
    } else if (script_path) {
        if (perlz_read_file(script_path, &file_buf, &file_len) != 0) {
            fprintf(stderr, "perlz: cannot open '%s'\n", script_path);
            return 1;
        }
        src = file_buf;
        src_len = file_len;
    } else {
        perlz_print_help(stdout);
        return 1;
    }

    if (flag_n || flag_p) {
        wrapped_buf = perlz_wrap_line_loop(src, src_len, flag_p, &src_len);
        if (!wrapped_buf) {
            free(file_buf);
            fprintf(stderr, "perlz: out of memory\n");
            return 1;
        }
        src = wrapped_buf;
    }

    if (flag_dump_tokens) {
        int drc = perlz_lexer_dump_tokens(src, src_len, stdout);
        free(wrapped_buf);
        free(file_buf);
        return (drc == 0) ? 0 : 1;
    }

    /* Append PERLZ_PATH entries AFTER -I flags; skip empty ':' segments (never implicit '.') */
    if (allow_env) {
        const char *env_val = getenv("PERLZ_PATH");
        if (env_val && env_val[0] != '\0') {
            size_t elen = strlen(env_val);
            env_path_buf = (char *)malloc(elen + 1U);
            if (env_path_buf) {
                char *cur = env_path_buf;
                memcpy(env_path_buf, env_val, elen + 1U);
                while (*cur != '\0' && inc_count < 16U) {
                    char *colon = strchr(cur, ':');
                    if (colon) *colon = '\0';
                    if (cur[0] != '\0') {
                        inc_dirs[inc_count++] = cur;
                    }
                    if (!colon) break;
                    cur = colon + 1;
                }
            }
        }
    }

    perlz_cfg_init(&cfg);
    cfg.flags |= PERLZ_CFG_FLAG_ALLOW_IO;
    if (allow_net) cfg.flags |= PERLZ_CFG_FLAG_ALLOW_NET;
    if (inc_count > 0U) {
        cfg.inc_dirs = inc_dirs;
        cfg.inc_dir_count = inc_count;
    }

    rc = perlz_compile(&cfg, src, src_len, &prog, &res);
    if (rc != PERLZ_OK) {
        const char *fname = (script_path != NULL && script_path[0] != '\0') ? script_path : "<eval>";
        const char *emsg  = res.err_msg[0] ? res.err_msg : "syntax error";
#ifdef PERLZ_USE_ADEREGT_DIAG
        adr_diag_entry_t de;
        utility_slice_t full_sl;
        utility_slice_t empty_sl;
        utility_slice_t line_sl;
        size_t flen = strlen(fname);
        size_t mlen = strlen(emsg);
        memset(&de, 0, sizeof(de));
        de.severity  = (utility_u32_t)ADR_SEV_ERROR;
        de.warn_flag = ADR_WARN_NONE;
        de.line      = (res.err_line > 0U) ? res.err_line : 1U;
        de.col       = (res.err_col > 0U) ? res.err_col : 1U;
        de.span_len  = 4U;
        de.bang_tail = 0U;
        if (flen >= sizeof(de.file)) flen = sizeof(de.file) - 1U;
        memcpy(de.file, fname, flen);
        de.file[flen] = '\0';
        if (mlen >= sizeof(de.message)) mlen = sizeof(de.message) - 1U;
        memcpy(de.message, emsg, mlen);
        de.message[mlen] = '\0';
        full_sl.data  = src;
        full_sl.len   = src_len;
        empty_sl.data = "";
        empty_sl.len  = 0U;
        line_sl = adr_diag_extract_line(full_sl, de.line);
        de.span_len = perlz_measure_tok_span(line_sl, de.col);
        (void)adr_diag_emit(stderr, &de, line_sl,
                            NULL, empty_sl, 0U, perlz_use_color(stderr));
#else
        fprintf(stderr, "%s:%lu:%lu: error: %s\n",
                fname, (unsigned long)res.err_line, (unsigned long)res.err_col, emsg);
#endif
        free(env_path_buf);
        free(wrapped_buf);
        free(file_buf);
        return 1;
    }
    free(env_path_buf);
    free(wrapped_buf);
    free(file_buf);

    if (flag_parse_only) {
        perlz_prog_destroy(prog);
        printf("perlz: syntax OK\n");
        return 0;
    }

    if (xs_init_fn != NULL) {
        perlz_status_t xrc = xs_init_fn(prog);
        if (xrc != PERLZ_OK) {
            fprintf(stderr, "perlz: XS stage init failed (code %d)\n", (int)xrc);
            perlz_prog_destroy(prog);
            return 1;
        }
    }

    if ((flag_n || flag_p) && first_file_arg < argc) {
        int exit_code = 0;
        for (i = first_file_arg; i < argc; i++) {
            const char *path = argv[i];
            FILE *in_fp = NULL;
            int close_in = 0;
            if (strcmp(path, "-") == 0) {
                in_fp = stdin;
            } else {
                in_fp = fopen(path, "rb");
                if (!in_fp) {
                    fprintf(stderr, "perlz: cannot open '%s'\n", path);
                    perlz_prog_destroy(prog);
                    return 1;
                }
                close_in = 1;
            }
            rc = perlz_vm_run_ex(prog, &cfg, in_fp, stdout, NULL, stderr, NULL, 0U, &res);
            if (close_in) fclose(in_fp);
            if (rc != PERLZ_OK) {
                fprintf(stderr, "perlz: runtime fault (code %d, steps=%lu)\n",
                        (int)rc, (unsigned long)res.steps_executed);
                perlz_prog_destroy(prog);
                return 1;
            }
            if (res.exit_code != 0) exit_code = (int)res.exit_code;
        }
        perlz_prog_destroy(prog);
        return exit_code;
    }

    {
        const char *const *s_argv = NULL;
        utility_u32_t s_argc = 0U;
        if (first_file_arg < argc) {
            s_argv = (const char *const *)&argv[first_file_arg];
            s_argc = (utility_u32_t)(argc - first_file_arg);
        }
        rc = perlz_vm_run_ex(prog, &cfg, stdin, stdout, NULL, stderr, s_argv, s_argc, &res);
    }
    perlz_prog_destroy(prog);
    if (rc != PERLZ_OK) {
        fprintf(stderr, "perlz: runtime fault (code %d, steps=%lu)%s%s\n",
                (int)rc, (unsigned long)res.steps_executed,
                res.err_msg[0] ? ": " : "", res.err_msg);
        return 1;
    }
    return (int)res.exit_code;
}

PERLZ_API int perlz_main(int argc, char **argv) {
    return perlz_main_with_xs_init(argc, argv, NULL);
}

#if !defined(OMNIVAULT_EMBED_PERLZ) && !defined(ARCH_UTILS_EMBED_PERLZ) && !defined(PERLZ_STAGE_EXTERNAL_MAIN)
int main(int argc, char **argv) {
    return perlz_main(argc, argv);
}
#endif
