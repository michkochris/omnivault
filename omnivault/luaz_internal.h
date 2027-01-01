/******************************************************************************
- Filename:    luaz_internal.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Private Internal VM Definitions for Clean-Room `luaz` Micro-Lua
               Runtime (NEVER exposed in luaz_stack_interface.h).
               - Lock 4: Every heap object (string, table, closure, upval,
                 cdef registry) carries luaz_obj_hdr_t linked onto
                 luaz_state_t->obj_head for deterministic cycle-safe teardown
                 under ASan detect_leaks=1.
               - Zero setjmp/longjmp, zero hidden global state, pure ANSI C89.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef LUAZ_INTERNAL_H
#define LUAZ_INTERNAL_H

#include "luaz_stack_interface.h"
#include "utility_cdef_ffi.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LUAZ_STACK_MAX        2048U
#define LUAZ_MAX_CALL_DEPTH   64U
#define LUAZ_MAX_MODULES      64U
#define LUAZ_MAX_DL_HANDLES   32U
#define LUAZ_DEFAULT_MAX_STEPS ((utility_u64_t)10000000UL)
#define LUAZ_MAX_LOCALS       200U
#define LUAZ_MAX_UPVALS       64U
#define LUAZ_MAX_REGS         250U

/* ============================================================================
 * State-Owned Object Tracking (Cyclic-Table Safe Deterministic Teardown)
 * ============================================================================ */
typedef enum {
    LUAZ_OBJ_STRING   = 1,
    LUAZ_OBJ_TABLE    = 2,
    LUAZ_OBJ_CLOSURE  = 3,
    LUAZ_OBJ_UPVAL    = 4,
    LUAZ_OBJ_CDEF_REG = 5,
    LUAZ_OBJ_CORO     = 6,
    LUAZ_OBJ_FILE     = 7,
    LUAZ_OBJ_PROG_REF = 8
} luaz_obj_kind_t;

typedef struct luaz_obj_hdr_s {
    struct luaz_obj_hdr_s *next;
    luaz_obj_kind_t        kind;
} luaz_obj_hdr_t;

typedef struct luaz_str_s     luaz_str_t;
typedef struct luaz_table_s   luaz_table_t;
typedef struct luaz_proto_s   luaz_proto_t;
typedef struct luaz_closure_s luaz_closure_t;
typedef struct luaz_upval_s   luaz_upval_t;

typedef struct luaz_val_s {
    luaz_type_t type;
    union {
        int             b;
        utility_i64_t   i;
        double          f;
        luaz_str_t     *str;
        luaz_table_t   *tbl;
        luaz_closure_t *cl;
        luaz_cfunc_t    cfunc;
        struct {
            utility_u64_t tag;
            void         *ptr;
        } opq;
    } u;
} luaz_val_t;

struct luaz_str_s {
    luaz_obj_hdr_t hdr;
    size_t         len;
    utility_u32_t  hash;
    char          *data; /* Always NUL-terminated at data[len]; binary-safe */
};

typedef struct luaz_kv_s {
    luaz_val_t key;
    luaz_val_t val;
    int        used; /* 0 = empty, 1 = occupied, 2 = tombstone */
} luaz_kv_t;

struct luaz_table_s {
    luaz_obj_hdr_t  hdr;
    luaz_val_t     *arr;
    size_t          arr_cap;
    luaz_kv_t      *entries;
    size_t          hash_cap;
    size_t          hash_count;
    luaz_table_t   *metatable;
};

typedef struct luaz_cdef_box_s {
    luaz_obj_hdr_t          hdr;
    utility_cdef_registry_t reg;
} luaz_cdef_box_t;

#define LUAZ_CORO_TAG          ((utility_u64_t)0x4C5A434F524F3031UL)
#define LUAZ_FILE_TAG          ((utility_u64_t)0x4C5A46494C453031UL)
#define LUAZ_MAX_SEARCH_PATHS  32U
#define LUAZ_CORO_STACK_MAX    512U
#define LUAZ_CORO_FRAMES_MAX   32U
#define LUAZ_CORO_YIELD_MAX    16U

