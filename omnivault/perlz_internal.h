/******************************************************************************
- Filename:    perlz_internal.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Private VM Internals for perlz (NEVER exposed in perlz_api_abi.h).
               Phase 1+2: Flat tagged perlz_val_t, value-owned @arr & %hash
               (with TOMBSTONE open-addressing), immutable shared perlz_prog_t
               (including pre-compiled Layer 0 Pike VM utility_regex_t table),
               and isolated thread-local perlz_thr_t with $0..$15 subject
               pinning and iterative call frames.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef PERLZ_INTERNAL_H
#define PERLZ_INTERNAL_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <dirent.h>

#include "perlz_api_abi.h"
#include "perlz_xs_interface.h"
#include "perlz_xs_registry.h"
#include "utility_slice.h"
#include "utility_arena.h"
#include "utility_lexer.h"
#include "utility_expression.h"
#include "utility_regex.h"

/* --- Value Tags (Never Mutated on Read!) --- */
typedef enum {
    PERLZ_VAL_UNDEF   = 0,
    PERLZ_VAL_BOOL    = 1,
    PERLZ_VAL_INT     = 2,
    PERLZ_VAL_FLOAT   = 3,
    PERLZ_VAL_STR     = 4,
    PERLZ_VAL_ARR     = 5,
    PERLZ_VAL_HASH    = 6,
    PERLZ_VAL_CHAN    = 7,
    PERLZ_VAL_FH      = 8,  /* Strictly thread-local FILE* handle (blocked from channels) */
    PERLZ_VAL_UINT    = 9,  /* Unsigned 64-bit integer */
    PERLZ_VAL_OPAQUE  = 10, /* Type-tagged opaque XS pointer { tag, ptr } */
    PERLZ_VAL_CLOSURE = 11, /* Anonymous sub / closure handle */
    PERLZ_VAL_DIR     = 12  /* Strictly thread-local DIR* handle */
} perlz_val_tag_t;

#define PERLZ_VFLAG_NONE     ((utility_u32_t)0U)
#define PERLZ_VFLAG_BORROWED ((utility_u32_t)(1U << 0)) /* points into const prog */
#define PERLZ_VFLAG_OWNED    ((utility_u32_t)(1U << 1)) /* heap-owned by perlz_thr_t */

#define PERLZ_MAX_THREADS    64U
#define PERLZ_CHAN_MAX_CAP   65536U
#define PERLZ_CHAN_MAX_DEPTH 16U
#define PERLZ_MAX_OPEN_FILES 16U
#define PERLZ_MAX_OPEN_DIRS  16U
#define PERLZ_MAX_TRY_DEPTH  32U
#define PERLZ_MAX_LOCAL_SAVES 64U

typedef struct perlz_arr     perlz_arr_t;
typedef struct perlz_hash    perlz_hash_t;
typedef struct perlz_chan    perlz_chan_t;
typedef struct perlz_closure perlz_closure_t;
typedef struct perlz_run_ctx perlz_run_ctx_t;

/* Private flat tagged value (24 bytes on LP64, 16 bytes on ILP32) */
typedef struct {
    utility_u32_t tag;
    utility_u32_t flags;
    union {
        utility_i64_t   i;
        utility_u64_t   u64;
        double          f;
        utility_slice_t s;
        perlz_arr_t    *arr;
        perlz_hash_t   *hash;
        perlz_chan_t   *chan;
        perlz_closure_t *closure;
        struct {
            utility_u64_t type_tag;
            void         *ptr;
        } opaque;
    } u;
} perlz_val_t;

struct perlz_closure {
    utility_u32_t sub_idx;
    utility_u32_t cap_count;
    utility_u32_t refcount;
    perlz_val_t  *caps;
};

/* Value-owned dynamic array (@arr) */
struct perlz_arr {
    perlz_val_t  *items;
    utility_u32_t len;
    utility_u32_t cap;
};

/* Open-addressed hash (%hash) with explicit TOMBSTONE slots */
typedef enum {
    PZ_HSLOT_EMPTY     = 0,
    PZ_HSLOT_USED      = 1,
    PZ_HSLOT_TOMBSTONE = 2
} perlz_hslot_state_t;

