/******************************************************************************
- Filename:    perlz_api_abi.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Public Opaque C89 / C++20 FFI ABI for perlz (Clean-Room,
               Multi-Threaded Micro-Perl Runtime on Layer 0 arch-utils).
               - Zero internal VM struct exposure (opaque handles only).
               - Versioned, self-sized perlz_cfg_t (abi_version + struct_size).
               - 3-Tier Usability Ladder:
                   Tier 1: One-shot eval (perlz_eval_cstr / perlz_eval_buf)
                   Tier 2: Compile once (immutable), run lock-free on N threads
                   Tier 3: Host C/C++ callbacks with typed slot getters/setters
               - Ownership Contract:
                   * Borrowed string views from perlz_call_arg_str() are valid
                     only for the duration of the host callback.
                   * Host strings passed into perlz are copied if retained.
                   * Heap buffers returned out MUST be freed with perlz_free().
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef PERLZ_API_H
#define PERLZ_API_H

#include <stddef.h>
#include <stdio.h>
#include "utility_portable.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Public symbol export macro (compile library with -fvisibility=hidden) */
#if defined(__GNUC__) || defined(__clang__)
#  define PERLZ_API __attribute__((visibility("default")))
#else
#  define PERLZ_API
#endif

/* ABI version stamped by perlz_cfg_init() and validated on every entry point */
#define PERLZ_ABI_VERSION ((utility_u32_t)2U)

/* Fixed-width ABI status codes (no enum fields, no exceptions, no longjmp) */
#define PERLZ_OK          ((utility_i32_t)0)
#define PERLZ_ERR_INVALID ((utility_i32_t)-1)
#define PERLZ_ERR_ABI     ((utility_i32_t)-2)
#define PERLZ_ERR_OOM     ((utility_i32_t)-3)
#define PERLZ_ERR_COMPILE ((utility_i32_t)-4)
#define PERLZ_ERR_RUNTIME ((utility_i32_t)-5)
#define PERLZ_ERR_LIMIT   ((utility_i32_t)-6)
#define PERLZ_ERR_TYPE    ((utility_i32_t)-7)
#define PERLZ_ERR_RANGE   ((utility_i32_t)-8)
#define PERLZ_ERR_PERM    ((utility_i32_t)-9)

/* Sandbox capability flags for perlz_cfg_t.flags (all OFF by default) */
#define PERLZ_CFG_FLAG_ALLOW_IO  ((utility_u32_t)(1U << 0))
#define PERLZ_CFG_FLAG_ALLOW_NET ((utility_u32_t)(1U << 1))

/* Default hard safety ceilings */
#define PERLZ_DEFAULT_MAX_STEPS      ((utility_u64_t)10000000UL)
#define PERLZ_DEFAULT_MAX_THR_MEM    ((utility_u64_t)(16UL * 1024UL * 1024UL))
#define PERLZ_DEFAULT_MAX_CALL_DEPTH ((utility_u32_t)64U)

/* Opaque handles (callers can never sizeof() or dereference fields) */
typedef struct perlz_prog perlz_prog_t;
typedef struct perlz_call perlz_call_t;

/* "Good Guest" host callbacks (userdata is always passed as first argument) */
typedef void (*perlz_write_fn)(void *userdata, const char *data, size_t len);
typedef void (*perlz_error_fn)(void *userdata, const char *msg, size_t len);
typedef utility_i32_t (*perlz_host_fn)(perlz_call_t *call, void *userdata);

/* Versioned, self-sized runtime configuration (copied internally on entry) */
typedef struct {
    utility_u32_t       abi_version;    /* Must equal PERLZ_ABI_VERSION */
    utility_u32_t       struct_size;    /* Must equal (utility_u32_t)sizeof(perlz_cfg_t) */
    utility_u64_t       max_steps;
    utility_u64_t       max_thr_mem;
    utility_u32_t       max_call_depth;
    utility_u32_t       flags;
    perlz_write_fn      write_fn;       /* Optional output sink (NULL = stdout/buffer) */
    perlz_error_fn      error_fn;       /* Optional error sink (NULL = none) */
    void               *userdata;       /* Passed to write_fn and error_fn */
    const char *const  *inc_dirs;       /* Optional .pm module search dirs (gated by ALLOW_IO) */
    utility_u32_t       inc_dir_count;  /* Number of entries in inc_dirs (capped at 16) */
    utility_u32_t       reserved_pad;   /* Zero padding for LP64 8-byte alignment */
} perlz_cfg_t;

/* Caller-owned execution/compile diagnostic result (no dangling pointers) */
typedef struct {
    utility_i32_t status_code;     /* PERLZ_OK or PERLZ_ERR_* */
    utility_i32_t exit_code;       /* Script exit status (0 on clean completion) */
    utility_u64_t steps_executed;
    utility_u64_t peak_mem_bytes;
    utility_u32_t err_line;
    utility_u32_t err_col;
    char          err_msg[128];    /* NUL-terminated diagnostic text */
} perlz_result_t;

