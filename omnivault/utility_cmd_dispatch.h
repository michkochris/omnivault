/******************************************************************************
- Filename:    utility_cmd_dispatch.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Tcl-Style In-Process Command Glue Engine:
               - Interned O(1) C89 command dispatch table (`utility_cmd_fn_t`)
               - 12-rule script runner: newline/semicolon split, whitespace
                 word split, `{...}` verbatim quoting, `"..."` with `$var` and
                 `[nested cmd]` substitution, `#` comments, `set`, `if`,
                 `while`, `proc`, `return`, hard recursion depth cap (64).
               - Zero fork(), zero -pthread, zero libdl, pure ANSI C89.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_CMD_DISPATCH_H
#define ARCH_UTILS_UTILITY_CMD_DISPATCH_H

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_slice.h"
#include "utility_arena.h"
#include "utility_interner.h"
#include "utility_symbol_table.h"
#include "utility_glue_interface.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UTILITY_CMD_MAX_DEPTH    64U
#define UTILITY_CMD_MAX_CMDS     128U
#define UTILITY_CMD_MAX_PROCS    64U
#define UTILITY_CMD_MAX_VARS     256U
#define UTILITY_CMD_MAX_ARGS     64U

#define UTILITY_CMD_RET_OK       0
#define UTILITY_CMD_RET_RETURN   1
#define UTILITY_CMD_RET_ERR      (-1)

typedef struct utility_cmd_entry_s {
    utility_cmd_fn_t fn;
    void            *ctx;
} utility_cmd_entry_t;

typedef struct utility_cmd_var_s {
    char            name[64];
    char           *val;
    size_t          len;
    utility_u32_t   scope_depth;
} utility_cmd_var_t;

typedef struct utility_cmd_proc_s {
    char            name[64];
    char            params[16][64];
    utility_u32_t   param_count;
    char           *body;
    size_t          body_len;
} utility_cmd_proc_t;

typedef struct utility_cmd_interp_s {
    utility_arena_t       arena;
    utility_intern_t      intern;
    utility_symtab_t      cmd_symtab;
    utility_cmd_entry_t   cmds[UTILITY_CMD_MAX_CMDS];
    utility_u32_t         cmd_count;
    utility_cmd_proc_t    procs[UTILITY_CMD_MAX_PROCS];
    utility_u32_t         proc_count;
    utility_cmd_var_t     vars[UTILITY_CMD_MAX_VARS];
    utility_u32_t         var_count;
    utility_u32_t         depth;
    utility_u32_t         max_depth;
    int                   returning;
    char                  err_msg[256];
} utility_cmd_interp_t;

utility_error_t utility_cmd_interp_init(utility_cmd_interp_t *it);
void            utility_cmd_interp_destroy(utility_cmd_interp_t *it);

utility_error_t utility_cmd_register(
    utility_cmd_interp_t *it,
    const char *name,
    utility_cmd_fn_t fn,
    void *ctx
);

utility_error_t utility_cmd_set_var(
    utility_cmd_interp_t *it,
    const char *name,
    utility_slice_t val
);

int utility_cmd_get_var(
    const utility_cmd_interp_t *it,
    const char *name,
    utility_slice_t *out_val
);

utility_error_t utility_cmd_eval(
    utility_cmd_interp_t *it,
    const char *script,
    size_t script_len,
    utility_arena_t *out_arena,
    utility_slice_t *out_result
);

const char *utility_cmd_last_error(const utility_cmd_interp_t *it);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_CMD_DISPATCH_H */