typedef struct {
    utility_u32_t state;
    utility_u32_t hash;
    char         *key;
    size_t        key_len;
    perlz_val_t   val;
} perlz_hslot_t;

struct perlz_hash {
    perlz_hslot_t *slots;
    utility_u32_t  cap;
    utility_u32_t  used;
    utility_u32_t  tombstones;
    utility_u32_t  class_id; /* 0 = plain hash; 1..N = blessed class ID */
};

/* --- Flat Bytecode Opcodes --- */
typedef enum {
    PERLZ_OP_HALT = 0,
    PERLZ_OP_PUSH_UNDEF,
    PERLZ_OP_PUSH_BOOL,
    PERLZ_OP_PUSH_INT,
    PERLZ_OP_PUSH_FLOAT,
    PERLZ_OP_PUSH_STR,
    PERLZ_OP_POP,
    PERLZ_OP_DUP,
    PERLZ_OP_LOAD_LOCAL,
    PERLZ_OP_STORE_LOCAL,
    PERLZ_OP_ADD,
    PERLZ_OP_SUB,
    PERLZ_OP_MUL,
    PERLZ_OP_DIV,
    PERLZ_OP_MOD,
    PERLZ_OP_POW,
    PERLZ_OP_RANGE,
    PERLZ_OP_NEG,
    PERLZ_OP_NOT,
    PERLZ_OP_EQ_NUM,
    PERLZ_OP_NE_NUM,
    PERLZ_OP_LT_NUM,
    PERLZ_OP_LE_NUM,
    PERLZ_OP_GT_NUM,
    PERLZ_OP_GE_NUM,
    PERLZ_OP_STR_CAT,
    PERLZ_OP_EQ_STR,
    PERLZ_OP_NE_STR,
    PERLZ_OP_LT_STR,
    PERLZ_OP_GT_STR,
    PERLZ_OP_STR_LEN,
    PERLZ_OP_JMP,
    PERLZ_OP_JMP_FALSE,
    PERLZ_OP_JMP_TRUE,
    PERLZ_OP_CALL,
    PERLZ_OP_RET,
    PERLZ_OP_PRINT,
    PERLZ_OP_SAY,
    /* Phase 2: Containers (@arr, %hash) */
    PERLZ_OP_ARR_NEW,        /* arg: initial element count popped from stack */
    PERLZ_OP_ARR_LEN,        /* arg: local slot -> pushes int len */
    PERLZ_OP_ARR_GET,        /* arg: local slot; pops index -> pushes val */
    PERLZ_OP_ARR_SET,        /* arg: local slot; pops val, index */
    PERLZ_OP_ARR_PUSH,       /* arg: local slot; pops val */
    PERLZ_OP_ARR_POP,        /* arg: local slot -> pushes popped val */
    PERLZ_OP_ARR_SORT,       /* pops arr val -> pushes sorted arr val */
    PERLZ_OP_ARR_SPLICE,     /* arg: local slot (next word: repl_cnt); pops repls, len, off -> pushes removed arr */
    PERLZ_OP_STR_JOIN,       /* pops arr, sep -> pushes joined string */
    PERLZ_OP_STR_SPLIT,      /* pops str, sep -> pushes arr */
    PERLZ_OP_HASH_NEW,       /* arg: pair count (2*arg values popped) */
    PERLZ_OP_HASH_GET,       /* arg: local slot; pops key -> pushes val */
    PERLZ_OP_HASH_SET,       /* arg: local slot; pops val, key */
    PERLZ_OP_HASH_EXISTS,    /* arg: local slot; pops key -> pushes bool */
    PERLZ_OP_HASH_DELETE,    /* arg: local slot; pops key -> pushes old val */
    PERLZ_OP_HASH_KEYS,      /* arg: local slot -> pushes arr of keys */
    PERLZ_OP_HASH_VALUES,    /* arg: local slot -> pushes arr of values */
    /* Phase 2: Layer 0 Pike VM Regex (=~, !~, m//, s///, $0..$15) */
    PERLZ_OP_REGEX_MATCH,    /* arg: regex_idx; pops subject -> pushes bool */
    PERLZ_OP_REGEX_SUBST,    /* arg: local slot (followed by regex_idx word) -> pushes int count */
    PERLZ_OP_LOAD_CAPTURE,   /* arg: group 0..15 -> pushes pinned capture string or undef */
    /* Phase 3: OS Threads, Bounded Channels & defined() */
    PERLZ_OP_IS_DEFINED,     /* pops val -> pushes bool (tag != PERLZ_VAL_UNDEF) */
    PERLZ_OP_CHAN_NEW,       /* pops cap int -> pushes PERLZ_VAL_CHAN */
    PERLZ_OP_CHAN_SEND,      /* pops val, ch -> pushes bool (1=sent, 0=closed/aborted) */
    PERLZ_OP_CHAN_RECV,      /* pops ch -> pushes val (or undef when closed & drained) */
    PERLZ_OP_CHAN_CLOSE,     /* pops ch -> closes & broadcasts */
    PERLZ_OP_SPAWN,          /* arg: sub_idx (followed by argc word); pops argc args */
    PERLZ_OP_JOIN_ALL,       /* waits for all spawned workers in run_ctx */
    /* Tier 3 ABI: Host C/C++ Callback Invocation */
    PERLZ_OP_CALL_HOST,      /* arg: host_idx (followed by argc word); pops argc args */
    /* Phase 4a: Bounded Binary-Safe Thread-Local File/Stdin I/O & chomp */
    PERLZ_OP_FILE_OPEN,      /* pops path, mode -> pushes PERLZ_VAL_FH (requires ALLOW_IO) */
    PERLZ_OP_FILE_CLOSE,     /* pops fh -> closes & pushes bool */
    PERLZ_OP_FILE_READLINE,  /* arg: 0=pop fh, 1=read from thr->in_fp -> pushes str or undef */
    PERLZ_OP_FILE_WRITE,     /* pops data, fh -> writes exact len bytes & pushes bool */
    PERLZ_OP_CHOMP,          /* arg: local slot -> trims trailing \r?\n, pushes 0/1 */
    /* Phase 4b: Layer 0 Systems Intrinsics (gzip/xz/zstd, sha256, diff, http_get) */
    PERLZ_OP_SYS_SHA256,     /* pops blob -> pushes 64-char lowercase hex */
    PERLZ_OP_SYS_GZIP_ENC,   /* pops blob -> pushes gzip binary slice */
    PERLZ_OP_SYS_GZIP_DEC,   /* pops gzip blob -> pushes decompressed slice */
    PERLZ_OP_SYS_XZ_ENC,     /* pops blob -> pushes xz binary slice */
    PERLZ_OP_SYS_XZ_DEC,     /* pops xz blob -> pushes decompressed slice */
    PERLZ_OP_SYS_ZSTD_ENC,   /* pops blob -> pushes zstd binary slice */
    PERLZ_OP_SYS_ZSTD_DEC,   /* pops zstd blob -> pushes decompressed slice */
    PERLZ_OP_SYS_DIFF,       /* pops new_str, old_str -> pushes unified diff */
    PERLZ_OP_SYS_HTTP_GET,   /* pops url -> pushes HTTP/HTTPS body (requires ALLOW_NET) */
    /* Phase 4c: Modules, Thread-Local `our`, & O(1) Blessed Object Dispatch */
    PERLZ_OP_LOAD_OUR,       /* arg: our_slot -> pushes thr->ours[slot] */
    PERLZ_OP_STORE_OUR,      /* arg: our_slot; pops val -> stores into thr->ours[slot] */
    PERLZ_OP_BLESS,          /* pops class_name_str, hash -> sets class_id, pushes blessed hash */
    PERLZ_OP_CALL_METHOD,    /* arg: method_sym_id (followed by argc word); pops args + obj */
    PERLZ_OP_HASH_GET_TOP,   /* pops key, hash_val -> pushes hash[key] (for $self->{k}) */
    /* Stage-1 Full miniperl + Tier 3 XS Runtime Opcodes */
    PERLZ_OP_BUILTIN,        /* arg: (builtin_id << 8) | argc */
    PERLZ_OP_TRY_BEGIN,      /* arg: catch_pc (pushes zero-longjmp eval handler) */
    PERLZ_OP_TRY_END,        /* pops eval handler cleanly and clears $@ */
    PERLZ_OP_DIE,            /* pops msg -> unwinds to try handler or faults */
    PERLZ_OP_LOAD_EVAL_ERR,  /* pushes thread-local $@ */
    PERLZ_OP_EVAL_STR,       /* pops code string -> compiles + runs, traps into $@ */
    PERLZ_OP_LOCAL_OUR_SAVE, /* arg: our_slot -> pushes old value onto local_stack */
    PERLZ_OP_LOCAL_OUR_POP,  /* restores top saved our_slot from local_stack */
    PERLZ_OP_SUPER_CALL,     /* arg: method_sym_id; next: argc, next: cur_class_id */
    PERLZ_OP_ARR_GET_TOP,    /* pops idx, arr -> pushes arr[idx] */
    PERLZ_OP_ARR_SHIFT,      /* arg: local slot -> pops front element */
    PERLZ_OP_ARR_UNSHIFT,    /* arg: local slot; pops val -> prepends element */
    PERLZ_OP_MAKE_CLOSURE,   /* arg: sub_idx; next: cap_count; pops caps -> closure */
    PERLZ_OP_CALL_CLOSURE,   /* arg: argc; pops args + closure */
    PERLZ_OP_HASH_SET_PATH,  /* arg: local slot; next: depth; auto-vivifies $h->{k1}{k2}=v */
    PERLZ_OP_LE_STR,
    PERLZ_OP_GE_STR,
    PERLZ_OP_CMP_NUM,
    PERLZ_OP_CMP_STR,
    PERLZ_OP_STR_REP,
    PERLZ_OP_BIT_AND,
    PERLZ_OP_BIT_OR,
    PERLZ_OP_BIT_XOR,
    PERLZ_OP_SHL,
    PERLZ_OP_SHR,
    PERLZ_OP_BIT_NOT,
    PERLZ_OP_JMP_DEFINED,    /* pops val: if defined jumps to arg, else falls through */
    PERLZ_OP_LOAD_INC,       /* pushes @INC array copy */
    PERLZ_OP_LOAD_ARGV,      /* pushes @ARGV array copy */
    PERLZ_OP_EXIT,           /* pops exit code and halts cleanly */
    PERLZ_OP_ARR_SLICE,      /* arg: local slot; next: count; pops indices -> new arr */
    PERLZ_OP_HASH_SLICE,     /* arg: local slot; next: count; pops keys -> new arr */
    PERLZ_OP_REQUIRE_RT      /* pops path/module string -> runtime require + %INC */
} perlz_op_t;

