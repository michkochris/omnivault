/******************************************************************************
- Filename:    ccc_main.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Standalone multi-call CCC (Clean C89 Compiler Collection)
               entrypoint supporting ccc_c, ccc_cc, ccc_java, ccc_fortran,
               ccc_go, ccc_rust, ccc_zig, ccc_ada, and ccc_cobol.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <string.h>

#include "compiler_frontend.h"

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

    printf("ccc: Clean C89 Compiler Collection (GPLv3 Platinum Shield)\n");
    printf("Built on Layer 0 arch-utils (utility_lexer, utility_expr, utility_arena, utility_slice)\n\n");
    printf("Usage:\n");
    printf("  ccc <frontend> [--parse|--lex|--eval <expr>] [--stats] <file>\n\n");
    printf("Frontends:\n");
    printf("  ccc_c        Clean ANSI C89/C frontend\n");
    printf("  ccc_cc       C++20 / C89 FFI frontend\n");
    printf("  ccc_java     Java AOT / GNU Java frontend (alias: ccc_gcj)\n");
    printf("  ccc_fortran  Fortran 90+ scientific frontend\n");
    printf("  ccc_go       Go systems & concurrency frontend\n");
    printf("  ccc_rust     Rust systems & C89 FFI frontend\n");
    printf("  ccc_zig      Zig bare-metal C-interop frontend\n");
    printf("  ccc_ada      Ada / GNAT high-reliability frontend\n");
    printf("  ccc_cobol    COBOL divisions & procedures frontend\n");
    return (argc >= 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) ? 0 : 1;
}
