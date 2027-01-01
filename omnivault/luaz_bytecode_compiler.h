/******************************************************************************
- Filename:    luaz_bytecode_compiler.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Clean-Room Lua Recursive-Descent + Pratt Bytecode Compiler for
               `luaz` -> Immutable Register Bytecode (`luaz_prog_t`).
               Pure ANSI C89, zero <ctype.h>, zero external libs.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef LUAZ_BYTECODE_COMPILER_H
#define LUAZ_BYTECODE_COMPILER_H

#include "luaz_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

luaz_status_t luaz_compile_chunk(
    const char *src,
    size_t src_len,
    const char *chunk_name,
    luaz_proto_t **out_root,
    char *err_buf,
    size_t err_cap
);

#ifdef __cplusplus
}
#endif

#endif /* LUAZ_BYTECODE_COMPILER_H */