#define PERLZ_ENC_OP(op, arg) \
    ((((utility_u32_t)(op) & 0xFFU) << 24) | ((utility_u32_t)(arg) & 0x00FFFFFFU))
#define PERLZ_DEC_OP(ins)  ((perlz_op_t)(((ins) >> 24) & 0xFFU))
#define PERLZ_DEC_ARG(ins) ((utility_u32_t)((ins) & 0x00FFFFFFU))

/* --- Immutable Compiled Regex Entry (Shared Lock-Free Across Threads) --- */
typedef struct {
    utility_regex_t re;
    char           *repl;
    size_t          repl_len;
    utility_u32_t   is_subst;   /* 0=match, 1=s///, 2=tr/// */
    utility_u32_t   is_global;
    unsigned char   tr_map[256];
    unsigned char   tr_has[256];
} perlz_regex_entry_t;

/* --- Immutable Compiled Program (Shared Lock-Free Across Threads) --- */
typedef struct {
    utility_u32_t kind;
    utility_i64_t i;
    double        f;
    char         *str;
    size_t        str_len;
} perlz_const_t;

typedef struct {
    char         *name;
    size_t        name_len;
    utility_u32_t entry_pc;
    utility_u32_t param_count;
    utility_u32_t local_count;
    int           has_args_arr;
    utility_u32_t args_arr_slot;
} perlz_sub_t;

