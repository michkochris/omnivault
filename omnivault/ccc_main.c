/******************************************************************************
- Filename:    ccc_main.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Standalone multi-call CCC (Clean C89 Compiler Collection)
               entrypoint supporting ccc_c, ccc_cc, ccc_java, ccc_fortran,
               ccc_go, ccc_rust, ccc_zig, ccc_ada, ccc_cobol, and ccc_xs.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "compiler_frontend.h"

static int ccc_use_color(FILE *out) {
    const char *no_color = getenv("NO_COLOR");
    if (no_color != NULL && no_color[0] != '\0') {
        return 0;
    }
    return isatty(fileno(out)) ? 1 : 0;
}

static void ccc_print_banner(FILE *out, int use_color) {
    const char *c = use_color ? "\033[1;36m" : "";
    const char *z = use_color ? "\033[1;97m" : "";
    const char *r = use_color ? "\033[0m"    : "";

    fprintf(out, "%s       /        /        /%s\n", z, r);
    fprintf(out, " %s____%s//%s_  ____%s//%s_  ____%s//%s_%s     %s[ __%s %soptimizations%s %s__ ]%s\n",
            c, z, c, z, c, z, c, r, c, r, z, r, c, r);
    fprintf(out, "%s/ __%s/%s __|/ __%s/%s __|/ __%s/%s __|%s    %s[%s %sGCC:%s    %s-O3 LTO PTA%s %s]%s\n",
            c, z, c, z, c, z, c, r, c, r, c, r, z, r, c, r);
    fprintf(out, "%s| |%s/__/%s  | |%s/__/%s  | |%s/__/%s      %s[%s %sClang:%s  %sThinLTO lld%s %s]%s\n",
            c, z, c, z, c, z, r, c, r, c, r, z, r, c, r);
    fprintf(out, "%s| | %s//%s__ | | %s//%s__ | | %s//%s__%s     %s[%s  %sPGO%s %s/%s %sBOLT%s %s/%s %smusl%s  %s]%s\n",
            c, z, c, z, c, z, c, r, c, r, z, r, c, r, z, r, c, r, z, r, c, r);
    fprintf(out, "%s\\__%s//%s___|\\__%s//%s___|\\__%s//%s___|%s    %s[%s %sZero External Libs%s  %s]%s\n",
            c, z, c, z, c, z, c, r, c, r, z, r, c, r);
    fprintf(out, "%s  /        /        /%s\n", z, r);
    fprintf(out, "%s[%s %sccc_v1.0.0%s %s|%s %sClean C89 Compiler Collection%s %s|%s %sGPLv3%s %s]%s\n",
            c, r, z, r, c, r, z, r, c, r, z, r, c, r);
}

static void ccc_print_help(FILE *out) {
    int color = ccc_use_color(out);
    const char *c = color ? "\033[1;36m" : "";
    const char *w = color ? "\033[1;97m" : "";
    const char *r = color ? "\033[0m"    : "";

    ccc_print_banner(out, color);
    fprintf(out, "\n%sUsage:%s\n", w, r);
    fprintf(out, "  %sccc%s %s<frontend>%s %s[--parse|--lex|--emit-c|--eval <expr>] [--stats]%s %s<file>%s\n\n",
            c, r, w, r, c, r, w, r);
    fprintf(out, "%sFrontends:%s\n", w, r);
    fprintf(out, "  %sccc_c%s        %sClean ANSI C89/C frontend%s\n", c, r, w, r);
    fprintf(out, "  %sccc_cc%s       %sC++20 / C89 FFI frontend%s\n", c, r, w, r);
    fprintf(out, "  %sccc_java%s     %sJava AOT / GNU Java frontend (alias: ccc_gcj)%s\n", c, r, w, r);
    fprintf(out, "  %sccc_fortran%s  %sFortran 90+ scientific frontend%s\n", c, r, w, r);
    fprintf(out, "  %sccc_go%s       %sGo systems & concurrency frontend%s\n", c, r, w, r);
    fprintf(out, "  %sccc_rust%s     %sRust systems & C89 FFI frontend%s\n", c, r, w, r);
    fprintf(out, "  %sccc_zig%s      %sZig bare-metal C-interop frontend%s\n", c, r, w, r);
    fprintf(out, "  %sccc_ada%s      %sAda / GNAT high-reliability frontend%s\n", c, r, w, r);
    fprintf(out, "  %sccc_cobol%s    %sCOBOL divisions & procedures frontend%s\n", c, r, w, r);
    fprintf(out, "  %sccc_xs%s       %sPerl XS parser & perlz Tier 3 C89 binding generator%s\n\n", c, r, w, r);
    fprintf(out, "%sOptions:%s\n", w, r);
    fprintf(out, "  %s-v, --version%s  %sPrint CCC version banner%s\n", c, r, w, r);
    fprintf(out, "  %s-h, --help%s     %sShow this help message%s\n", c, r, w, r);
}

static const char *ccc_base_name(const char *path) {
    const char *slash;
    if (!path) {
        return "";
    }
    slash = strrchr(path, '/');
    return slash ? (slash + 1) : path;
}

int main(int argc, char **argv) {
    const char *prog = ccc_base_name((argc > 0 && argv[0]) ? argv[0] : "ccc");
    ccc_lang_t lang;

    if (ccc_parse_subcmd(prog, &lang)) {
        return ccc_cmd_main(lang, argc - 1, argv + 1);
    }

    if (argc >= 2 && ccc_parse_subcmd(argv[1], &lang)) {
        return ccc_cmd_main(lang, argc - 2, argv + 2);
    }

    if (argc >= 2 && (strcmp(argv[1], "-v") == 0 || strcmp(argv[1], "--version") == 0)) {
        ccc_print_banner(stdout, ccc_use_color(stdout));
        return 0;
    }

    ccc_print_help(stdout);
    return (argc >= 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) ? 0 : 1;
}
