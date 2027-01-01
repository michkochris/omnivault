/******************************************************************************
- Filename:    utility_ccc_ir.h
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Layer 0 Clean-Room Arena-Allocated 3-Address SSA-Friendly IR
               (`ccc_ir`) for `ccc_c`:
               - Lowers `utility_c89_parser` AST into basic-block 3-address IR
               - Supports static aggregate & pointer constant initializers
                 (`.data` + `.rela.data` R_X86_64_64 for PIE/musl compatibility)
               - Optimization passes: constant folding, copy propagation, DCE
               - Deterministic plain-text IR dump (`ccc ccc_c --emit-ir`)
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_CCC_IR_H
#define ARCH_UTILS_UTILITY_CCC_IR_H

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_slice.h"
#include "utility_arena.h"
#include "utility_interner.h"
#include "utility_diagnostic.h"
#include "utility_c89_parser.h"
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CCC_IR_ABI_VERSION  ((utility_u32_t)1U)
#define CCC_IR_VREG_NONE    ((utility_u32_t)0U)
#define CCC_IR_BB_NONE      ((utility_u32_t)0xFFFFFFFFUL)
#define CCC_IR_MAX_CALL_ARGS 16U

/* Fixed-width IR scalar/pointer types */
typedef enum {
    CCC_IR_TY_VOID = 0,
    CCC_IR_TY_I8   = 1,
    CCC_IR_TY_U8   = 2,
    CCC_IR_TY_I16  = 3,
    CCC_IR_TY_U16  = 4,
    CCC_IR_TY_I32  = 5,
    CCC_IR_TY_U32  = 6,
    CCC_IR_TY_I64  = 7,
    CCC_IR_TY_U64  = 8,
    CCC_IR_TY_F64  = 9,
    CCC_IR_TY_PTR  = 10
} ccc_ir_type_t;

/* 3-address IR opcodes */
typedef enum {
    CCC_IR_OP_NOP = 0,
    CCC_IR_OP_CONST_I64,
    CCC_IR_OP_CONST_F64,
    CCC_IR_OP_CONST_ADDR, /* dst = &symbol (global / rodata / func) */
    CCC_IR_OP_COPY,
    CCC_IR_OP_ADD,
    CCC_IR_OP_SUB,
    CCC_IR_OP_MUL,
    CCC_IR_OP_SDIV,
    CCC_IR_OP_UDIV,
    CCC_IR_OP_SREM,
    CCC_IR_OP_UREM,
    CCC_IR_OP_AND,
    CCC_IR_OP_OR,
    CCC_IR_OP_XOR,
    CCC_IR_OP_SHL,
    CCC_IR_OP_SHR,
    CCC_IR_OP_SAR,
    CCC_IR_OP_NEG,
    CCC_IR_OP_NOT,
    CCC_IR_OP_FADD,
    CCC_IR_OP_FSUB,
    CCC_IR_OP_FMUL,
    CCC_IR_OP_FDIV,
    CCC_IR_OP_FNEG,
    CCC_IR_OP_I64_TO_F64,
    CCC_IR_OP_F64_TO_I64,
    CCC_IR_OP_CMP_EQ,
    CCC_IR_OP_CMP_NE,
    CCC_IR_OP_CMP_SLT,
    CCC_IR_OP_CMP_SLE,
    CCC_IR_OP_CMP_SGT,
    CCC_IR_OP_CMP_SGE,
    CCC_IR_OP_CMP_ULT,
    CCC_IR_OP_CMP_ULE,
    CCC_IR_OP_CMP_UGT,
    CCC_IR_OP_CMP_UGE,
    CCC_IR_OP_FCMP_EQ,
    CCC_IR_OP_FCMP_LT,
    CCC_IR_OP_FCMP_LE,
    CCC_IR_OP_ALLOCA,     /* dst = stack slot (imm_i64 = size, aux_u32 = align) */
    CCC_IR_OP_LOAD,       /* dst = *(ty *)src1 */
    CCC_IR_OP_STORE,      /* *(ty *)src1 = src2 */
    CCC_IR_OP_GEP,        /* dst = src1 + imm_i64 (byte offset) */
    CCC_IR_OP_CAST,       /* dst = (ty)src1 (aux_u32 = src_ty) */
    CCC_IR_OP_BR,         /* unconditional jump to bb_true */
    CCC_IR_OP_CBR,        /* conditional branch: if (src1 != 0) bb_true else bb_false */
    CCC_IR_OP_CALL,       /* dst = sym_name(args[0..arg_count-1]) or indirect src1 */
    CCC_IR_OP_RET         /* return src1 (or void if src1 == CCC_IR_VREG_NONE) */
} ccc_ir_op_t;