#define PERLZ_NO_METHOD   ((utility_u32_t)0xFFFFFFFFU)
#define PERLZ_MAX_MOD_INITS 64U

typedef struct {
    char         *name;
    size_t        name_len;
    utility_u32_t parent_class_id;
} perlz_class_t;

typedef struct {
    char         *name;
    size_t        name_len;
    perlz_host_fn fn;
    void         *userdata;
} perlz_host_entry_t;

struct perlz_prog {
    utility_u32_t       *code;
    utility_u32_t        code_len;
    utility_u32_t        code_cap;

    perlz_const_t       *consts;
    utility_u32_t        const_len;
    utility_u32_t        const_cap;

    perlz_sub_t         *subs;
    utility_u32_t        sub_len;
    utility_u32_t        sub_cap;

    perlz_host_entry_t  *hosts;
    utility_u32_t        host_len;
    utility_u32_t        host_cap;

    /* Phase 4c: Immutable Classes, O(1) Flattened Method VTable, & `our` slots */
    perlz_class_t       *classes;
    utility_u32_t        class_len;
    utility_u32_t        class_cap;

    char               **method_names;
    size_t              *method_name_lens;
    utility_u32_t        method_len;
    utility_u32_t        method_cap;

    /* Flat O(1) vtable[class_id * method_len + method_sym_id] -> sub_idx or PERLZ_NO_METHOD */
    utility_u32_t       *vtable;

