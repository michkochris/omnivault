/******************************************************************************
- Filename:    luaz_stack_interface.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Public Clean-Room Micro-Lua (luaz) Virtual-Stack C89 API &
               Versioned Module Descriptor Contract (Magic "LZGL" 0x4C5A474C).
               - Pure ANSI C89, zero external libs, zero hidden global state.
               - Zero setjmp/longjmp across any C/C++ boundary.
               - Binary-safe utility_slice_t & strict embedded-NUL rejection
                 for const char * extraction.
               - Compile-time LP64 ABI locked in omnivault_guard.h.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef LUAZ_STACK_INTERFACE_H
#define LUAZ_STACK_INTERFACE_H

#include "utility_portable.h"
#include "utility_slice.h"

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#define LUAZ_API __attribute__((visibility("default")))
#else
#define LUAZ_API
#endif

/* ============================================================================
 * Versioned Module Descriptor Magic & ABI Version
 * ============================================================================ */
#define LUAZ_ABI_MAGIC      ((utility_u32_t)0x4C5A474CUL) /* "LZGL" */
#define LUAZ_ABI_VERSION_1  ((utility_u32_t)1UL)

/* ============================================================================
 * Explicit Fixed-Width Status Codes (Zero setjmp/longjmp)
 * ============================================================================ */
typedef utility_i32_t luaz_status_t;

#define LUAZ_OK            ((utility_i32_t)0)
#define LUAZ_YIELD         ((utility_i32_t)1)
#define LUAZ_ERR_RUNTIME   ((utility_i32_t)-1)
#define LUAZ_ERR_SYNTAX    ((utility_i32_t)-2)
#define LUAZ_ERR_OOM       ((utility_i32_t)-3)
#define LUAZ_ERR_TYPE      ((utility_i32_t)-4)
#define LUAZ_ERR_ARITY     ((utility_i32_t)-5)
#define LUAZ_ERR_NUL_BYTE  ((utility_i32_t)-6)
#define LUAZ_ERR_OPAQUE    ((utility_i32_t)-7)
#define LUAZ_ERR_ABI       ((utility_i32_t)-8)
#define LUAZ_ERR_DLOPEN    ((utility_i32_t)-9)
#define LUAZ_ERR_STACK     ((utility_i32_t)-10)
#define LUAZ_ERR_DEPTH     ((utility_i32_t)-11)
#define LUAZ_ERR_STEPS     ((utility_i32_t)-12)
#define LUAZ_ERR_INVALID   ((utility_i32_t)-13)

/* ============================================================================
 * Public Value Type Tags
 * ============================================================================ */
typedef enum {
    LUAZ_TNONE   = -1,
    LUAZ_TNIL    = 0,
    LUAZ_TBOOL   = 1,
    LUAZ_TINT    = 2,
    LUAZ_TFLOAT  = 3,
    LUAZ_TSTRING = 4,
    LUAZ_TTABLE  = 5,
    LUAZ_TFUNC   = 6,
    LUAZ_TCFUNC  = 7,
    LUAZ_TOPAQUE = 8
} luaz_type_t;

/* ============================================================================
 * Opaque Two-Lifetime Handles (Zero Internal VM Exposure)
 *   - const luaz_prog_t : immutable compiled bytecode + constants + modules
 *   - luaz_state_t      : isolated thread-local stack + state-owned heap
 * ============================================================================ */
typedef struct luaz_prog_s  luaz_prog_t;
typedef struct luaz_state_s luaz_state_t;

typedef luaz_status_t (*luaz_cfunc_t)(luaz_state_t *L);
typedef luaz_status_t (*luaz_hook_fn_t)(luaz_state_t *L);

/* LP64 ABI-Locked C Function Entry (24 bytes on LP64, zero hidden pad) */
typedef struct luaz_fn_entry_s {
    const char    *name;
    luaz_cfunc_t   fn;
    utility_u32_t  min_args;
    utility_u32_t  max_args;
} luaz_fn_entry_t;

/* LP64 ABI-Locked Versioned Module Descriptor (56 bytes on LP64) */
typedef struct luaz_module_desc_s {
    utility_u32_t          abi_magic;
    utility_u32_t          abi_version;
    utility_u32_t          struct_size;
    utility_u32_t          reserved;
    const char            *module_name;
    const luaz_fn_entry_t *functions;
    utility_u32_t          function_count;
    utility_u32_t          flags;
    luaz_hook_fn_t         boot_fn;
    luaz_hook_fn_t         fini_fn;
} luaz_module_desc_t;

/* ============================================================================
 * Program Compilation & Isolated Thread-Local State Lifecycle
 * ============================================================================ */