typedef enum {
    LUAZ_CORO_SUSPENDED = 0,
    LUAZ_CORO_RUNNING   = 1,
    LUAZ_CORO_NORMAL    = 2,
    LUAZ_CORO_DEAD      = 3
} luaz_coro_status_t;

typedef struct luaz_coro_s {
    luaz_obj_hdr_t     hdr;
    luaz_coro_status_t status;
    int                started;
    luaz_closure_t    *entry_cl;
    luaz_val_t        *saved_stack;
    utility_u32_t      saved_top;
    void              *saved_frames; /* luaz_frame_t[LUAZ_CORO_FRAMES_MAX] */
    utility_u32_t      saved_frame_count;
    luaz_upval_t      *saved_open_upvals;
    utility_u32_t      yield_ret_base;
    int                yield_nresults;
    luaz_val_t         yield_vals[LUAZ_CORO_YIELD_MAX];
    utility_u32_t      yield_count;
} luaz_coro_t;

typedef struct luaz_file_box_s {
    luaz_obj_hdr_t hdr;
    void          *fp; /* FILE* */
    int            closed;
} luaz_file_box_t;

typedef struct luaz_prog_box_s {
    luaz_obj_hdr_t hdr;
    luaz_prog_t   *prog;
} luaz_prog_box_t;

/* ============================================================================
 * Bytecode Format (32-bit Register VM Instructions: OP(6) | A(8) | B(9) | C(9))
 * Signed Bx = (B<<9)|C - 131071 (range -131071..+131072)
 * Unsigned Bx = (B<<9)|C (0..262143)
 * ============================================================================ */
typedef enum {
    LZ_OP_LOADNIL = 0,  /* R(A)..R(A+B) := nil */
    LZ_OP_LOADBOOL,     /* R(A) := (bool)B; if C pc++ */
    LZ_OP_LOADK,        /* R(A) := K(Bx) */
    LZ_OP_LOADINT,      /* R(A) := sBx */
    LZ_OP_MOVE,         /* R(A) := R(B) */
    LZ_OP_GETGLOBAL,    /* R(A) := G[K(Bx)] */
    LZ_OP_SETGLOBAL,    /* G[K(Bx)] := R(A) */
    LZ_OP_GETUPVAL,     /* R(A) := UpValue[B] */
    LZ_OP_SETUPVAL,     /* UpValue[B] := R(A) */
    LZ_OP_NEWTABLE,     /* R(A) := {} */
    LZ_OP_GETTABLE,     /* R(A) := R(B)[R(C)] */
    LZ_OP_SETTABLE,     /* R(A)[R(B)] := R(C) */
    LZ_OP_SETLIST,      /* R(A)[(C-1)*50 + i] := R(A+i) for 1..B (B==0 -> up to top) */
    LZ_OP_ADD,          /* R(A) := R(B) + R(C) */
    LZ_OP_SUB,          /* R(A) := R(B) - R(C) */
    LZ_OP_MUL,          /* R(A) := R(B) * R(C) */
    LZ_OP_DIV,          /* R(A) := R(B) / R(C) (float) */
    LZ_OP_IDIV,         /* R(A) := R(B) // R(C) */
    LZ_OP_MOD,          /* R(A) := R(B) % R(C) */
    LZ_OP_POW,          /* R(A) := R(B) ^ R(C) */
    LZ_OP_CONCAT,       /* R(A) := R(B) .. R(C) */
    LZ_OP_UNM,          /* R(A) := -R(B) */
    LZ_OP_NOT,          /* R(A) := not R(B) */
    LZ_OP_LEN,          /* R(A) := #R(B) */
    LZ_OP_EQ,           /* if (R(B) == R(C)) != A then pc++ */
    LZ_OP_LT,           /* if (R(B) <  R(C)) != A then pc++ */
    LZ_OP_LE,           /* if (R(B) <= R(C)) != A then pc++ */
    LZ_OP_TEST,         /* if truthy(R(A)) != C then pc++ */
    LZ_OP_TESTSET,      /* if truthy(R(B)) != C then pc++ else R(A) := R(B) */
    LZ_OP_JMP,          /* pc += sBx */
    LZ_OP_CALL,         /* R(A)..R(A+C-2) := R(A)(R(A+1)..R(A+B-1)); B=0->top, C=0->multret */
    LZ_OP_RETURN,       /* return R(A)..R(A+B-2); B=0->top */
    LZ_OP_CLOSURE,      /* R(A) := closure(Proto[Bx]) */
    LZ_OP_CLOSE,        /* close open upvalues >= R(A) */
    LZ_OP_FORPREP,      /* R(A) -= R(A+2); pc += sBx */
    LZ_OP_FORLOOP,      /* R(A) += R(A+2); if R(A) <=/>= R(A+1) { pc += sBx; R(A+3) = R(A); } */
    LZ_OP_TFORCALL,     /* R(A+3)..R(A+2+C) := R(A)(R(A+1), R(A+2)) */
    LZ_OP_TFORLOOP,     /* if R(A+1) ~= nil { R(A) = R(A+1); pc += sBx } */
    LZ_OP_VARARG,       /* R(A)..R(A+B-2) := varargs (B=0 -> all) */
    LZ_OP_SELF          /* R(A+1) := R(B); R(A) := R(B)[R(C)] */
} luaz_op_t;