    utility_u32_t        our_count;
    utility_u32_t        mod_init_subs[PERLZ_MAX_MOD_INITS];
    utility_u32_t        mod_init_count;

    utility_arena_t      regex_arena; /* Owns immutable Pike VM bytecode */
    perlz_regex_entry_t *regexes;
    utility_u32_t        regex_len;
    utility_u32_t        regex_cap;

    utility_u32_t        main_locals;

    /* Unified Tier 3 XS module registry (frozen before multi-threaded runs) */
    perlz_xs_reg_t       xs_reg;
};

/* --- Thread-Local Output Buffer --- */
typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} perlz_strbuf_t;

/* --- Iterative Call Frame (Internal VM Call Stack) --- */
typedef struct {
    utility_u32_t return_pc;
    utility_u32_t base_slot;
    utility_u32_t local_count;
    utility_u32_t stack_base;
    utility_u32_t sub_idx;
    perlz_val_t   active_closure;
} perlz_vm_frame_t;

/* --- Zero-longjmp eval { ... } Exception Frame --- */
typedef struct {
    utility_u32_t catch_pc;
    utility_u32_t saved_fp;
    utility_u32_t saved_sp;
    utility_u32_t saved_base_slot;
    utility_u32_t saved_local_sp;
} perlz_try_frame_t;

/* --- Thread-Local `local $our` Save Record --- */
typedef struct {
    utility_u32_t our_slot;
    perlz_val_t   old_val;
} perlz_local_save_t;

/* --- Tier 3 XS Call Frame (Opaque to XS via perlz_xs_interface.h) --- */
struct perlz_frame_s {
    perlz_thr_t       *thr;
    const perlz_val_t *args;
    utility_u32_t      argc;
    perlz_val_t        ret;
    int                has_ret;
    char               err_msg[128];
};

/* --- Isolated Thread-Local VM Context (Zero GIL, Zero Shared Mutable State) --- */
#define PERLZ_STACK_MAX  4096U
#define PERLZ_LOCALS_MAX 4096U

struct perlz_thr_s {
    const perlz_prog_t *prog;
    perlz_cfg_t         cfg;

    utility_u64_t       steps;
    utility_u64_t       mem_used;
    utility_u64_t       mem_peak;

    utility_arena_t     scratch_arena; /* Rewound after ephemeral opcode/regex work */

    perlz_val_t        *stack;
    utility_u32_t       sp;
    utility_u32_t       stack_cap;

    perlz_val_t        *locals;
    utility_u32_t       locals_cap;

    perlz_val_t        *ours;          /* Thread-local `our` package variables (zero races!) */
    utility_u32_t       ours_cap;

    perlz_vm_frame_t   *frames;
    utility_u32_t       fp;
    utility_u32_t       frames_cap;