LUAZ_API luaz_status_t luaz_prog_compile(
    const char *src,
    size_t src_len,
    const char *chunk_name,
    luaz_prog_t **out_prog,
    char *err_buf,
    size_t err_cap
);
LUAZ_API void luaz_prog_destroy(luaz_prog_t *prog);

LUAZ_API luaz_status_t luaz_prog_register_module(
    luaz_prog_t *prog,
    const luaz_module_desc_t *desc
);

LUAZ_API luaz_state_t *luaz_state_new(const luaz_prog_t *prog);
LUAZ_API void          luaz_state_destroy(luaz_state_t *L);

LUAZ_API luaz_status_t luaz_state_run(luaz_state_t *L);
LUAZ_API void          luaz_state_set_output_buf(
    luaz_state_t *L,
    char *buf,
    size_t cap,
    size_t *out_len
);
LUAZ_API void          luaz_state_set_error(luaz_state_t *L, const char *msg);
LUAZ_API const char   *luaz_state_get_error(const luaz_state_t *L);

/* ============================================================================
 * Explicit Virtual-Stack C89 API (Every Call Takes luaz_state_t *L)
 * ============================================================================ */
LUAZ_API int           luaz_gettop(const luaz_state_t *L);
LUAZ_API luaz_status_t luaz_settop(luaz_state_t *L, int idx);
LUAZ_API luaz_type_t   luaz_type(const luaz_state_t *L, int idx);

LUAZ_API luaz_status_t luaz_push_nil(luaz_state_t *L);
LUAZ_API luaz_status_t luaz_push_bool(luaz_state_t *L, int b);
LUAZ_API luaz_status_t luaz_push_i64(luaz_state_t *L, utility_i64_t v);
LUAZ_API luaz_status_t luaz_push_f64(luaz_state_t *L, double v);
LUAZ_API luaz_status_t luaz_push_slice(luaz_state_t *L, utility_slice_t s);
LUAZ_API luaz_status_t luaz_push_cstr(luaz_state_t *L, const char *s);
LUAZ_API luaz_status_t luaz_push_opaque(luaz_state_t *L, utility_u64_t tag, void *ptr);
LUAZ_API luaz_status_t luaz_push_cfunc(luaz_state_t *L, luaz_cfunc_t fn);

LUAZ_API luaz_status_t luaz_to_bool(const luaz_state_t *L, int idx, int *out);
LUAZ_API luaz_status_t luaz_to_i64(const luaz_state_t *L, int idx, utility_i64_t *out);
LUAZ_API luaz_status_t luaz_to_f64(const luaz_state_t *L, int idx, double *out);
LUAZ_API luaz_status_t luaz_to_slice(const luaz_state_t *L, int idx, utility_slice_t *out);
LUAZ_API luaz_status_t luaz_to_cstr(luaz_state_t *L, int idx, const char **out);
LUAZ_API luaz_status_t luaz_to_opaque(
    const luaz_state_t *L,
    int idx,
    utility_u64_t expected_tag,
    void **out
);

LUAZ_API luaz_status_t luaz_new_table(luaz_state_t *L);
LUAZ_API luaz_status_t luaz_table_get(luaz_state_t *L, int tbl_idx, const char *key);
LUAZ_API luaz_status_t luaz_table_set(luaz_state_t *L, int tbl_idx, const char *key);
LUAZ_API luaz_status_t luaz_set_global(luaz_state_t *L, const char *name);
LUAZ_API luaz_status_t luaz_get_global(luaz_state_t *L, const char *name);

LUAZ_API luaz_status_t luaz_pcall(luaz_state_t *L, int nargs, int nresults);

/* ============================================================================
 * Descriptor Validation & Module Registration (Static Stage-1.5 & Dynamic Stage-2)
 * ============================================================================ */
LUAZ_API luaz_status_t luaz_validate_module_desc(const luaz_module_desc_t *desc);
LUAZ_API luaz_status_t luaz_register_module(
    luaz_state_t *L,
    const luaz_module_desc_t *desc
);

/* ============================================================================
 * Phase 4 Sandbox & Module Loader Configuration (Zero getenv() inside libluaz)
 * ============================================================================ */
typedef const char *(*luaz_env_getter_fn_t)(const char *name);
typedef luaz_status_t (*luaz_c_mod_loader_fn_t)(luaz_state_t *L, const char *so_path, const char *mod_name);

LUAZ_API luaz_status_t luaz_state_add_search_path(luaz_state_t *L, const char *dir);
LUAZ_API void          luaz_state_set_io_policy(luaz_state_t *L, int allow_io);
LUAZ_API void          luaz_state_set_env_provider(luaz_state_t *L, luaz_env_getter_fn_t fn);
LUAZ_API void          luaz_state_set_c_loader(luaz_state_t *L, luaz_c_mod_loader_fn_t fn);

#ifdef __cplusplus
}
#endif

#endif /* LUAZ_STACK_INTERFACE_H */