/* Populate cfg with PERLZ_ABI_VERSION, sizeof(perlz_cfg_t), and safe defaults */
PERLZ_API void perlz_cfg_init(perlz_cfg_t *cfg);

/* Free any heap buffer allocated by perlz (e.g. perlz_run_to_buffer); NULL-safe */
PERLZ_API void perlz_free(void *ptr);

/* ============================================================================
 * TIER 1: One-Shot Eval (Compile + Run + Destroy in One Call)
 * ============================================================================ */
PERLZ_API utility_i32_t perlz_eval_buf(
    const perlz_cfg_t *cfg,        /* NULL = safe defaults */
    const char *src,
    size_t src_len,
    perlz_result_t *out_res        /* Optional (may be NULL) */
);

PERLZ_API utility_i32_t perlz_eval_cstr(
    const perlz_cfg_t *cfg,        /* NULL = safe defaults */
    const char *src,
    perlz_result_t *out_res        /* Optional (may be NULL) */
);

/* ============================================================================
 * TIER 2: Compile Once (Immutable), Run Lock-Free on N OS Threads
 * ============================================================================ */
PERLZ_API utility_i32_t perlz_compile(
    const perlz_cfg_t *cfg,        /* Optional (NULL = defaults) */
    const char *src,
    size_t src_len,
    perlz_prog_t **out_prog,
    perlz_result_t *out_res        /* Optional compile diagnostics */
);

/* Destroy a compiled program (NULL-safe; call only after all runs finish) */
PERLZ_API void perlz_prog_destroy(perlz_prog_t *prog);

/* Execute immutable prog using run_cfg->write_fn (or stdout if write_fn==NULL) */
PERLZ_API utility_i32_t perlz_run(
    const perlz_prog_t *prog,      /* const: lock-free across OS threads */
    const perlz_cfg_t *run_cfg,    /* Optional (NULL = defaults) */
    perlz_result_t *out_res        /* Optional */
);

/* Convenience: capture output into a NUL-terminated buffer (free with perlz_free) */
PERLZ_API utility_i32_t perlz_run_to_buffer(
    const perlz_prog_t *prog,
    const perlz_cfg_t *cfg,
    char **out_buf,
    size_t *out_len,
    FILE *err_fp,
    perlz_result_t *out_res
);

/* Convenience: stream output directly to a FILE * */
PERLZ_API utility_i32_t perlz_run_to_file(
    const perlz_prog_t *prog,
    const perlz_cfg_t *cfg,
    FILE *out_fp,
    FILE *err_fp,
    perlz_result_t *out_res
);

/* Convenience: run with an explicit input stream (for -n/-p multi-file streaming) */
PERLZ_API utility_i32_t perlz_run_with_stdin(
    const perlz_prog_t *prog,
    const perlz_cfg_t *cfg,
    FILE *in_fp,
    FILE *out_fp,
    FILE *err_fp,
    perlz_result_t *out_res
);

/* ============================================================================
 * TIER 3: Host C/C++ Functions & Opaque Call-Frame Slot Accessors
 * ============================================================================ */

/* Register a host callback on mutable prog BEFORE sharing across OS threads */
PERLZ_API utility_i32_t perlz_prog_register_fn(
    perlz_prog_t *prog,
    const char *name,
    perlz_host_fn fn,
    void *userdata
);

/* Typed argument getters inside perlz_host_fn (zero stack math) */
PERLZ_API utility_u32_t perlz_call_argc(const perlz_call_t *call);
PERLZ_API utility_i32_t perlz_call_arg_i64(const perlz_call_t *call, utility_u32_t idx, utility_i64_t *out);
PERLZ_API utility_i32_t perlz_call_arg_f64(const perlz_call_t *call, utility_u32_t idx, double *out);
PERLZ_API utility_i32_t perlz_call_arg_str(const perlz_call_t *call, utility_u32_t idx,
                                           const char **out_ptr, size_t *out_len);

/* Typed return setters inside perlz_host_fn */
PERLZ_API utility_i32_t perlz_call_ret_undef(perlz_call_t *call);
PERLZ_API utility_i32_t perlz_call_ret_bool(perlz_call_t *call, int v);
PERLZ_API utility_i32_t perlz_call_ret_i64(perlz_call_t *call, utility_i64_t v);
PERLZ_API utility_i32_t perlz_call_ret_f64(perlz_call_t *call, double v);
PERLZ_API utility_i32_t perlz_call_ret_str(perlz_call_t *call, const char *s, size_t len);
PERLZ_API utility_i32_t perlz_call_ret_cstr(perlz_call_t *call, const char *s);

/* Standalone CLI entrypoint */
PERLZ_API int perlz_main(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* PERLZ_API_H */