    /* Zero-longjmp eval { ... } + thread-local `local` unwind stacks */
    perlz_try_frame_t   try_stack[PERLZ_MAX_TRY_DEPTH];
    utility_u32_t       try_sp;
    perlz_local_save_t  local_stack[PERLZ_MAX_LOCAL_SAVES];
    utility_u32_t       local_sp;
    char                eval_err[256]; /* Thread-local $@ */

    /* Pinned subject & $0..$15 capture offsets (ASan-safe after variable overwrite) */
    char               *re_subject;
    size_t              re_subject_len;
    size_t              re_cap_off[UTILITY_REGEX_MAX_GROUPS];
    size_t              re_cap_len[UTILITY_REGEX_MAX_GROUPS];
    unsigned char       re_cap_present[UTILITY_REGEX_MAX_GROUPS];
    size_t              re_cap_count;

    FILE               *in_fp;
    FILE               *out_fp;
    perlz_strbuf_t     *out_mem;
    FILE               *err_fp;
    perlz_run_ctx_t    *run_ctx; /* Per-run thread table, abort flag & output mutex */

    /* Strictly thread-local open FILE* & DIR* tables (auto-closed on teardown) */
    FILE               *open_files[PERLZ_MAX_OPEN_FILES];
    DIR                *open_dirs[PERLZ_MAX_OPEN_DIRS];

    /* Optional per-run Stage-2 dynamic XS registry (allocated only on DynaLoader use) */
    perlz_xs_reg_t     *dyn_xs_reg;

    /* Runtime %INC dedup table for dynamic require */
    char                rt_inc_keys[32][128];
    utility_u32_t       rt_inc_count;

    /* Per-run @ARGV slice (zero mutable globals, zero perlz_cfg_t ABI change) */
    const char *const  *script_argv;
    utility_u32_t       script_argc;

    utility_error_t     fault;
    utility_i32_t       abi_fault_override; /* Optional explicit PERLZ_ERR_* (e.g. PERLZ_ERR_PERM) */
    int                 exit_code;
    int                 halted;
};

/* --- Channel-Owned Deep-Copied Message (Zero Cross-Thread Allocator Pointers) --- */
typedef struct perlz_chan_msg perlz_chan_msg_t;
typedef struct {
    char             *key;
    size_t            key_len;
    perlz_chan_msg_t *val;
} perlz_chan_kv_t;

struct perlz_chan_msg {
    utility_u32_t tag;
    union {
        utility_i64_t i;
        double        f;
        struct { char *data; size_t len; } s;
        struct { perlz_chan_msg_t *items; utility_u32_t len; } arr;
        struct { perlz_chan_kv_t *pairs; utility_u32_t len; utility_u32_t class_id; } hash;
        perlz_chan_t *chan;
    } u;
};

/* --- Per-Run Shared Concurrency Context (Zero Process Globals, Zero Volatile) --- */
struct perlz_run_ctx {
    pthread_mutex_t mtx;
    pthread_mutex_t out_mtx;
    int             aborted;
    utility_error_t worker_fault;
    pthread_t       workers[PERLZ_MAX_THREADS];
    utility_u32_t   worker_count;
    utility_u32_t   joined_count;
    perlz_chan_t  **chans;
    utility_u32_t   chan_count;
    utility_u32_t   chan_cap;
};

/* Cross-run thread-safe wrapper for utility_arena_init_heap (keeps utility_arena.c untouched) */
utility_error_t perlz_arena_init_heap_safe(utility_arena_t *arena, size_t init_cap, size_t max_cap);

/* --- Channel & Concurrency Helpers (perlz_channel.c) --- */
int  perlz_run_ctx_init(perlz_run_ctx_t *ctx);
void perlz_run_ctx_destroy(perlz_run_ctx_t *ctx);
int  perlz_run_is_aborted(perlz_run_ctx_t *ctx);
void perlz_run_signal_abort(perlz_run_ctx_t *ctx, utility_error_t fault);
int  perlz_run_register_worker(perlz_run_ctx_t *ctx, pthread_t tid);
void perlz_run_join_all(perlz_run_ctx_t *ctx, int force_abort);

