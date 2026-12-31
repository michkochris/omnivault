/******************************************************************************
- Filename:    compiler_ccc_xs.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: CCC Clean-Room `.xs` Frontend & `perlz_api_abi.h` Tier 3 ANSI C89
               Binding Generator (xsubpp replacement).
               First real compiler consumer of Layer 0 Gen 2b:
                 utility_intern, utility_symtab, utility_diag, utility_scan.
               Pure ANSI C89, zero external libs, zero libperlz coupling.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef CCC_XS_H
#define CCC_XS_H

#include "utility_portable.h"
#include "utility_defensive.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * CLI entrypoint for `ccc_xs` (`--lex`, `--parse`, `--emit-c [-o out.c]`).
 * `argc` / `argv` are the arguments AFTER `ccc_xs`.
 * Returns 0 on success, non-zero on compile/validation/IO error.
 */
int ccc_xs_cmd_main(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* CCC_XS_H */