/* Fixed-width 3-address instruction record (LP64 ABI locked: 64 bytes) */
typedef struct ccc_ir_inst_s {
    utility_u32_t  op;        /* ccc_ir_op_t */
    utility_u32_t  ty;        /* ccc_ir_type_t */
    utility_u32_t  dst;       /* destination vreg or CCC_IR_VREG_NONE */
    utility_u32_t  src1;      /* operand 1 vreg */
    utility_u32_t  src2;      /* operand 2 vreg */
    utility_u32_t  aux_u32;   /* alignment / src_ty / arg_count / flags */
    utility_u32_t  bb_true;   /* branch target 1 */
    utility_u32_t  bb_false;  /* branch target 2 */
    utility_i64_t  imm_i64;   /* integer immediate / byte offset / stack size */
    double         imm_f64;   /* floating-point immediate */
    const char    *sym_name;  /* callee or global/rodata symbol name (or NULL) */
    utility_u32_t *call_args; /* arena array of arg vregs (or NULL) */
} ccc_ir_inst_t;

/* Static initializer entry for globals (supports aggregate & pointer relocs) */
typedef enum {
    CCC_IR_INIT_ZERO   = 0, /* imm_u64 = zero byte count */
    CCC_IR_INIT_INT    = 1, /* size = 1/2/4/8, imm_u64 = value */
    CCC_IR_INIT_F64    = 2, /* size = 8, imm_f64 = value */
    CCC_IR_INIT_PTR    = 3  /* size = 8, sym_name + addend (R_X86_64_64 in .rela.data) */
} ccc_ir_init_kind_t;

typedef struct ccc_ir_init_item_s {
    utility_u32_t  kind;     /* ccc_ir_init_kind_t */
    utility_u32_t  size;     /* byte width (1, 2, 4, 8, or zero-fill len) */
    utility_u64_t  imm_u64;  /* integer bits or zero-fill count */
    double         imm_f64;  /* double literal */
    const char    *sym_name; /* target symbol name for CCC_IR_INIT_PTR */
    utility_i64_t  addend;   /* symbol addend for CCC_IR_INIT_PTR */
} ccc_ir_init_item_t;

/* Global object / rodata string descriptor */
typedef struct ccc_ir_global_s {
    const char         *name;
    utility_u32_t       size;
    utility_u32_t       align;
    int                 is_static;      /* 1 => STB_LOCAL, 0 => STB_GLOBAL */
    int                 is_rodata;      /* 1 => .rodata (MUST be 0 if has_ptr_reloc) */
    int                 is_bss;         /* 1 => .bss (all zero) */
    int                 has_ptr_reloc;  /* 1 => forced into .data + .rela.data (PIE safe) */
    const unsigned char *raw_bytes;     /* for .rodata string literals */
    size_t              raw_len;
    ccc_ir_init_item_t *inits;
    size_t              init_count;
    size_t              init_cap;
} ccc_ir_global_t;

/* Basic block */
typedef struct ccc_ir_bb_s {
    utility_u32_t  id;
    const char    *label;
    ccc_ir_inst_t *insts;
    size_t         inst_count;
    size_t         inst_cap;
} ccc_ir_bb_t;

/* Function IR */
typedef struct ccc_ir_func_s {
    const char     *name;
    utility_u32_t   ret_ty;         /* ccc_ir_type_t */
    int             is_static;      /* 1 => STB_LOCAL, 0 => STB_GLOBAL */
    int             is_variadic;
    utility_u32_t   param_count;
    utility_u32_t   param_vregs[CCC_IR_MAX_CALL_ARGS];
    utility_u32_t   param_tys[CCC_IR_MAX_CALL_ARGS];
    utility_u32_t   next_vreg;
    ccc_ir_bb_t    *blocks;
    size_t          block_count;
    size_t          block_cap;
} ccc_ir_func_t;

/* Complete IR module (arena-backed; O(1) teardown) */
typedef struct ccc_ir_module_s {
    utility_arena_t    arena;
    ccc_ir_func_t     *funcs;
    size_t             func_count;
    size_t             func_cap;
    ccc_ir_global_t   *globals;
    size_t             global_count;
    size_t             global_cap;
    utility_u32_t      str_counter;
    utility_u32_t      opt_folded_count;
    utility_u32_t      opt_dce_count;
    utility_u32_t      opt_copyprop_count;
    int                initialized;
} ccc_ir_module_t;

/* Lifecycle */
utility_error_t ccc_ir_module_init(ccc_ir_module_t *mod);
void            ccc_ir_module_destroy(ccc_ir_module_t *mod);

/* Lower parsed & typed C89 translation unit AST -> 3-address IR */
utility_error_t ccc_ir_lower_tu(
    ccc_ir_module_t *mod,
    const ccc_c89_ctx_t *c89,
    const ccc_c89_tu_t *tu,
    utility_diag_bag_t *diag
);

/* Run optimization passes (constant folding, copy propagation, DCE) */
utility_error_t ccc_ir_opt_run(ccc_ir_module_t *mod);

/* Emit deterministic plain-text IR dump */
utility_error_t ccc_ir_dump_text(const ccc_ir_module_t *mod, FILE *out);

/* Utility: map canonical C89 type -> IR scalar/pointer type */
ccc_ir_type_t   ccc_ir_type_from_c89(const ccc_c89_type_t *ty);
const char     *ccc_ir_type_name(utility_u32_t ty);
const char     *ccc_ir_op_name(utility_u32_t op);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_CCC_IR_H */