void perlz_msg_free(perlz_chan_msg_t *msg);
int  perlz_msg_from_val(const perlz_val_t *src, perlz_chan_msg_t *dst, utility_u32_t depth);
int  perlz_msg_to_val(perlz_thr_t *thr, const perlz_chan_msg_t *src, perlz_val_t *dst, utility_u32_t depth);

perlz_chan_t *perlz_chan_create(utility_u32_t cap, perlz_run_ctx_t *run_ctx);
void          perlz_chan_retain(perlz_chan_t *ch);
void          perlz_chan_release(perlz_chan_t *ch);
void          perlz_chan_close(perlz_chan_t *ch);
int           perlz_chan_send(perlz_chan_t *ch, perlz_chan_msg_t *msg, perlz_run_ctx_t *run_ctx);
int           perlz_chan_recv(perlz_chan_t *ch, perlz_chan_msg_t *out_msg, perlz_run_ctx_t *run_ctx);

/* --- Value & Container Helpers (perlz_value.c) --- */
void *perlz_thr_alloc(perlz_thr_t *thr, size_t nbytes);
void  perlz_thr_free(perlz_thr_t *thr, void *ptr, size_t nbytes);

perlz_val_t perlz_val_undef(void);
perlz_val_t perlz_val_bool(int b);
perlz_val_t perlz_val_int(utility_i64_t i);
perlz_val_t perlz_val_uint(utility_u64_t u);
perlz_val_t perlz_val_float(double f);
perlz_val_t perlz_val_opaque(utility_u64_t tag, void *ptr);
perlz_val_t perlz_val_str_borrowed(const char *s, size_t len);
int         perlz_val_str_owned(perlz_thr_t *thr, const char *s, size_t len, perlz_val_t *out);
int         perlz_val_closure_new(perlz_thr_t *thr, utility_u32_t sub_idx,
                                  const perlz_val_t *caps, utility_u32_t cap_count,
                                  perlz_val_t *out);

void perlz_val_drop(perlz_thr_t *thr, perlz_val_t *v);
int  perlz_val_clone(perlz_thr_t *thr, const perlz_val_t *src, perlz_val_t *dst);
int  perlz_val_is_truthy(const perlz_val_t *v);
int  perlz_val_to_num(const perlz_val_t *v, int *out_is_float, utility_i64_t *out_i, double *out_f);
int  perlz_val_to_str_view(perlz_thr_t *thr, const perlz_val_t *v, char tmp_buf[64], utility_slice_t *out_view);
int  perlz_val_str_cat(perlz_thr_t *thr, const perlz_val_t *a, const perlz_val_t *b, perlz_val_t *out);

/* Array helpers (value-owned, metered against max_thr_mem) */
int  perlz_arr_create(perlz_thr_t *thr, utility_u32_t init_cap, perlz_val_t *out);
int  perlz_arr_push(perlz_thr_t *thr, perlz_arr_t *arr, perlz_val_t val);
int  perlz_arr_pop(perlz_thr_t *thr, perlz_arr_t *arr, perlz_val_t *out);
int  perlz_arr_shift(perlz_thr_t *thr, perlz_arr_t *arr, perlz_val_t *out);
int  perlz_arr_unshift(perlz_thr_t *thr, perlz_arr_t *arr, perlz_val_t val);
int  perlz_arr_set(perlz_thr_t *thr, perlz_arr_t *arr, utility_i64_t idx, perlz_val_t val);
int  perlz_arr_get(perlz_thr_t *thr, const perlz_arr_t *arr, utility_i64_t idx, perlz_val_t *out);
int  perlz_arr_sort_lex(perlz_thr_t *thr, perlz_arr_t *arr);

/* Hash helpers (value-owned, TOMBSTONE open-addressing, >70% rehash/compact) */
int  perlz_hash_create(perlz_thr_t *thr, utility_u32_t init_cap, perlz_val_t *out);
int  perlz_hash_set(perlz_thr_t *thr, perlz_hash_t *h, const char *k, size_t klen, perlz_val_t val);
int  perlz_hash_get(perlz_thr_t *thr, const perlz_hash_t *h, const char *k, size_t klen, perlz_val_t *out);
int  perlz_hash_exists(const perlz_hash_t *h, const char *k, size_t klen);
int  perlz_hash_delete(perlz_thr_t *thr, perlz_hash_t *h, const char *k, size_t klen, perlz_val_t *out_old);
int  perlz_hash_keys(perlz_thr_t *thr, const perlz_hash_t *h, perlz_val_t *out_arr);
int  perlz_hash_values(perlz_thr_t *thr, const perlz_hash_t *h, perlz_val_t *out_arr);