#define LZ_MAX_SBX 131071
#define LZ_ENC_ABC(op, a, b, c) \
    ((((utility_u32_t)(op) & 0x3FUL) << 26) | \
     (((utility_u32_t)(a)  & 0xFFUL) << 18) | \
     (((utility_u32_t)(b)  & 0x1FFUL) << 9) | \
     ((utility_u32_t)(c)   & 0x1FFUL))
#define LZ_ENC_ABX(op, a, bx) \
    ((((utility_u32_t)(op) & 0x3FUL) << 26) | \
     (((utility_u32_t)(a)  & 0xFFUL) << 18) | \
     ((utility_u32_t)(bx)  & 0x3FFFFUL))
#define LZ_ENC_ASBX(op, a, sbx) \
    LZ_ENC_ABX((op), (a), (utility_u32_t)((int)(sbx) + LZ_MAX_SBX))

#define LZ_GET_OP(i)  ((luaz_op_t)(((i) >> 26) & 0x3FUL))
#define LZ_GET_A(i)   ((utility_u32_t)(((i) >> 18) & 0xFFUL))
#define LZ_GET_B(i)   ((utility_u32_t)(((i) >> 9)  & 0x1FFUL))
#define LZ_GET_C(i)   ((utility_u32_t)((i) & 0x1FFUL))
#define LZ_GET_BX(i)  ((utility_u32_t)((i) & 0x3FFFFUL))
#define LZ_GET_SBX(i) ((int)(((i) & 0x3FFFFUL)) - LZ_MAX_SBX)

typedef enum {
    LZ_CONST_NIL = 0,
    LZ_CONST_BOOL,
    LZ_CONST_INT,
    LZ_CONST_FLOAT,
    LZ_CONST_STR
} luaz_const_kind_t;

typedef struct luaz_const_s {
    luaz_const_kind_t kind;
    union {
        int           b;
        utility_i64_t i;
        double        f;
        struct {
            char  *data;
            size_t len;
        } s;
    } u;
} luaz_const_t;

typedef struct luaz_upval_desc_s {
    utility_u8_t in_stack; /* 1 = local in enclosing frame, 0 = upval of enclosing closure */
    utility_u8_t idx;
} luaz_upval_desc_t;

struct luaz_proto_s {
    utility_u32_t     *code;
    utility_u32_t     *lines;
    utility_u32_t      code_len;
    utility_u32_t      code_cap;
    luaz_const_t      *consts;
    utility_u32_t      const_len;
    utility_u32_t      const_cap;
    luaz_proto_t     **protos;
    utility_u32_t      proto_len;
    utility_u32_t      proto_cap;
    luaz_upval_desc_t  upvals[LUAZ_MAX_UPVALS];
    utility_u32_t      upval_count;
    utility_u32_t      num_params;
    utility_u32_t      max_regs;
    int                is_vararg;
};

