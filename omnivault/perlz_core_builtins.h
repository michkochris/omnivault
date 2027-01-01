/******************************************************************************
- Filename:    perlz_core_builtins.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Stage-1 Full miniperl Built-in Function Library (Strings, Math,
               sprintf, pack/unpack, Arrays, POSIX Filesystem, File Tests,
               Introspection). Pure ANSI C89, zero <ctype.h>, zero external libs.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef PERLZ_CORE_BUILTINS_H
#define PERLZ_CORE_BUILTINS_H

#include "perlz_internal.h"

typedef enum {
    PZ_BI_NONE = 0,
    PZ_BI_SUBSTR,
    PZ_BI_INDEX,
    PZ_BI_RINDEX,
    PZ_BI_LC,
    PZ_BI_UC,
    PZ_BI_LCFIRST,
    PZ_BI_UCFIRST,
    PZ_BI_CHOP_VAL,
    PZ_BI_CHR,
    PZ_BI_ORD,
    PZ_BI_HEX,
    PZ_BI_OCT,
    PZ_BI_INT,
    PZ_BI_ABS,
    PZ_BI_SPRINTF,
    PZ_BI_PACK,
    PZ_BI_UNPACK,
    PZ_BI_QUOTEMETA,
    PZ_BI_REVERSE,
    PZ_BI_SCALAR,
    PZ_BI_REF,
    PZ_BI_CALLER,
    PZ_BI_WARN,
    PZ_BI_BINMODE,
    PZ_BI_READ,
    PZ_BI_SEEK,
    PZ_BI_TELL,
    PZ_BI_EOF,
    PZ_BI_OPENDIR,
    PZ_BI_READDIR,
    PZ_BI_CLOSEDIR,
    PZ_BI_STAT,
    PZ_BI_LSTAT,
    PZ_BI_FT_EXISTS,
    PZ_BI_FT_FILE,
    PZ_BI_FT_DIR,
    PZ_BI_FT_READABLE,
    PZ_BI_FT_WRITABLE,
    PZ_BI_FT_EXEC,
    PZ_BI_FT_SIZE,
    PZ_BI_FT_ZERO,
    PZ_BI_FT_SYMLINK,
    PZ_BI_MKDIR,
    PZ_BI_RMDIR,
    PZ_BI_UNLINK,
    PZ_BI_RENAME,
    PZ_BI_CHDIR,
    PZ_BI_GETCWD,
    PZ_BI_SPLICE_VAL,
    PZ_BI_ENV_GET
} perlz_builtin_id_t;

/* Invoke a Stage-1 built-in function on thread-local VM context */
int perlz_builtin_invoke(
    perlz_thr_t *thr,
    perlz_builtin_id_t id,
    const perlz_val_t *args,
    utility_u32_t argc,
    perlz_val_t *out_ret
);

/* Close all open thread-local DIR* handles on teardown */
void perlz_dir_close_all(perlz_thr_t *thr);

#endif /* PERLZ_CORE_BUILTINS_H */