/* Regex capture pinning helpers (perlz_value.c) */
void perlz_re_clear_captures(perlz_thr_t *thr);
int  perlz_re_pin_match(perlz_thr_t *thr, const char *subj, size_t subj_len, const utility_regex_match_t *m);

/* String Buffer Helpers */
void perlz_strbuf_init(perlz_strbuf_t *b);
void perlz_strbuf_free(perlz_strbuf_t *b);
int  perlz_strbuf_append(perlz_strbuf_t *b, const char *s, size_t len, size_t hard_cap);

/* Internal opaque call frame backing perlz_call_t (Tier 3 host callbacks) */
struct perlz_call {
    perlz_thr_t       *thr;
    const perlz_val_t *args;
    utility_u32_t      argc;
    perlz_val_t        ret;
    int                has_ret;
};

/* Map internal utility_error_t to stable public PERLZ_ERR_* ABI code */
utility_i32_t perlz_err_to_abi(utility_error_t err);
int           perlz_cfg_validate(const perlz_cfg_t *cfg, perlz_cfg_t *out_copy);

/* Bounded Binary-Safe Thread-Local I/O (perlz_file_io.c) */
void perlz_io_close_all(perlz_thr_t *thr);
int  perlz_io_open(perlz_thr_t *thr, const char *mode, size_t mode_len,
                   const char *path, size_t path_len, perlz_val_t *out_fh);
int  perlz_io_close(perlz_thr_t *thr, utility_i64_t fd_slot, int *out_ok);
int  perlz_io_readline_fp(perlz_thr_t *thr, FILE *fp, perlz_val_t *out_val);
int  perlz_io_readline_slot(perlz_thr_t *thr, utility_i64_t fd_slot, perlz_val_t *out_val);
int  perlz_io_write_slot(perlz_thr_t *thr, utility_i64_t fd_slot,
                         const char *data, size_t len, int *out_ok);

/* Layer 0 Systems Intrinsics (perlz_system.c — heap-backed for 128 KB musl stacks) */
int perlz_sys_sha256(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out);
int perlz_sys_gzip_enc(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out);
int perlz_sys_gzip_dec(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out);
int perlz_sys_xz_enc(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out);
int perlz_sys_xz_dec(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out);
int perlz_sys_zstd_enc(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out);
int perlz_sys_zstd_dec(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out);
int perlz_sys_diff_unified(perlz_thr_t *thr,
                           const char *old_s, size_t old_len,
                           const char *new_s, size_t new_len,
                           perlz_val_t *out);
int perlz_sys_http_get(perlz_thr_t *thr, const char *url, size_t url_len, perlz_val_t *out);

/* VM Execution */
utility_i32_t perlz_vm_run(
    const perlz_prog_t *prog,
    const perlz_cfg_t *cfg,
    FILE *in_fp,
    FILE *out_fp,
    perlz_strbuf_t *out_mem,
    FILE *err_fp,
    perlz_result_t *out_res
);

utility_i32_t perlz_vm_run_ex(
    const perlz_prog_t *prog,
    const perlz_cfg_t *cfg,
    FILE *in_fp,
    FILE *out_fp,
    perlz_strbuf_t *out_mem,
    FILE *err_fp,
    const char *const *script_argv,
    utility_u32_t script_argc,
    perlz_result_t *out_res
);

/* CLI @ARGV / stage XS init hooks for entry points (zero mutable libperlz globals!) */
typedef perlz_status_t (*perlz_stage_xs_init_fn)(perlz_prog_t *prog);
PERLZ_API int perlz_main_with_xs_init(
    int argc,
    char **argv,
    perlz_stage_xs_init_fn xs_init_fn
);

#endif /* PERLZ_INTERNAL_H */
