/******************************************************************************
- Filename:    compiler_frontend.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: CCC (Clean C89 Compiler Collection) Layer 0 Multi-Language
               Frontend Driver ABI:
                 ccc_c       (Clean ANSI C89/C)
                 ccc_cc      (C++20 / C89 FFI)
                 ccc_java    (Java AOT / GNU Java resurrection; alias: ccc_gcj)
                 ccc_fortran (Fortran 90+ scientific computing)
                 ccc_go      (Go systems & concurrency)
                 ccc_rust    (Rust systems & extern "C" FFI)
                 ccc_zig     (Zig bare-metal C-interop)
                 ccc_ada     (Ada / GNAT high-reliability systems)
                 ccc_cobol   (COBOL divisions & procedures)
               Built directly on arch-utils utility_lexer, utility_expr,
               utility_slice, and utility_arena (Pure ANSI C89, GPLv3).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef CCC_FRONTEND_H
#define CCC_FRONTEND_H

#include "utility_portable.h"
#include "utility_defensive.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CCC_LANG_C89     = 0,
    CCC_LANG_CXX     = 1,
    CCC_LANG_JAVA    = 2,
    CCC_LANG_FORTRAN = 3,
    CCC_LANG_GO      = 4,
    CCC_LANG_RUST    = 5,
    CCC_LANG_ZIG     = 6,
    CCC_LANG_ADA     = 7,
    CCC_LANG_COBOL   = 8,
    CCC_LANG_XS      = 9
} ccc_lang_t;

/* Return canonical subcommand name ("ccc_c", "ccc_java", "ccc_fortran", ...). */
const char *ccc_lang_name(ccc_lang_t lang);

/*
 * Parse a subcommand token ("ccc_c", "ccc_cc", "ccc_java", "ccc_fortran",
 * "ccc_go", "ccc_rust", "ccc_zig", "ccc_ada", "ccc_cobol", or alias "ccc_gcj").
 * Returns 1 if recognized and writes *out_lang, else 0.
 */
int ccc_parse_subcmd(const char *tok, ccc_lang_t *out_lang);

/*
 * Execute a CCC frontend subcommand.
 * `argc` / `argv` are the arguments AFTER the subcommand name.
 * Returns process exit code (0 on success, non-zero on error).
 */
int ccc_cmd_main(ccc_lang_t lang, int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* CCC_FRONTEND_H */