struct luaz_upval_s {
    luaz_obj_hdr_t        hdr;
    int                   is_open;
    utility_u32_t         stack_idx;
    luaz_val_t            closed;
    struct luaz_upval_s  *next_open;
};

struct luaz_closure_s {
    luaz_obj_hdr_t      hdr;
    const luaz_proto_t *proto;
    luaz_upval_t      **upvals;
    utility_u32_t       upval_count;
};

/* Immutable compiled program (safe to share const across N OS threads) */
struct luaz_prog_s {
    luaz_proto_t             *root;
    char                     *chunk_name;
    const luaz_module_desc_t *modules[LUAZ_MAX_MODULES];
    utility_u32_t             module_count;
};

typedef struct luaz_frame_s {
    luaz_closure_t *closure;
    luaz_cfunc_t    cfunc;
    utility_u32_t   pc;
    utility_u32_t   base;       /* Index of R(0) or first C arg */
    utility_u32_t   ret_base;   /* Where results are copied on return */
    int             nresults;   /* Expected results (-1 = multret) */
    utility_u32_t   vararg_base;
    utility_u32_t   vararg_count;
    int             is_c;
    utility_u32_t   c_nargs;
} luaz_frame_t;

/* Optional Stage-2 dlclose callback (NULL in Stage-1 -> zero libdl reference) */
typedef void (*luaz_dl_close_fn_t)(void *handle);

/* Isolated thread-local VM state */
struct luaz_state_s {
    const luaz_prog_t        *prog;
    luaz_val_t                stack[LUAZ_STACK_MAX];
    utility_u32_t             top;
    luaz_frame_t              frames[LUAZ_MAX_CALL_DEPTH];
    utility_u32_t             frame_count;
    luaz_table_t             *globals;
    luaz_obj_hdr_t           *obj_head;
    luaz_upval_t             *open_upvals;
    utility_u64_t             steps;
    utility_u64_t             max_steps;
    int                       has_err;
    char                      err_msg[256];
    char                     *out_buf;
    size_t                    out_cap;
    size_t                   *out_len;
    const luaz_module_desc_t *reg_mods[LUAZ_MAX_MODULES];
    utility_u32_t             reg_mod_count;
    void                     *dl_handles[LUAZ_MAX_DL_HANDLES];
    utility_u32_t             dl_handle_count;
    luaz_dl_close_fn_t        dl_close_fn;
    luaz_coro_t              *active_coro;
    char                     *search_paths[LUAZ_MAX_SEARCH_PATHS];
    utility_u32_t             search_path_count;
    int                       allow_io;
    luaz_env_getter_fn_t      env_getter;
    luaz_c_mod_loader_fn_t    c_mod_loader;
};

/* Internal helpers shared across luaz_*.c */
void          luaz_proto_destroy(luaz_proto_t *p);
void          luaz_state_write_out(luaz_state_t *L, const char *s, size_t len);
luaz_status_t luaz_vm_call_value(luaz_state_t *L, utility_u32_t func_idx,
                                 utility_u32_t nargs, int nresults);
luaz_status_t luaz_vm_run_to_depth(luaz_state_t *L, utility_u32_t stop_depth);
luaz_status_t luaz_register_core_libs(luaz_state_t *L);
luaz_status_t luaz_register_cdef_lib(luaz_state_t *L);
luaz_status_t luaz_register_coroutine_lib(luaz_state_t *L);
luaz_status_t luaz_register_module_lib(luaz_state_t *L);

/* Optional Stage-2 dl_handle tracking (called by luaz_dynaloader_posix.c) */
luaz_status_t luaz_state_track_dl_handle(luaz_state_t *L, void *handle,
                                         luaz_dl_close_fn_t close_fn);

#ifdef __cplusplus
}
#endif

#endif /* LUAZ_INTERNAL_H */
