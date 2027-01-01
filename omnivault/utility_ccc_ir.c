/******************************************************************************
- Filename:    utility_ccc_ir.c
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Layer 0 Clean-Room Arena-Allocated 3-Address SSA-Friendly IR
               (`ccc_ir`) for `ccc_c`:
               - Lowers `utility_c89_parser` AST -> basic-block 3-address IR
               - Supports static aggregate & pointer constant initializers
                 (`.data` + `.rela.data` R_X86_64_64 for Debian/Kali PIE)
               - Optimization passes: constant folding, copy propagation, DCE
               - Deterministic plain-text IR dump
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_ccc_ir.h"
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Arena Helpers & Naming Utilities
 * ============================================================================ */

static void *ir_aalloc(utility_arena_t *arena, size_t n) {
    void *p = NULL;
    if (!arena) return NULL;
    if (utility_arena_alloc(arena, n, &p) != UTILITY_SUCCESS) return NULL;
    return p;
}

static char *ir_arena_strdup(utility_arena_t *arena, const char *s, size_t len) {
    char *p;
    if (!arena || !s) return NULL;
    p = (char *)ir_aalloc(arena, len + 1U);
    if (!p) return NULL;
    if (len > 0U) memcpy(p, s, len);
    p[len] = '\0';
    return p;
}

static char *ir_sym_to_cstr(utility_arena_t *arena, const utility_intern_t *intern, utility_sym_id_t id) {
    utility_slice_t sl;
    if (!intern || id == UTILITY_SYM_INVALID) return NULL;
    memset(&sl, 0, sizeof(sl));
    if (utility_intern_get(intern, id, &sl) != UTILITY_SUCCESS) return NULL;
    if (!sl.data || sl.len == 0U) return NULL;
    return ir_arena_strdup(arena, sl.data, sl.len);
}

ccc_ir_type_t ccc_ir_type_from_c89(const ccc_c89_type_t *ty) {
    if (!ty) return CCC_IR_TY_I32;
    switch (ty->kind) {
        case C89_TY_VOID:    return CCC_IR_TY_VOID;
        case C89_TY_CHAR:
        case C89_TY_SCHAR:   return CCC_IR_TY_I8;
        case C89_TY_UCHAR:   return CCC_IR_TY_U8;
        case C89_TY_SHORT:   return CCC_IR_TY_I16;
        case C89_TY_USHORT:  return CCC_IR_TY_U16;
        case C89_TY_INT:
        case C89_TY_ENUM:    return CCC_IR_TY_I32;
        case C89_TY_UINT:    return CCC_IR_TY_U32;
        case C89_TY_LONG:    return CCC_IR_TY_I64;
        case C89_TY_ULONG:   return CCC_IR_TY_U64;
        case C89_TY_FLOAT:
        case C89_TY_DOUBLE:
        case C89_TY_LDOUBLE: return CCC_IR_TY_F64;
        case C89_TY_PTR:
        case C89_TY_ARRAY:
        case C89_TY_FUNC:
        case C89_TY_STRUCT:
        case C89_TY_UNION:   return CCC_IR_TY_PTR;
        default:             return CCC_IR_TY_I64;
    }
}

static int ir_ty_is_unsigned(utility_u32_t ty) {
    return (ty == (utility_u32_t)CCC_IR_TY_U8 ||
            ty == (utility_u32_t)CCC_IR_TY_U16 ||
            ty == (utility_u32_t)CCC_IR_TY_U32 ||
            ty == (utility_u32_t)CCC_IR_TY_U64 ||
            ty == (utility_u32_t)CCC_IR_TY_PTR);
}

const char *ccc_ir_type_name(utility_u32_t ty) {
    switch ((ccc_ir_type_t)ty) {
        case CCC_IR_TY_VOID: return "void";
        case CCC_IR_TY_I8:   return "i8";
        case CCC_IR_TY_U8:   return "u8";
        case CCC_IR_TY_I16:  return "i16";
        case CCC_IR_TY_U16:  return "u16";
        case CCC_IR_TY_I32:  return "i32";
        case CCC_IR_TY_U32:  return "u32";
        case CCC_IR_TY_I64:  return "i64";
        case CCC_IR_TY_U64:  return "u64";
        case CCC_IR_TY_F64:  return "f64";
        case CCC_IR_TY_PTR:  return "ptr";
        default:             return "i64";
    }
}

const char *ccc_ir_op_name(utility_u32_t op) {
    switch ((ccc_ir_op_t)op) {
        case CCC_IR_OP_NOP:        return "nop";
        case CCC_IR_OP_CONST_I64:  return "const_i64";
        case CCC_IR_OP_CONST_F64:  return "const_f64";
        case CCC_IR_OP_CONST_ADDR: return "const_addr";
        case CCC_IR_OP_COPY:       return "copy";
        case CCC_IR_OP_ADD:        return "add";
        case CCC_IR_OP_SUB:        return "sub";
        case CCC_IR_OP_MUL:        return "mul";
        case CCC_IR_OP_SDIV:       return "sdiv";
        case CCC_IR_OP_UDIV:       return "udiv";
        case CCC_IR_OP_SREM:       return "srem";
        case CCC_IR_OP_UREM:       return "urem";
        case CCC_IR_OP_AND:        return "and";
        case CCC_IR_OP_OR:         return "or";
        case CCC_IR_OP_XOR:        return "xor";
        case CCC_IR_OP_SHL:        return "shl";
        case CCC_IR_OP_SHR:        return "shr";
        case CCC_IR_OP_SAR:        return "sar";
        case CCC_IR_OP_NEG:        return "neg";
        case CCC_IR_OP_NOT:        return "not";
        case CCC_IR_OP_FADD:       return "fadd";
        case CCC_IR_OP_FSUB:       return "fsub";
        case CCC_IR_OP_FMUL:       return "fmul";
        case CCC_IR_OP_FDIV:       return "fdiv";
        case CCC_IR_OP_FNEG:       return "fneg";
        case CCC_IR_OP_I64_TO_F64: return "i64_to_f64";
        case CCC_IR_OP_F64_TO_I64: return "f64_to_i64";
        case CCC_IR_OP_CMP_EQ:     return "cmp_eq";
        case CCC_IR_OP_CMP_NE:     return "cmp_ne";
        case CCC_IR_OP_CMP_SLT:    return "cmp_slt";
        case CCC_IR_OP_CMP_SLE:    return "cmp_sle";
        case CCC_IR_OP_CMP_SGT:    return "cmp_sgt";
        case CCC_IR_OP_CMP_SGE:    return "cmp_sge";
        case CCC_IR_OP_CMP_ULT:    return "cmp_ult";
        case CCC_IR_OP_CMP_ULE:    return "cmp_ule";
        case CCC_IR_OP_CMP_UGT:    return "cmp_ugt";
        case CCC_IR_OP_CMP_UGE:    return "cmp_uge";
        case CCC_IR_OP_FCMP_EQ:    return "fcmp_eq";
        case CCC_IR_OP_FCMP_LT:    return "fcmp_lt";
        case CCC_IR_OP_FCMP_LE:    return "fcmp_le";
        case CCC_IR_OP_ALLOCA:     return "alloca";
        case CCC_IR_OP_LOAD:       return "load";
        case CCC_IR_OP_STORE:      return "store";
        case CCC_IR_OP_GEP:        return "gep";
        case CCC_IR_OP_CAST:       return "cast";
        case CCC_IR_OP_BR:         return "br";
        case CCC_IR_OP_CBR:        return "cbr";
        case CCC_IR_OP_CALL:       return "call";
        case CCC_IR_OP_RET:        return "ret";
        default:                   return "unknown";
    }
}

/* ============================================================================
 * Module Lifecycle & Builders
 * ============================================================================ */

utility_error_t ccc_ir_module_init(ccc_ir_module_t *mod) {
    if (!mod) return UTILITY_ERROR_INVALID_INPUT;
    memset(mod, 0, sizeof(*mod));
    if (utility_arena_init_heap(&mod->arena, 65536U, 0U) != UTILITY_SUCCESS) {
        return UTILITY_ERROR_MEMORY_ALLOCATION;
    }
    mod->initialized = 1;
    return UTILITY_SUCCESS;
}

void ccc_ir_module_destroy(ccc_ir_module_t *mod) {
    size_t i, j;
    if (!mod || !mod->initialized) return;
    for (i = 0U; i < mod->func_count; i++) {
        for (j = 0U; j < mod->funcs[i].block_count; j++) {
            free(mod->funcs[i].blocks[j].insts);
        }
        free(mod->funcs[i].blocks);
    }
    free(mod->funcs);
    for (i = 0U; i < mod->global_count; i++) {
        free(mod->globals[i].inits);
    }
    free(mod->globals);
    utility_arena_destroy(&mod->arena);
    memset(mod, 0, sizeof(*mod));
}

static ccc_ir_global_t *ir_add_global(ccc_ir_module_t *mod, const char *name) {
    ccc_ir_global_t *g;
    if (mod->global_count >= mod->global_cap) {
        size_t nc = (mod->global_cap == 0U) ? 16U : (mod->global_cap * 2U);
        ccc_ir_global_t *ng = (ccc_ir_global_t *)realloc(mod->globals, nc * sizeof(ccc_ir_global_t));
        if (!ng) return NULL;
        mod->globals = ng;
        mod->global_cap = nc;
    }
    g = &mod->globals[mod->global_count++];
    memset(g, 0, sizeof(*g));
    g->name = name;
    g->align = 1U;
    return g;
}

static int ir_global_push_init(ccc_ir_global_t *g, const ccc_ir_init_item_t *it) {
    if (!g || !it) return 0;
    if (g->init_count >= g->init_cap) {
        size_t nc = (g->init_cap == 0U) ? 8U : (g->init_cap * 2U);
        ccc_ir_init_item_t *ni = (ccc_ir_init_item_t *)realloc(g->inits, nc * sizeof(ccc_ir_init_item_t));
        if (!ni) return 0;
        g->inits = ni;
        g->init_cap = nc;
    }
    g->inits[g->init_count++] = *it;
    if (it->kind == (utility_u32_t)CCC_IR_INIT_PTR) {
        g->has_ptr_reloc = 1;
        g->is_rodata = 0; /* PIE lock: pointer-bearing globals MUST live in .data */
    }
    return 1;
}

static const char *ir_intern_string_lit(ccc_ir_module_t *mod, const char *data, size_t len) {
    char name_buf[32];
    char *gname;
    unsigned char *bytes;
    ccc_ir_global_t *g;

    utility_secure_snprintf(name_buf, sizeof(name_buf), ".Lstr.%lu",
                            (unsigned long)mod->str_counter++);
    gname = ir_arena_strdup(&mod->arena, name_buf, strlen(name_buf));
    bytes = (unsigned char *)ir_aalloc(&mod->arena, len + 1U);
    if (!gname || !bytes) return NULL;
    if (len > 0U && data) memcpy(bytes, data, len);
    bytes[len] = 0U;

    g = ir_add_global(mod, gname);
    if (!g) return NULL;
    g->size = (utility_u32_t)(len + 1U);
    g->align = 1U;
    g->is_static = 1;
    g->is_rodata = 1;
    g->raw_bytes = bytes;
    g->raw_len = len + 1U;
    return gname;
}

static ccc_ir_func_t *ir_add_func(ccc_ir_module_t *mod, const char *name,
                                  utility_u32_t ret_ty, int is_static) {
    ccc_ir_func_t *fn;
    if (mod->func_count >= mod->func_cap) {
        size_t nc = (mod->func_cap == 0U) ? 8U : (mod->func_cap * 2U);
        ccc_ir_func_t *nf = (ccc_ir_func_t *)realloc(mod->funcs, nc * sizeof(ccc_ir_func_t));
        if (!nf) return NULL;
        mod->funcs = nf;
        mod->func_cap = nc;
    }
    fn = &mod->funcs[mod->func_count++];
    memset(fn, 0, sizeof(*fn));
    fn->name = name;
    fn->ret_ty = ret_ty;
    fn->is_static = is_static;
    fn->next_vreg = 1U;
    return fn;
}

static utility_u32_t ir_new_bb(ccc_ir_func_t *fn, utility_arena_t *arena, const char *prefix) {
    ccc_ir_bb_t *bb;
    char lbuf[48];
    utility_u32_t id;

    if (fn->block_count >= fn->block_cap) {
        size_t nc = (fn->block_cap == 0U) ? 8U : (fn->block_cap * 2U);
        ccc_ir_bb_t *nb = (ccc_ir_bb_t *)realloc(fn->blocks, nc * sizeof(ccc_ir_bb_t));
        if (!nb) return CCC_IR_BB_NONE;
        fn->blocks = nb;
        fn->block_cap = nc;
    }
    id = (utility_u32_t)fn->block_count++;
    bb = &fn->blocks[id];
    memset(bb, 0, sizeof(*bb));
    bb->id = id;
    utility_secure_snprintf(lbuf, sizeof(lbuf), "%s_%lu",
                            prefix ? prefix : "bb", (unsigned long)id);
    bb->label = ir_arena_strdup(arena, lbuf, strlen(lbuf));
    return id;
}

static int ir_bb_terminated(const ccc_ir_func_t *fn, utility_u32_t bb_id) {
    const ccc_ir_bb_t *bb;
    utility_u32_t op;
    if (!fn || bb_id >= fn->block_count) return 1;
    bb = &fn->blocks[bb_id];
    if (bb->inst_count == 0U) return 0;
    op = bb->insts[bb->inst_count - 1U].op;
    return (op == (utility_u32_t)CCC_IR_OP_BR ||
            op == (utility_u32_t)CCC_IR_OP_CBR ||
            op == (utility_u32_t)CCC_IR_OP_RET);
}

static ccc_ir_inst_t *ir_emit(ccc_ir_func_t *fn, utility_u32_t bb_id, const ccc_ir_inst_t *in) {
    ccc_ir_bb_t *bb;
    if (!fn || !in || bb_id >= fn->block_count) return NULL;
    bb = &fn->blocks[bb_id];
    if (bb->inst_count >= bb->inst_cap) {
        size_t nc = (bb->inst_cap == 0U) ? 16U : (bb->inst_cap * 2U);
        ccc_ir_inst_t *ni = (ccc_ir_inst_t *)realloc(bb->insts, nc * sizeof(ccc_ir_inst_t));
        if (!ni) return NULL;
        bb->insts = ni;
        bb->inst_cap = nc;
    }
    bb->insts[bb->inst_count] = *in;
    return &bb->insts[bb->inst_count++];
}

/* ============================================================================
 * Lowering Context
 * ============================================================================ */

#define IR_MAX_LOCALS    256U
#define IR_MAX_LABELS    128U
#define IR_MAX_LOOPS     32U
#define IR_MAX_SW_CASES  128U

typedef struct {
    utility_sym_id_t  sym_id;
    utility_u32_t     slot_vreg; /* alloca pointer vreg */
    ccc_c89_type_t   *type;
    int               scope_depth;
} ir_local_t;

typedef struct {
    utility_sym_id_t  sym_id;
    utility_u32_t     bb_id;
} ir_label_map_t;

typedef struct {
    utility_i64_t  val;
    utility_u32_t  bb_id;
} ir_sw_case_t;

typedef struct {
    ir_sw_case_t   cases[IR_MAX_SW_CASES];
    size_t         case_count;
    utility_u32_t  default_bb;
    utility_u32_t  break_bb;
} ir_switch_rec_t;

typedef struct {
    ccc_ir_module_t       *mod;
    const ccc_c89_ctx_t   *c89;
    utility_diag_bag_t    *diag;
    ccc_ir_func_t         *fn;
    utility_u32_t          cur_bb;
    ir_local_t             locals[IR_MAX_LOCALS];
    size_t                 local_count;
    int                    scope_depth;
    ir_label_map_t         labels[IR_MAX_LABELS];
    size_t                 label_count;
    utility_u32_t          break_stack[IR_MAX_LOOPS];
    utility_u32_t          cont_stack[IR_MAX_LOOPS];
    size_t                 break_depth;
    size_t                 cont_depth;
    ir_switch_rec_t       *active_sw;
    int                    had_error;
} ir_lower_ctx_t;

static utility_u32_t l_emit_const_i64(ir_lower_ctx_t *lc, utility_u32_t ty, utility_i64_t val) {
    ccc_ir_inst_t ins;
    utility_u32_t dst = lc->fn->next_vreg++;
    memset(&ins, 0, sizeof(ins));
    ins.op = (utility_u32_t)CCC_IR_OP_CONST_I64;
    ins.ty = ty;
    ins.dst = dst;
    ins.imm_i64 = val;
    (void)ir_emit(lc->fn, lc->cur_bb, &ins);
    return dst;
}

static utility_u32_t l_emit_const_f64(ir_lower_ctx_t *lc, double val) {
    ccc_ir_inst_t ins;
    utility_u32_t dst = lc->fn->next_vreg++;
    memset(&ins, 0, sizeof(ins));
    ins.op = (utility_u32_t)CCC_IR_OP_CONST_F64;
    ins.ty = (utility_u32_t)CCC_IR_TY_F64;
    ins.dst = dst;
    ins.imm_f64 = val;
    (void)ir_emit(lc->fn, lc->cur_bb, &ins);
    return dst;
}

static utility_u32_t l_emit_const_addr(ir_lower_ctx_t *lc, const char *sym) {
    ccc_ir_inst_t ins;
    utility_u32_t dst = lc->fn->next_vreg++;
    memset(&ins, 0, sizeof(ins));
    ins.op = (utility_u32_t)CCC_IR_OP_CONST_ADDR;
    ins.ty = (utility_u32_t)CCC_IR_TY_PTR;
    ins.dst = dst;
    ins.sym_name = sym;
    (void)ir_emit(lc->fn, lc->cur_bb, &ins);
    return dst;
}

static utility_u32_t l_emit_bin(ir_lower_ctx_t *lc, ccc_ir_op_t op, utility_u32_t ty,
                                utility_u32_t s1, utility_u32_t s2) {
    ccc_ir_inst_t ins;
    utility_u32_t dst = lc->fn->next_vreg++;
    memset(&ins, 0, sizeof(ins));
    ins.op = (utility_u32_t)op;
    ins.ty = ty;
    ins.dst = dst;
    ins.src1 = s1;
    ins.src2 = s2;
    (void)ir_emit(lc->fn, lc->cur_bb, &ins);
    return dst;
}

static utility_u32_t l_emit_un(ir_lower_ctx_t *lc, ccc_ir_op_t op, utility_u32_t ty,
                               utility_u32_t s1) {
    ccc_ir_inst_t ins;
    utility_u32_t dst = lc->fn->next_vreg++;
    memset(&ins, 0, sizeof(ins));
    ins.op = (utility_u32_t)op;
    ins.ty = ty;
    ins.dst = dst;
    ins.src1 = s1;
    (void)ir_emit(lc->fn, lc->cur_bb, &ins);
    return dst;
}

static utility_u32_t l_emit_load(ir_lower_ctx_t *lc, utility_u32_t ty, utility_u32_t addr) {
    ccc_ir_inst_t ins;
    utility_u32_t dst = lc->fn->next_vreg++;
    memset(&ins, 0, sizeof(ins));
    ins.op = (utility_u32_t)CCC_IR_OP_LOAD;
    ins.ty = ty;
    ins.dst = dst;
    ins.src1 = addr;
    (void)ir_emit(lc->fn, lc->cur_bb, &ins);
    return dst;
}

static void l_emit_store(ir_lower_ctx_t *lc, utility_u32_t ty, utility_u32_t addr, utility_u32_t val) {
    ccc_ir_inst_t ins;
    memset(&ins, 0, sizeof(ins));
    ins.op = (utility_u32_t)CCC_IR_OP_STORE;
    ins.ty = ty;
    ins.src1 = addr;
    ins.src2 = val;
    (void)ir_emit(lc->fn, lc->cur_bb, &ins);
}

static void l_emit_br(ir_lower_ctx_t *lc, utility_u32_t target_bb) {
    ccc_ir_inst_t ins;
    if (ir_bb_terminated(lc->fn, lc->cur_bb)) return;
    memset(&ins, 0, sizeof(ins));
    ins.op = (utility_u32_t)CCC_IR_OP_BR;
    ins.bb_true = target_bb;
    (void)ir_emit(lc->fn, lc->cur_bb, &ins);
}

static void l_emit_cbr(ir_lower_ctx_t *lc, utility_u32_t cond,
                       utility_u32_t t_bb, utility_u32_t f_bb) {
    ccc_ir_inst_t ins;
    if (ir_bb_terminated(lc->fn, lc->cur_bb)) return;
    memset(&ins, 0, sizeof(ins));
    ins.op = (utility_u32_t)CCC_IR_OP_CBR;
    ins.src1 = cond;
    ins.bb_true = t_bb;
    ins.bb_false = f_bb;
    (void)ir_emit(lc->fn, lc->cur_bb, &ins);
}

static utility_u32_t l_emit_alloca(ir_lower_ctx_t *lc, size_t size, size_t align) {
    ccc_ir_inst_t ins;
    utility_u32_t dst = lc->fn->next_vreg++;
    memset(&ins, 0, sizeof(ins));
    ins.op = (utility_u32_t)CCC_IR_OP_ALLOCA;
    ins.ty = (utility_u32_t)CCC_IR_TY_PTR;
    ins.dst = dst;
    ins.imm_i64 = (utility_i64_t)((size == 0U) ? 8U : size);
    ins.aux_u32 = (utility_u32_t)((align == 0U) ? 8U : align);
    /* Always emit alloca in entry block (bb 0) so stack frame is static */
    (void)ir_emit(lc->fn, 0U, &ins);
    return dst;
}

static utility_u32_t l_emit_cast(ir_lower_ctx_t *lc, utility_u32_t dst_ty,
                                 utility_u32_t src_ty, utility_u32_t val) {
    ccc_ir_inst_t ins;
    utility_u32_t dst;
    if (dst_ty == src_ty) return val;
    if (dst_ty == (utility_u32_t)CCC_IR_TY_F64 && src_ty != (utility_u32_t)CCC_IR_TY_F64) {
        return l_emit_un(lc, CCC_IR_OP_I64_TO_F64, (utility_u32_t)CCC_IR_TY_F64, val);
    }
    if (dst_ty != (utility_u32_t)CCC_IR_TY_F64 && src_ty == (utility_u32_t)CCC_IR_TY_F64) {
        return l_emit_un(lc, CCC_IR_OP_F64_TO_I64, dst_ty, val);
    }
    dst = lc->fn->next_vreg++;
    memset(&ins, 0, sizeof(ins));
    ins.op = (utility_u32_t)CCC_IR_OP_CAST;
    ins.ty = dst_ty;
    ins.dst = dst;
    ins.src1 = val;
    ins.aux_u32 = src_ty;
    (void)ir_emit(lc->fn, lc->cur_bb, &ins);
    return dst;
}

static ir_local_t *l_find_local(ir_lower_ctx_t *lc, utility_sym_id_t id) {
    size_t i;
    for (i = lc->local_count; i > 0U; i--) {
        if (lc->locals[i - 1U].sym_id == id) return &lc->locals[i - 1U];
    }
    return NULL;
}

static ir_local_t *l_add_local(ir_lower_ctx_t *lc, utility_sym_id_t id,
                               utility_u32_t slot, ccc_c89_type_t *ty) {
    ir_local_t *loc;
    if (lc->local_count >= IR_MAX_LOCALS) return NULL;
    loc = &lc->locals[lc->local_count++];
    loc->sym_id = id;
    loc->slot_vreg = slot;
    loc->type = ty;
    loc->scope_depth = lc->scope_depth;
    return loc;
}

static utility_u32_t l_get_or_create_label_bb(ir_lower_ctx_t *lc, utility_sym_id_t id) {
    size_t i;
    for (i = 0U; i < lc->label_count; i++) {
        if (lc->labels[i].sym_id == id) return lc->labels[i].bb_id;
    }
    if (lc->label_count < IR_MAX_LABELS) {
        utility_u32_t bb = ir_new_bb(lc->fn, &lc->mod->arena, "lbl");
        lc->labels[lc->label_count].sym_id = id;
        lc->labels[lc->label_count].bb_id = bb;
        lc->label_count++;
        return bb;
    }
    return CCC_IR_BB_NONE;
}

/* Forward declarations */
static utility_u32_t l_lower_expr(ir_lower_ctx_t *lc, const ccc_c89_ast_t *e, utility_u32_t *out_ty);
static utility_u32_t l_lower_addr(ir_lower_ctx_t *lc, const ccc_c89_ast_t *e);
static void l_lower_stmt(ir_lower_ctx_t *lc, const ccc_c89_ast_t *st);

/* ============================================================================
 * Lvalue Address Lowering
 * ============================================================================ */

static utility_u32_t l_lower_addr(ir_lower_ctx_t *lc, const ccc_c89_ast_t *e) {
    if (!e) return l_emit_const_i64(lc, (utility_u32_t)CCC_IR_TY_PTR, 0L);

    if (e->kind == C89_AST_IDENT) {
        ir_local_t *loc = l_find_local(lc, e->name_id);
        if (loc) return loc->slot_vreg;
        {
            const char *gname = ir_sym_to_cstr(&lc->mod->arena, lc->c89->intern, e->name_id);
            return l_emit_const_addr(lc, gname ? gname : "_unknown");
        }
    }
    if (e->kind == C89_AST_UNARY && utility_slice_eq_cstr(e->op, "*")) {
        utility_u32_t pt = 0U;
        return l_lower_expr(lc, e->a, &pt);
    }
    if (e->kind == C89_AST_INDEX) {
        utility_u32_t bt = 0U, it = 0U;
        utility_u32_t base = l_lower_expr(lc, e->a, &bt);
        utility_u32_t idx = l_lower_expr(lc, e->b, &it);
        size_t esz = (e->type && e->type->size > 0U) ? e->type->size : 1U;
        utility_u32_t idx64 = l_emit_cast(lc, (utility_u32_t)CCC_IR_TY_I64, it, idx);
        utility_u32_t scaled = idx64;
        if (esz > 1U) {
            utility_u32_t csz = l_emit_const_i64(lc, (utility_u32_t)CCC_IR_TY_I64, (utility_i64_t)esz);
            scaled = l_emit_bin(lc, CCC_IR_OP_MUL, (utility_u32_t)CCC_IR_TY_I64, idx64, csz);
        }
        return l_emit_bin(lc, CCC_IR_OP_ADD, (utility_u32_t)CCC_IR_TY_PTR, base, scaled);
    }
    if (e->kind == C89_AST_MEMBER) {
        int is_arrow = utility_slice_eq_cstr(e->op, "->");
        utility_u32_t base_addr;
        ccc_c89_type_t *rec = NULL;
        size_t off = 0U;
        ccc_ir_inst_t ins;
        utility_u32_t dst;

        if (is_arrow) {
            utility_u32_t bt = 0U;
            base_addr = l_lower_expr(lc, e->a, &bt);
            if (e->a && e->a->type && e->a->type->kind == C89_TY_PTR) rec = e->a->type->base;
        } else {
            base_addr = l_lower_addr(lc, e->a);
            if (e->a) rec = e->a->type;
        }
        if (rec && (rec->kind == C89_TY_STRUCT || rec->kind == C89_TY_UNION)) {
            const ccc_c89_field_t *fld = ccc_c89_type_find_field(rec, e->name_id);
            if (fld) off = fld->byte_offset;
        }
        if (off == 0U) return base_addr;
        dst = lc->fn->next_vreg++;
        memset(&ins, 0, sizeof(ins));
        ins.op = (utility_u32_t)CCC_IR_OP_GEP;
        ins.ty = (utility_u32_t)CCC_IR_TY_PTR;
        ins.dst = dst;
        ins.src1 = base_addr;
        ins.imm_i64 = (utility_i64_t)off;
        (void)ir_emit(lc->fn, lc->cur_bb, &ins);
        return dst;
    }
    {
        utility_u32_t dummy = 0U;
        return l_lower_expr(lc, e, &dummy);
    }
}

/* ============================================================================
 * Expression Lowering
 * ============================================================================ */

static utility_u32_t l_lower_expr(ir_lower_ctx_t *lc, const ccc_c89_ast_t *e, utility_u32_t *out_ty) {
    utility_u32_t rty;
    if (!e) {
        if (out_ty) *out_ty = (utility_u32_t)CCC_IR_TY_I32;
        return l_emit_const_i64(lc, (utility_u32_t)CCC_IR_TY_I32, 0L);
    }

    rty = (utility_u32_t)ccc_ir_type_from_c89(e->type);

    switch (e->kind) {
        case C89_AST_INT_LIT:
        case C89_AST_SIZEOF: {
            utility_i64_t v = e->ice_unsigned ? (utility_i64_t)e->ice_u64 : e->ice_i64;
            if (out_ty) *out_ty = rty;
            return l_emit_const_i64(lc, rty, v);
        }

        case C89_AST_FLOAT_LIT:
            if (out_ty) *out_ty = (utility_u32_t)CCC_IR_TY_F64;
            return l_emit_const_f64(lc, e->fval);

        case C89_AST_STR_LIT: {
            const char *sname = ir_intern_string_lit(lc->mod, e->op.data, e->op.len);
            if (out_ty) *out_ty = (utility_u32_t)CCC_IR_TY_PTR;
            return l_emit_const_addr(lc, sname ? sname : ".Lstr.0");
        }

        case C89_AST_IDENT: {
            ir_local_t *loc;
            if (e->is_ice) {
                if (out_ty) *out_ty = rty;
                return l_emit_const_i64(lc, rty, e->ice_i64);
            }
            loc = l_find_local(lc, e->name_id);
            if (loc) {
                if (e->type && (e->type->kind == C89_TY_ARRAY ||
                                e->type->kind == C89_TY_STRUCT ||
                                e->type->kind == C89_TY_UNION)) {
                    if (out_ty) *out_ty = (utility_u32_t)CCC_IR_TY_PTR;
                    return loc->slot_vreg;
                }
                if (out_ty) *out_ty = rty;
                return l_emit_load(lc, rty, loc->slot_vreg);
            }
            {
                const char *gname = ir_sym_to_cstr(&lc->mod->arena, lc->c89->intern, e->name_id);
                utility_u32_t addr = l_emit_const_addr(lc, gname ? gname : "_unknown");
                if (e->type && (e->type->kind == C89_TY_FUNC ||
                                e->type->kind == C89_TY_ARRAY ||
                                e->type->kind == C89_TY_STRUCT ||
                                e->type->kind == C89_TY_UNION)) {
                    if (out_ty) *out_ty = (utility_u32_t)CCC_IR_TY_PTR;
                    return addr;
                }
                if (out_ty) *out_ty = rty;
                return l_emit_load(lc, rty, addr);
            }
        }

        case C89_AST_CAST: {
            utility_u32_t st = 0U;
            utility_u32_t v = l_lower_expr(lc, e->a, &st);
            if (rty == (utility_u32_t)CCC_IR_TY_VOID) {
                if (out_ty) *out_ty = (utility_u32_t)CCC_IR_TY_VOID;
                return CCC_IR_VREG_NONE;
            }
            if (out_ty) *out_ty = rty;
            return l_emit_cast(lc, rty, st, v);
        }

        case C89_AST_UNARY: {
            if (utility_slice_eq_cstr(e->op, "&")) {
                if (out_ty) *out_ty = (utility_u32_t)CCC_IR_TY_PTR;
                return l_lower_addr(lc, e->a);
            }
            if (utility_slice_eq_cstr(e->op, "*")) {
                utility_u32_t pt = 0U;
                utility_u32_t addr = l_lower_expr(lc, e->a, &pt);
                if (e->type && (e->type->kind == C89_TY_ARRAY ||
                                e->type->kind == C89_TY_STRUCT ||
                                e->type->kind == C89_TY_UNION ||
                                e->type->kind == C89_TY_FUNC)) {
                    if (out_ty) *out_ty = (utility_u32_t)CCC_IR_TY_PTR;
                    return addr;
                }
                if (out_ty) *out_ty = rty;
                return l_emit_load(lc, rty, addr);
            }
            if (utility_slice_eq_cstr(e->op, "++") || utility_slice_eq_cstr(e->op, "--")) {
                int is_inc = utility_slice_eq_cstr(e->op, "++");
                int is_prefix = (e->is_lvalue == 0 && e->a && e->line == e->a->line && e->col < e->a->col);
                utility_u32_t addr = l_lower_addr(lc, e->a);
                utility_u32_t oldv = l_emit_load(lc, rty, addr);
                utility_i64_t step = 1L;
                utility_u32_t cstep, newv;
                if (e->type && e->type->kind == C89_TY_PTR && e->type->base && e->type->base->size > 0U) {
                    step = (utility_i64_t)e->type->base->size;
                }
                cstep = l_emit_const_i64(lc, rty, step);
                newv = l_emit_bin(lc, is_inc ? CCC_IR_OP_ADD : CCC_IR_OP_SUB, rty, oldv, cstep);
                l_emit_store(lc, rty, addr, newv);
                if (out_ty) *out_ty = rty;
                return is_prefix ? newv : oldv;
            }
            {
                utility_u32_t st = 0U;
                utility_u32_t v = l_lower_expr(lc, e->a, &st);
                if (utility_slice_eq_cstr(e->op, "+")) {
                    if (out_ty) *out_ty = st;
                    return v;
                }
                if (utility_slice_eq_cstr(e->op, "-")) {
                    if (st == (utility_u32_t)CCC_IR_TY_F64) {
                        if (out_ty) *out_ty = (utility_u32_t)CCC_IR_TY_F64;
                        return l_emit_un(lc, CCC_IR_OP_FNEG, (utility_u32_t)CCC_IR_TY_F64, v);
                    }
                    if (out_ty) *out_ty = rty;
                    return l_emit_un(lc, CCC_IR_OP_NEG, rty, l_emit_cast(lc, rty, st, v));
                }
                if (utility_slice_eq_cstr(e->op, "~")) {
                    if (out_ty) *out_ty = rty;
                    return l_emit_un(lc, CCC_IR_OP_NOT, rty, l_emit_cast(lc, rty, st, v));
                }
                if (utility_slice_eq_cstr(e->op, "!")) {
                    utility_u32_t z = l_emit_const_i64(lc, st, 0L);
                    if (out_ty) *out_ty = (utility_u32_t)CCC_IR_TY_I32;
                    return l_emit_bin(lc, CCC_IR_OP_CMP_EQ, (utility_u32_t)CCC_IR_TY_I32, v, z);
                }
                if (out_ty) *out_ty = st;
                return v;
            }
        }

        case C89_AST_INDEX:
        case C89_AST_MEMBER: {
            utility_u32_t addr = l_lower_addr(lc, e);
            if (e->type && (e->type->kind == C89_TY_ARRAY ||
                            e->type->kind == C89_TY_STRUCT ||
                            e->type->kind == C89_TY_UNION)) {
                if (out_ty) *out_ty = (utility_u32_t)CCC_IR_TY_PTR;
                return addr;
            }
            if (out_ty) *out_ty = rty;
            return l_emit_load(lc, rty, addr);
        }

        case C89_AST_TERNARY: {
            utility_u32_t ct = 0U, tt = 0U, ft = 0U;
            utility_u32_t cond = l_lower_expr(lc, e->a, &ct);
            utility_u32_t t_bb = ir_new_bb(lc->fn, &lc->mod->arena, "tern_t");
            utility_u32_t f_bb = ir_new_bb(lc->fn, &lc->mod->arena, "tern_f");
            utility_u32_t m_bb = ir_new_bb(lc->fn, &lc->mod->arena, "tern_m");
            utility_u32_t res_slot = (rty != (utility_u32_t)CCC_IR_TY_VOID) ? l_emit_alloca(lc, 8U, 8U) : CCC_IR_VREG_NONE;
            utility_u32_t tv, fv;

            l_emit_cbr(lc, cond, t_bb, f_bb);
            lc->cur_bb = t_bb;
            tv = l_lower_expr(lc, e->b, &tt);
            if (res_slot != CCC_IR_VREG_NONE) l_emit_store(lc, rty, res_slot, l_emit_cast(lc, rty, tt, tv));
            l_emit_br(lc, m_bb);

            lc->cur_bb = f_bb;
            fv = l_lower_expr(lc, e->c, &ft);
            if (res_slot != CCC_IR_VREG_NONE) l_emit_store(lc, rty, res_slot, l_emit_cast(lc, rty, ft, fv));
            l_emit_br(lc, m_bb);

            lc->cur_bb = m_bb;
            if (out_ty) *out_ty = rty;
            return (res_slot != CCC_IR_VREG_NONE) ? l_emit_load(lc, rty, res_slot) : CCC_IR_VREG_NONE;
        }

        case C89_AST_BINARY: {
            /* Short-circuit && and || */
            if (utility_slice_eq_cstr(e->op, "&&") || utility_slice_eq_cstr(e->op, "||")) {
                int is_and = utility_slice_eq_cstr(e->op, "&&");
                utility_u32_t res_slot = l_emit_alloca(lc, 4U, 4U);
                utility_u32_t lt = 0U, rt = 0U;
                utility_u32_t lv = l_lower_expr(lc, e->a, &lt);
                utility_u32_t rhs_bb = ir_new_bb(lc->fn, &lc->mod->arena, is_and ? "and_r" : "or_r");
                utility_u32_t sc_bb  = ir_new_bb(lc->fn, &lc->mod->arena, is_and ? "and_f" : "or_t");
                utility_u32_t end_bb = ir_new_bb(lc->fn, &lc->mod->arena, "log_end");
                utility_u32_t rv, nz;

                if (is_and) {
                    l_emit_cbr(lc, lv, rhs_bb, sc_bb);
                } else {
                    l_emit_cbr(lc, lv, sc_bb, rhs_bb);
                }
                lc->cur_bb = sc_bb;
                l_emit_store(lc, (utility_u32_t)CCC_IR_TY_I32, res_slot,
                             l_emit_const_i64(lc, (utility_u32_t)CCC_IR_TY_I32, is_and ? 0L : 1L));
                l_emit_br(lc, end_bb);

                lc->cur_bb = rhs_bb;
                rv = l_lower_expr(lc, e->b, &rt);
                nz = l_emit_bin(lc, CCC_IR_OP_CMP_NE, (utility_u32_t)CCC_IR_TY_I32,
                                rv, l_emit_const_i64(lc, rt, 0L));
                l_emit_store(lc, (utility_u32_t)CCC_IR_TY_I32, res_slot, nz);
                l_emit_br(lc, end_bb);

                lc->cur_bb = end_bb;
                if (out_ty) *out_ty = (utility_u32_t)CCC_IR_TY_I32;
                return l_emit_load(lc, (utility_u32_t)CCC_IR_TY_I32, res_slot);
            }

            /* Comma operator */
            if (utility_slice_eq_cstr(e->op, ",")) {
                utility_u32_t lt = 0U;
                (void)l_lower_expr(lc, e->a, &lt);
                return l_lower_expr(lc, e->b, out_ty);
            }

            /* Simple assignment `=` */
            if (utility_slice_eq_cstr(e->op, "=")) {
                utility_u32_t addr = l_lower_addr(lc, e->a);
                utility_u32_t rt = 0U;
                utility_u32_t rv = l_lower_expr(lc, e->b, &rt);
                utility_u32_t cv = l_emit_cast(lc, rty, rt, rv);
                l_emit_store(lc, rty, addr, cv);
                if (out_ty) *out_ty = rty;
                return cv;
            }

            /* Compound assignment (+=, -=, *=, /=, %=, &=, |=, ^=, <<=, >>=) */
            if (e->op.len >= 2U && e->op.data[e->op.len - 1U] == '=' &&
                !utility_slice_eq_cstr(e->op, "==") && !utility_slice_eq_cstr(e->op, "!=") &&
                !utility_slice_eq_cstr(e->op, "<=") && !utility_slice_eq_cstr(e->op, ">=")) {
                utility_u32_t addr = l_lower_addr(lc, e->a);
                utility_u32_t lv = l_emit_load(lc, rty, addr);
                utility_u32_t rt = 0U;
                utility_u32_t rv = l_lower_expr(lc, e->b, &rt);
                utility_u32_t cv = l_emit_cast(lc, rty, rt, rv);
                ccc_ir_op_t op = CCC_IR_OP_ADD;
                int uns = ir_ty_is_unsigned(rty);
                int isf = (rty == (utility_u32_t)CCC_IR_TY_F64);
                utility_u32_t nv;

                if (utility_slice_eq_cstr(e->op, "+="))      op = isf ? CCC_IR_OP_FADD : CCC_IR_OP_ADD;
                else if (utility_slice_eq_cstr(e->op, "-=")) op = isf ? CCC_IR_OP_FSUB : CCC_IR_OP_SUB;
                else if (utility_slice_eq_cstr(e->op, "*=")) op = isf ? CCC_IR_OP_FMUL : CCC_IR_OP_MUL;
                else if (utility_slice_eq_cstr(e->op, "/=")) op = isf ? CCC_IR_OP_FDIV : (uns ? CCC_IR_OP_UDIV : CCC_IR_OP_SDIV);
                else if (utility_slice_eq_cstr(e->op, "%=")) op = uns ? CCC_IR_OP_UREM : CCC_IR_OP_SREM;
                else if (utility_slice_eq_cstr(e->op, "&=")) op = CCC_IR_OP_AND;
                else if (utility_slice_eq_cstr(e->op, "|=")) op = CCC_IR_OP_OR;
                else if (utility_slice_eq_cstr(e->op, "^=")) op = CCC_IR_OP_XOR;
                else if (utility_slice_eq_cstr(e->op, "<<=")) op = CCC_IR_OP_SHL;
                else if (utility_slice_eq_cstr(e->op, ">>=")) op = uns ? CCC_IR_OP_SHR : CCC_IR_OP_SAR;

                nv = l_emit_bin(lc, op, rty, lv, cv);
                l_emit_store(lc, rty, addr, nv);
                if (out_ty) *out_ty = rty;
                return nv;
            }

            /* Standard binary ops */
            {
                utility_u32_t lt = 0U, rt = 0U;
                utility_u32_t lv = l_lower_expr(lc, e->a, &lt);
                utility_u32_t rv = l_lower_expr(lc, e->b, &rt);
                int is_cmp = (utility_slice_eq_cstr(e->op, "==") || utility_slice_eq_cstr(e->op, "!=") ||
                              utility_slice_eq_cstr(e->op, "<")  || utility_slice_eq_cstr(e->op, "<=") ||
                              utility_slice_eq_cstr(e->op, ">")  || utility_slice_eq_cstr(e->op, ">="));
                utility_u32_t op_ty = is_cmp ? ((lt == (utility_u32_t)CCC_IR_TY_F64 || rt == (utility_u32_t)CCC_IR_TY_F64)
                                                ? (utility_u32_t)CCC_IR_TY_F64
                                                : ((lt == (utility_u32_t)CCC_IR_TY_PTR || rt == (utility_u32_t)CCC_IR_TY_PTR)
                                                   ? (utility_u32_t)CCC_IR_TY_PTR
                                                   : ((lt >= rt) ? lt : rt)))
                                             : rty;
                int uns = ir_ty_is_unsigned(op_ty);
                int isf = (op_ty == (utility_u32_t)CCC_IR_TY_F64);
                ccc_ir_op_t op = CCC_IR_OP_ADD;

                /* Pointer arithmetic scaling */
                if (!is_cmp && e->a && e->a->type && e->a->type->kind == C89_TY_PTR &&
                    e->a->type->base && e->a->type->base->size > 1U &&
                    (utility_slice_eq_cstr(e->op, "+") || utility_slice_eq_cstr(e->op, "-")) &&
                    (!e->b || !e->b->type || e->b->type->kind != C89_TY_PTR)) {
                    utility_u32_t r64 = l_emit_cast(lc, (utility_u32_t)CCC_IR_TY_I64, rt, rv);
                    utility_u32_t csz = l_emit_const_i64(lc, (utility_u32_t)CCC_IR_TY_I64, (utility_i64_t)e->a->type->base->size);
                    rv = l_emit_bin(lc, CCC_IR_OP_MUL, (utility_u32_t)CCC_IR_TY_I64, r64, csz);
                    rt = (utility_u32_t)CCC_IR_TY_I64;
                }

                lv = l_emit_cast(lc, op_ty, lt, lv);
                rv = l_emit_cast(lc, op_ty, rt, rv);

                if (utility_slice_eq_cstr(e->op, "+"))       op = isf ? CCC_IR_OP_FADD : CCC_IR_OP_ADD;
                else if (utility_slice_eq_cstr(e->op, "-"))  op = isf ? CCC_IR_OP_FSUB : CCC_IR_OP_SUB;
                else if (utility_slice_eq_cstr(e->op, "*"))  op = isf ? CCC_IR_OP_FMUL : CCC_IR_OP_MUL;
                else if (utility_slice_eq_cstr(e->op, "/"))  op = isf ? CCC_IR_OP_FDIV : (uns ? CCC_IR_OP_UDIV : CCC_IR_OP_SDIV);
                else if (utility_slice_eq_cstr(e->op, "%"))  op = uns ? CCC_IR_OP_UREM : CCC_IR_OP_SREM;
                else if (utility_slice_eq_cstr(e->op, "&"))  op = CCC_IR_OP_AND;
                else if (utility_slice_eq_cstr(e->op, "|"))  op = CCC_IR_OP_OR;
                else if (utility_slice_eq_cstr(e->op, "^"))  op = CCC_IR_OP_XOR;
                else if (utility_slice_eq_cstr(e->op, "<<")) op = CCC_IR_OP_SHL;
                else if (utility_slice_eq_cstr(e->op, ">>")) op = uns ? CCC_IR_OP_SHR : CCC_IR_OP_SAR;
                else if (utility_slice_eq_cstr(e->op, "==")) op = isf ? CCC_IR_OP_FCMP_EQ : CCC_IR_OP_CMP_EQ;
                else if (utility_slice_eq_cstr(e->op, "!=")) op = CCC_IR_OP_CMP_NE;
                else if (utility_slice_eq_cstr(e->op, "<"))  op = isf ? CCC_IR_OP_FCMP_LT : (uns ? CCC_IR_OP_CMP_ULT : CCC_IR_OP_CMP_SLT);
                else if (utility_slice_eq_cstr(e->op, "<=")) op = isf ? CCC_IR_OP_FCMP_LE : (uns ? CCC_IR_OP_CMP_ULE : CCC_IR_OP_CMP_SLE);
                else if (utility_slice_eq_cstr(e->op, ">"))  op = uns ? CCC_IR_OP_CMP_UGT : CCC_IR_OP_CMP_SGT;
                else if (utility_slice_eq_cstr(e->op, ">=")) op = uns ? CCC_IR_OP_CMP_UGE : CCC_IR_OP_CMP_SGE;

                if (out_ty) *out_ty = is_cmp ? (utility_u32_t)CCC_IR_TY_I32 : rty;
                {
                    utility_u32_t res = l_emit_bin(lc, op, is_cmp ? (utility_u32_t)CCC_IR_TY_I32 : op_ty, lv, rv);
                    /* Pointer subtraction scaling */
                    if (utility_slice_eq_cstr(e->op, "-") &&
                        e->a && e->a->type && e->a->type->kind == C89_TY_PTR &&
                        e->b && e->b->type && e->b->type->kind == C89_TY_PTR &&
                        e->a->type->base && e->a->type->base->size > 1U) {
                        utility_u32_t csz = l_emit_const_i64(lc, (utility_u32_t)CCC_IR_TY_I64, (utility_i64_t)e->a->type->base->size);
                        res = l_emit_bin(lc, CCC_IR_OP_SDIV, (utility_u32_t)CCC_IR_TY_I64, res, csz);
                    }
                    return res;
                }
            }
        }

        case C89_AST_CALL: {
            utility_u32_t args[CCC_IR_MAX_CALL_ARGS];
            utility_u32_t argc = 0U;
            const ccc_c89_ast_t *a;
            ccc_ir_inst_t ins;
            utility_u32_t dst = (rty != (utility_u32_t)CCC_IR_TY_VOID) ? (lc->fn->next_vreg++) : CCC_IR_VREG_NONE;

            for (a = e->b; a != NULL && argc < CCC_IR_MAX_CALL_ARGS; a = a->next) {
                utility_u32_t at = 0U;
                args[argc++] = l_lower_expr(lc, a, &at);
            }

            memset(&ins, 0, sizeof(ins));
            ins.op = (utility_u32_t)CCC_IR_OP_CALL;
            ins.ty = rty;
            ins.dst = dst;
            ins.aux_u32 = argc;
            if (argc > 0U) {
                ins.call_args = (utility_u32_t *)ir_aalloc(&lc->mod->arena, argc * sizeof(utility_u32_t));
                if (ins.call_args) memcpy(ins.call_args, args, argc * sizeof(utility_u32_t));
            }
            if (e->a && e->a->kind == C89_AST_IDENT && l_find_local(lc, e->a->name_id) == NULL) {
                ins.sym_name = ir_sym_to_cstr(&lc->mod->arena, lc->c89->intern, e->a->name_id);
            } else {
                utility_u32_t ft = 0U;
                ins.src1 = l_lower_expr(lc, e->a, &ft);
            }
            (void)ir_emit(lc->fn, lc->cur_bb, &ins);
            if (out_ty) *out_ty = rty;
            return dst;
        }

        default:
            if (out_ty) *out_ty = rty;
            return l_emit_const_i64(lc, rty, 0L);
    }
}

/* ============================================================================
 * Statement & Local Declaration Lowering
 * ============================================================================ */

static void l_lower_local_init(ir_lower_ctx_t *lc, utility_u32_t base_addr,
                               const ccc_c89_type_t *ty, const ccc_c89_ast_t *init) {
    if (!ty || !init) return;
    if (init->kind == C89_AST_INIT_LIST) {
        const ccc_c89_ast_t *it = init->a;
        if (ty->kind == C89_TY_STRUCT && ty->fields) {
            const ccc_c89_field_t *fld = ty->fields;
            while (fld && it) {
                ccc_ir_inst_t gep;
                utility_u32_t faddr = base_addr;
                if (fld->byte_offset > 0U) {
                    faddr = lc->fn->next_vreg++;
                    memset(&gep, 0, sizeof(gep));
                    gep.op = (utility_u32_t)CCC_IR_OP_GEP;
                    gep.ty = (utility_u32_t)CCC_IR_TY_PTR;
                    gep.dst = faddr;
                    gep.src1 = base_addr;
                    gep.imm_i64 = (utility_i64_t)fld->byte_offset;
                    (void)ir_emit(lc->fn, lc->cur_bb, &gep);
                }
                l_lower_local_init(lc, faddr, fld->type, it);
                fld = fld->next;
                it = it->next;
            }
        } else if (ty->kind == C89_TY_ARRAY && ty->base) {
            size_t idx = 0U;
            size_t esz = (ty->base->size > 0U) ? ty->base->size : 1U;
            while (it && (!ty->is_complete || idx < ty->array_len)) {
                ccc_ir_inst_t gep;
                utility_u32_t eaddr = base_addr;
                if (idx * esz > 0U) {
                    eaddr = lc->fn->next_vreg++;
                    memset(&gep, 0, sizeof(gep));
                    gep.op = (utility_u32_t)CCC_IR_OP_GEP;
                    gep.ty = (utility_u32_t)CCC_IR_TY_PTR;
                    gep.dst = eaddr;
                    gep.src1 = base_addr;
                    gep.imm_i64 = (utility_i64_t)(idx * esz);
                    (void)ir_emit(lc->fn, lc->cur_bb, &gep);
                }
                l_lower_local_init(lc, eaddr, ty->base, it);
                idx++;
                it = it->next;
            }
        }
        return;
    }
    {
        utility_u32_t it_ty = 0U;
        utility_u32_t v = l_lower_expr(lc, init, &it_ty);
        utility_u32_t dst_ty = (utility_u32_t)ccc_ir_type_from_c89(ty);
        l_emit_store(lc, dst_ty, base_addr, l_emit_cast(lc, dst_ty, it_ty, v));
    }
}

static void l_lower_stmt(ir_lower_ctx_t *lc, const ccc_c89_ast_t *st) {
    if (!st) return;

    switch (st->kind) {
        case C89_AST_EMPTY_STMT:
            break;

        case C89_AST_EXPR_STMT: {
            utility_u32_t dt = 0U;
            (void)l_lower_expr(lc, st->a, &dt);
            break;
        }

        case C89_AST_DECL: {
            const ccc_c89_ast_t *d;
            for (d = st; d != NULL; d = d->next) {
                if (d->kind != C89_AST_DECL) break;
                if (d->sc == C89_SC_TYPEDEF || d->sc == C89_SC_EXTERN ||
                    !d->type || d->type->kind == C89_TY_FUNC || d->name_id == UTILITY_SYM_INVALID) {
                    continue;
                }
                {
                    size_t sz = (d->type->size > 0U) ? d->type->size : 8U;
                    size_t al = (d->type->align > 0U) ? d->type->align : 8U;
                    utility_u32_t slot = l_emit_alloca(lc, sz, al);
                    (void)l_add_local(lc, d->name_id, slot, d->type);
                    if (d->a) {
                        l_lower_local_init(lc, slot, d->type, d->a);
                    }
                }
            }
            break;
        }

        case C89_AST_BLOCK: {
            size_t saved_locals = lc->local_count;
            const ccc_c89_ast_t *cur;
            lc->scope_depth++;
            for (cur = st->a; cur != NULL; cur = cur->next) {
                if (cur->kind == C89_AST_DECL) {
                    /* Handle single decl node in block chain */
                    if (cur->sc != C89_SC_TYPEDEF && cur->sc != C89_SC_EXTERN &&
                        cur->type && cur->type->kind != C89_TY_FUNC && cur->name_id != UTILITY_SYM_INVALID) {
                        size_t sz = (cur->type->size > 0U) ? cur->type->size : 8U;
                        size_t al = (cur->type->align > 0U) ? cur->type->align : 8U;
                        utility_u32_t slot = l_emit_alloca(lc, sz, al);
                        (void)l_add_local(lc, cur->name_id, slot, cur->type);
                        if (cur->a) l_lower_local_init(lc, slot, cur->type, cur->a);
                    }
                } else {
                    l_lower_stmt(lc, cur);
                }
            }
            lc->scope_depth--;
            lc->local_count = saved_locals;
            break;
        }

        case C89_AST_IF: {
            utility_u32_t ct = 0U;
            utility_u32_t cond = l_lower_expr(lc, st->a, &ct);
            utility_u32_t then_bb = ir_new_bb(lc->fn, &lc->mod->arena, "if_then");
            utility_u32_t else_bb = st->c ? ir_new_bb(lc->fn, &lc->mod->arena, "if_else") : CCC_IR_BB_NONE;
            utility_u32_t end_bb  = ir_new_bb(lc->fn, &lc->mod->arena, "if_end");

            l_emit_cbr(lc, cond, then_bb, st->c ? else_bb : end_bb);
            lc->cur_bb = then_bb;
            l_lower_stmt(lc, st->b);
            l_emit_br(lc, end_bb);

            if (st->c) {
                lc->cur_bb = else_bb;
                l_lower_stmt(lc, st->c);
                l_emit_br(lc, end_bb);
            }
            lc->cur_bb = end_bb;
            break;
        }

        case C89_AST_WHILE: {
            utility_u32_t cond_bb = ir_new_bb(lc->fn, &lc->mod->arena, "wh_cond");
            utility_u32_t body_bb = ir_new_bb(lc->fn, &lc->mod->arena, "wh_body");
            utility_u32_t end_bb  = ir_new_bb(lc->fn, &lc->mod->arena, "wh_end");
            utility_u32_t ct = 0U, cond;

            l_emit_br(lc, cond_bb);
            lc->cur_bb = cond_bb;
            cond = l_lower_expr(lc, st->a, &ct);
            l_emit_cbr(lc, cond, body_bb, end_bb);

            if (lc->break_depth < IR_MAX_LOOPS) lc->break_stack[lc->break_depth++] = end_bb;
            if (lc->cont_depth  < IR_MAX_LOOPS) lc->cont_stack[lc->cont_depth++]   = cond_bb;
            lc->cur_bb = body_bb;
            l_lower_stmt(lc, st->b);
            l_emit_br(lc, cond_bb);
            if (lc->break_depth > 0U) lc->break_depth--;
            if (lc->cont_depth  > 0U) lc->cont_depth--;

            lc->cur_bb = end_bb;
            break;
        }

        case C89_AST_DO_WHILE: {
            utility_u32_t body_bb = ir_new_bb(lc->fn, &lc->mod->arena, "do_body");
            utility_u32_t cond_bb = ir_new_bb(lc->fn, &lc->mod->arena, "do_cond");
            utility_u32_t end_bb  = ir_new_bb(lc->fn, &lc->mod->arena, "do_end");
            utility_u32_t ct = 0U, cond;

            l_emit_br(lc, body_bb);
            if (lc->break_depth < IR_MAX_LOOPS) lc->break_stack[lc->break_depth++] = end_bb;
            if (lc->cont_depth  < IR_MAX_LOOPS) lc->cont_stack[lc->cont_depth++]   = cond_bb;
            lc->cur_bb = body_bb;
            l_lower_stmt(lc, st->a);
            l_emit_br(lc, cond_bb);
            if (lc->break_depth > 0U) lc->break_depth--;
            if (lc->cont_depth  > 0U) lc->cont_depth--;

            lc->cur_bb = cond_bb;
            cond = l_lower_expr(lc, st->b, &ct);
            l_emit_cbr(lc, cond, body_bb, end_bb);
            lc->cur_bb = end_bb;
            break;
        }

        case C89_AST_FOR: {
            utility_u32_t cond_bb = ir_new_bb(lc->fn, &lc->mod->arena, "for_cond");
            utility_u32_t body_bb = ir_new_bb(lc->fn, &lc->mod->arena, "for_body");
            utility_u32_t step_bb = ir_new_bb(lc->fn, &lc->mod->arena, "for_step");
            utility_u32_t end_bb  = ir_new_bb(lc->fn, &lc->mod->arena, "for_end");
            utility_u32_t dt = 0U;

            if (st->a) (void)l_lower_expr(lc, st->a, &dt);
            l_emit_br(lc, cond_bb);

            lc->cur_bb = cond_bb;
            if (st->b) {
                utility_u32_t cond = l_lower_expr(lc, st->b, &dt);
                l_emit_cbr(lc, cond, body_bb, end_bb);
            } else {
                l_emit_br(lc, body_bb);
            }

            if (lc->break_depth < IR_MAX_LOOPS) lc->break_stack[lc->break_depth++] = end_bb;
            if (lc->cont_depth  < IR_MAX_LOOPS) lc->cont_stack[lc->cont_depth++]   = step_bb;
            lc->cur_bb = body_bb;
            l_lower_stmt(lc, st->d);
            l_emit_br(lc, step_bb);
            if (lc->break_depth > 0U) lc->break_depth--;
            if (lc->cont_depth  > 0U) lc->cont_depth--;

            lc->cur_bb = step_bb;
            if (st->c) (void)l_lower_expr(lc, st->c, &dt);
            l_emit_br(lc, cond_bb);

            lc->cur_bb = end_bb;
            break;
        }

        case C89_AST_SWITCH: {
            ir_switch_rec_t sw;
            ir_switch_rec_t *prev_sw = lc->active_sw;
            utility_u32_t st_ty = 0U;
            utility_u32_t sval = l_lower_expr(lc, st->a, &st_ty);
            utility_u32_t disp_bb = ir_new_bb(lc->fn, &lc->mod->arena, "sw_disp");
            utility_u32_t body_bb = ir_new_bb(lc->fn, &lc->mod->arena, "sw_body");
            utility_u32_t end_bb  = ir_new_bb(lc->fn, &lc->mod->arena, "sw_end");
            size_t ci;

            memset(&sw, 0, sizeof(sw));
            sw.default_bb = end_bb;
            sw.break_bb = end_bb;
            l_emit_br(lc, disp_bb);

            lc->active_sw = &sw;
            if (lc->break_depth < IR_MAX_LOOPS) lc->break_stack[lc->break_depth++] = end_bb;
            lc->cur_bb = body_bb;
            l_lower_stmt(lc, st->b);
            l_emit_br(lc, end_bb);
            if (lc->break_depth > 0U) lc->break_depth--;
            lc->active_sw = prev_sw;

            /* Build dispatch chain in disp_bb */
            lc->cur_bb = disp_bb;
            for (ci = 0U; ci < sw.case_count; ci++) {
                utility_u32_t cval = l_emit_const_i64(lc, st_ty, sw.cases[ci].val);
                utility_u32_t eq = l_emit_bin(lc, CCC_IR_OP_CMP_EQ, (utility_u32_t)CCC_IR_TY_I32, sval, cval);
                utility_u32_t next_bb = (ci + 1U < sw.case_count)
                    ? ir_new_bb(lc->fn, &lc->mod->arena, "sw_cmp")
                    : sw.default_bb;
                l_emit_cbr(lc, eq, sw.cases[ci].bb_id, next_bb);
                if (ci + 1U < sw.case_count) lc->cur_bb = next_bb;
            }
            if (sw.case_count == 0U) {
                l_emit_br(lc, sw.default_bb);
            }
            lc->cur_bb = end_bb;
            break;
        }

        case C89_AST_CASE: {
            utility_u32_t cbb = ir_new_bb(lc->fn, &lc->mod->arena, "sw_case");
            l_emit_br(lc, cbb);
            lc->cur_bb = cbb;
            if (lc->active_sw && lc->active_sw->case_count < IR_MAX_SW_CASES) {
                lc->active_sw->cases[lc->active_sw->case_count].val = st->ice_i64;
                lc->active_sw->cases[lc->active_sw->case_count].bb_id = cbb;
                lc->active_sw->case_count++;
            }
            l_lower_stmt(lc, st->b);
            break;
        }

        case C89_AST_DEFAULT: {
            utility_u32_t dbb = ir_new_bb(lc->fn, &lc->mod->arena, "sw_def");
            l_emit_br(lc, dbb);
            lc->cur_bb = dbb;
            if (lc->active_sw) lc->active_sw->default_bb = dbb;
            l_lower_stmt(lc, st->a);
            break;
        }

        case C89_AST_BREAK:
            if (lc->break_depth > 0U) {
                l_emit_br(lc, lc->break_stack[lc->break_depth - 1U]);
                lc->cur_bb = ir_new_bb(lc->fn, &lc->mod->arena, "after_brk");
            }
            break;

        case C89_AST_CONTINUE:
            if (lc->cont_depth > 0U) {
                l_emit_br(lc, lc->cont_stack[lc->cont_depth - 1U]);
                lc->cur_bb = ir_new_bb(lc->fn, &lc->mod->arena, "after_cont");
            }
            break;

        case C89_AST_GOTO: {
            utility_u32_t lbb = l_get_or_create_label_bb(lc, st->name_id);
            if (lbb != CCC_IR_BB_NONE) {
                l_emit_br(lc, lbb);
                lc->cur_bb = ir_new_bb(lc->fn, &lc->mod->arena, "after_goto");
            }
            break;
        }

        case C89_AST_LABEL: {
            utility_u32_t lbb = l_get_or_create_label_bb(lc, st->name_id);
            if (lbb != CCC_IR_BB_NONE) {
                l_emit_br(lc, lbb);
                lc->cur_bb = lbb;
            }
            l_lower_stmt(lc, st->a);
            break;
        }

        case C89_AST_RETURN: {
            ccc_ir_inst_t ins;
            memset(&ins, 0, sizeof(ins));
            ins.op = (utility_u32_t)CCC_IR_OP_RET;
            ins.ty = lc->fn->ret_ty;
            if (st->a && lc->fn->ret_ty != (utility_u32_t)CCC_IR_TY_VOID) {
                utility_u32_t rt = 0U;
                utility_u32_t rv = l_lower_expr(lc, st->a, &rt);
                ins.src1 = l_emit_cast(lc, lc->fn->ret_ty, rt, rv);
            } else {
                ins.src1 = CCC_IR_VREG_NONE;
            }
            (void)ir_emit(lc->fn, lc->cur_bb, &ins);
            lc->cur_bb = ir_new_bb(lc->fn, &lc->mod->arena, "after_ret");
            break;
        }

        default:
            break;
    }
}

/* ============================================================================
 * Global Static Aggregate & Pointer Constant Initializer Lowering
 * ============================================================================ */

static void l_emit_zero_pad(ccc_ir_global_t *g, size_t nbytes) {
    ccc_ir_init_item_t it;
    if (nbytes == 0U) return;
    memset(&it, 0, sizeof(it));
    it.kind = (utility_u32_t)CCC_IR_INIT_ZERO;
    it.size = (utility_u32_t)nbytes;
    it.imm_u64 = (utility_u64_t)nbytes;
    (void)ir_global_push_init(g, &it);
}

static void l_lower_global_init(ccc_ir_module_t *mod, const ccc_c89_ctx_t *c89,
                                ccc_ir_global_t *g, const ccc_c89_type_t *ty,
                                const ccc_c89_ast_t *init) {
    ccc_ir_init_item_t it;
    size_t sz;
    if (!ty) return;
    sz = (ty->size > 0U) ? ty->size : 8U;

    if (!init) {
        l_emit_zero_pad(g, sz);
        return;
    }

    if (init->kind == C89_AST_INIT_LIST) {
        const ccc_c89_ast_t *elem = init->a;
        if (ty->kind == C89_TY_STRUCT && ty->fields) {
            const ccc_c89_field_t *fld = ty->fields;
            size_t cur_off = 0U;
            while (fld) {
                if (fld->byte_offset > cur_off) {
                    l_emit_zero_pad(g, fld->byte_offset - cur_off);
                    cur_off = fld->byte_offset;
                }
                if (elem) {
                    l_lower_global_init(mod, c89, g, fld->type, elem);
                    elem = elem->next;
                } else {
                    l_emit_zero_pad(g, (fld->type && fld->type->size > 0U) ? fld->type->size : 1U);
                }
                cur_off += (fld->type && fld->type->size > 0U) ? fld->type->size : 1U;
                fld = fld->next;
            }
            if (sz > cur_off) l_emit_zero_pad(g, sz - cur_off);
            return;
        }
        if (ty->kind == C89_TY_ARRAY && ty->base) {
            size_t count = ty->is_complete ? ty->array_len : 0U;
            size_t i = 0U;
            while (elem && (!ty->is_complete || i < count)) {
                l_lower_global_init(mod, c89, g, ty->base, elem);
                elem = elem->next;
                i++;
            }
            while (i < count) {
                l_emit_zero_pad(g, (ty->base->size > 0U) ? ty->base->size : 1U);
                i++;
            }
            return;
        }
        if (elem) {
            l_lower_global_init(mod, c89, g, ty, elem);
            return;
        }
        l_emit_zero_pad(g, sz);
        return;
    }

    /* Unwrap casts on constant initializers */
    while (init->kind == C89_AST_CAST && init->a) {
        init = init->a;
    }

    memset(&it, 0, sizeof(it));
    if (init->kind == C89_AST_STR_LIT) {
        const char *sname = ir_intern_string_lit(mod, init->op.data, init->op.len);
        it.kind = (utility_u32_t)CCC_IR_INIT_PTR;
        it.size = 8U;
        it.sym_name = sname;
        it.addend = 0L;
        (void)ir_global_push_init(g, &it);
        return;
    }
    if (init->kind == C89_AST_IDENT && !init->is_ice) {
        it.kind = (utility_u32_t)CCC_IR_INIT_PTR;
        it.size = 8U;
        it.sym_name = ir_sym_to_cstr(&mod->arena, c89->intern, init->name_id);
        it.addend = 0L;
        (void)ir_global_push_init(g, &it);
        return;
    }
    if (init->kind == C89_AST_UNARY && utility_slice_eq_cstr(init->op, "&") &&
        init->a && init->a->kind == C89_AST_IDENT) {
        it.kind = (utility_u32_t)CCC_IR_INIT_PTR;
        it.size = 8U;
        it.sym_name = ir_sym_to_cstr(&mod->arena, c89->intern, init->a->name_id);
        it.addend = 0L;
        (void)ir_global_push_init(g, &it);
        return;
    }
    if (init->kind == C89_AST_FLOAT_LIT || ty->kind == C89_TY_DOUBLE || ty->kind == C89_TY_FLOAT) {
        it.kind = (utility_u32_t)CCC_IR_INIT_F64;
        it.size = 8U;
        it.imm_f64 = (init->kind == C89_AST_FLOAT_LIT) ? init->fval : (double)init->ice_i64;
        (void)ir_global_push_init(g, &it);
        return;
    }
    /* Integer constant (including NULL / 0 / sizeof) */
    it.kind = (utility_u32_t)CCC_IR_INIT_INT;
    it.size = (utility_u32_t)sz;
    it.imm_u64 = init->ice_unsigned ? init->ice_u64 : (utility_u64_t)init->ice_i64;
    (void)ir_global_push_init(g, &it);
}

/* ============================================================================
 * Translation Unit Lowering Entrypoint
 * ============================================================================ */

utility_error_t ccc_ir_lower_tu(
    ccc_ir_module_t *mod,
    const ccc_c89_ctx_t *c89,
    const ccc_c89_tu_t *tu,
    utility_diag_bag_t *diag
) {
    const ccc_c89_ast_t *node;

    if (!mod || !mod->initialized || !c89 || !tu || !tu->root) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    for (node = tu->root->a; node != NULL; node = node->next) {
        if (node->kind == C89_AST_DECL) {
            if (node->sc == C89_SC_TYPEDEF || node->sc == C89_SC_EXTERN ||
                !node->type || node->type->kind == C89_TY_FUNC || node->name_id == UTILITY_SYM_INVALID) {
                continue;
            }
            {
                const char *gname = ir_sym_to_cstr(&mod->arena, c89->intern, node->name_id);
                ccc_ir_global_t *g = ir_add_global(mod, gname ? gname : "_anon");
                if (!g) return UTILITY_ERROR_MEMORY_ALLOCATION;
                g->size = (utility_u32_t)((node->type->size > 0U) ? node->type->size : 8U);
                g->align = (utility_u32_t)((node->type->align > 0U) ? node->type->align : 8U);
                g->is_static = (node->sc == C89_SC_STATIC) ? 1 : 0;
                if (!node->a) {
                    g->is_bss = 1;
                } else {
                    g->is_bss = 0;
                    /* Default non-const or pointer-bearing globals to .data;
                       only pure const scalars/arrays with zero ptr relocs go to .rodata */
                    g->is_rodata = ((node->type->quals & C89_QUAL_CONST) != 0U) ? 1 : 0;
                    l_lower_global_init(mod, c89, g, node->type, node->a);
                }
            }
        } else if (node->kind == C89_AST_FUNC_DEF) {
            const char *fname = ir_sym_to_cstr(&mod->arena, c89->intern, node->name_id);
            ccc_c89_type_t *fty = node->type;
            utility_u32_t rty = (utility_u32_t)ccc_ir_type_from_c89(fty ? fty->base : NULL);
            ccc_ir_func_t *fn = ir_add_func(mod, fname ? fname : "_anon_fn", rty,
                                            (node->sc == C89_SC_STATIC) ? 1 : 0);
            ir_lower_ctx_t lc;
            const ccc_c89_param_t *pm;
            utility_u32_t entry_bb;

            if (!fn) return UTILITY_ERROR_MEMORY_ALLOCATION;
            fn->is_variadic = (fty && fty->is_variadic) ? 1 : 0;

            memset(&lc, 0, sizeof(lc));
            lc.mod = mod;
            lc.c89 = c89;
            lc.diag = diag;
            lc.fn = fn;

            entry_bb = ir_new_bb(fn, &mod->arena, "entry");
            lc.cur_bb = entry_bb;

            /* Bind parameters to vregs and spill to entry stack slots */
            if (fty) {
                for (pm = fty->params; pm != NULL && fn->param_count < CCC_IR_MAX_CALL_ARGS; pm = pm->next) {
                    utility_u32_t pty = (utility_u32_t)ccc_ir_type_from_c89(pm->type);
                    utility_u32_t pv = fn->next_vreg++;
                    size_t psz = (pm->type && pm->type->size > 0U) ? pm->type->size : 8U;
                    size_t pal = (pm->type && pm->type->align > 0U) ? pm->type->align : 8U;
                    utility_u32_t slot;

                    fn->param_vregs[fn->param_count] = pv;
                    fn->param_tys[fn->param_count] = pty;
                    fn->param_count++;

                    slot = l_emit_alloca(&lc, psz, pal);
                    l_emit_store(&lc, pty, slot, pv);
                    if (pm->name_id != UTILITY_SYM_INVALID) {
                        (void)l_add_local(&lc, pm->name_id, slot, pm->type);
                    }
                }
            }

            /* Lower body */
            if (node->a) {
                l_lower_stmt(&lc, node->a);
            }

            /* Ensure final block is terminated */
            if (!ir_bb_terminated(fn, lc.cur_bb)) {
                ccc_ir_inst_t ret;
                memset(&ret, 0, sizeof(ret));
                ret.op = (utility_u32_t)CCC_IR_OP_RET;
                ret.ty = fn->ret_ty;
                if (fn->ret_ty != (utility_u32_t)CCC_IR_TY_VOID) {
                    ret.src1 = l_emit_const_i64(&lc, fn->ret_ty, 0L);
                } else {
                    ret.src1 = CCC_IR_VREG_NONE;
                }
                (void)ir_emit(fn, lc.cur_bb, &ret);
            }
        }
    }

    return UTILITY_SUCCESS;
}

/* ============================================================================
 * Optimization Passes: Constant Folding, Copy Propagation, Dead-Code Elim
 * ============================================================================ */

static int ir_op_is_pure(utility_u32_t op) {
    switch ((ccc_ir_op_t)op) {
        case CCC_IR_OP_CONST_I64:
        case CCC_IR_OP_CONST_F64:
        case CCC_IR_OP_CONST_ADDR:
        case CCC_IR_OP_COPY:
        case CCC_IR_OP_ADD:
        case CCC_IR_OP_SUB:
        case CCC_IR_OP_MUL:
        case CCC_IR_OP_AND:
        case CCC_IR_OP_OR:
        case CCC_IR_OP_XOR:
        case CCC_IR_OP_SHL:
        case CCC_IR_OP_SHR:
        case CCC_IR_OP_SAR:
        case CCC_IR_OP_NEG:
        case CCC_IR_OP_NOT:
        case CCC_IR_OP_FADD:
        case CCC_IR_OP_FSUB:
        case CCC_IR_OP_FMUL:
        case CCC_IR_OP_FDIV:
        case CCC_IR_OP_FNEG:
        case CCC_IR_OP_I64_TO_F64:
        case CCC_IR_OP_F64_TO_I64:
        case CCC_IR_OP_CMP_EQ:
        case CCC_IR_OP_CMP_NE:
        case CCC_IR_OP_CMP_SLT:
        case CCC_IR_OP_CMP_SLE:
        case CCC_IR_OP_CMP_SGT:
        case CCC_IR_OP_CMP_SGE:
        case CCC_IR_OP_CMP_ULT:
        case CCC_IR_OP_CMP_ULE:
        case CCC_IR_OP_CMP_UGT:
        case CCC_IR_OP_CMP_UGE:
        case CCC_IR_OP_FCMP_EQ:
        case CCC_IR_OP_FCMP_LT:
        case CCC_IR_OP_FCMP_LE:
        case CCC_IR_OP_GEP:
        case CCC_IR_OP_CAST:
            return 1;
        default:
            return 0;
    }
}

static void ir_opt_func(ccc_ir_module_t *mod, ccc_ir_func_t *fn) {
    size_t bi, ii;
    utility_u32_t nv = fn->next_vreg + 1U;
    unsigned char *is_const = (unsigned char *)calloc(nv, 1U);
    utility_i64_t *cvals    = (utility_i64_t *)calloc(nv, sizeof(utility_i64_t));
    utility_u32_t *copy_of  = (utility_u32_t *)calloc(nv, sizeof(utility_u32_t));
    utility_u32_t *use_cnt  = (utility_u32_t *)calloc(nv, sizeof(utility_u32_t));

    if (!is_const || !cvals || !copy_of || !use_cnt) {
        free(is_const); free(cvals); free(copy_of); free(use_cnt);
        return;
    }

    /* Pass 1 & 2: Per-block Constant Folding + Copy Propagation + Truncate dead tail after terminator */
    for (bi = 0U; bi < fn->block_count; bi++) {
        ccc_ir_bb_t *bb = &fn->blocks[bi];
        int term = 0;

        for (ii = 0U; ii < bb->inst_count; ii++) {
            ccc_ir_inst_t *ins = &bb->insts[ii];
            if (term) {
                ins->op = (utility_u32_t)CCC_IR_OP_NOP;
                ins->dst = CCC_IR_VREG_NONE;
                mod->opt_dce_count++;
                continue;
            }

            /* Apply copy propagation to operands */
            if (ins->src1 > 0U && ins->src1 < nv && copy_of[ins->src1] != 0U) {
                ins->src1 = copy_of[ins->src1];
                mod->opt_copyprop_count++;
            }
            if (ins->src2 > 0U && ins->src2 < nv && copy_of[ins->src2] != 0U) {
                ins->src2 = copy_of[ins->src2];
                mod->opt_copyprop_count++;
            }
            if (ins->op == (utility_u32_t)CCC_IR_OP_CALL && ins->call_args) {
                utility_u32_t ai;
                for (ai = 0U; ai < ins->aux_u32; ai++) {
                    utility_u32_t av = ins->call_args[ai];
                    if (av > 0U && av < nv && copy_of[av] != 0U) {
                        ins->call_args[ai] = copy_of[av];
                        mod->opt_copyprop_count++;
                    }
                }
            }

            /* Track copies */
            if (ins->op == (utility_u32_t)CCC_IR_OP_COPY && ins->dst > 0U && ins->dst < nv) {
                copy_of[ins->dst] = ins->src1;
                if (ins->src1 > 0U && ins->src1 < nv && is_const[ins->src1]) {
                    is_const[ins->dst] = 1U;
                    cvals[ins->dst] = cvals[ins->src1];
                }
            } else if (ins->op == (utility_u32_t)CCC_IR_OP_CONST_I64 && ins->dst > 0U && ins->dst < nv) {
                is_const[ins->dst] = 1U;
                cvals[ins->dst] = ins->imm_i64;
            } else if ((ins->op == (utility_u32_t)CCC_IR_OP_NEG || ins->op == (utility_u32_t)CCC_IR_OP_NOT) &&
                       ins->src1 > 0U && ins->src1 < nv && is_const[ins->src1] && ins->dst > 0U && ins->dst < nv) {
                utility_i64_t r = (ins->op == (utility_u32_t)CCC_IR_OP_NEG) ? -cvals[ins->src1] : ~cvals[ins->src1];
                ins->op = (utility_u32_t)CCC_IR_OP_CONST_I64;
                ins->src1 = 0U;
                ins->imm_i64 = r;
                is_const[ins->dst] = 1U;
                cvals[ins->dst] = r;
                mod->opt_folded_count++;
            } else if (ins->src1 > 0U && ins->src1 < nv && is_const[ins->src1] &&
                       ins->src2 > 0U && ins->src2 < nv && is_const[ins->src2] &&
                       ins->dst > 0U && ins->dst < nv) {
                utility_i64_t a = cvals[ins->src1];
                utility_i64_t b = cvals[ins->src2];
                utility_u64_t ua = (utility_u64_t)a;
                utility_u64_t ub = (utility_u64_t)b;
                utility_i64_t r = 0L;
                int folded = 1;

                switch ((ccc_ir_op_t)ins->op) {
                    case CCC_IR_OP_ADD:     r = (utility_i64_t)(ua + ub); break;
                    case CCC_IR_OP_SUB:     r = (utility_i64_t)(ua - ub); break;
                    case CCC_IR_OP_MUL:     r = (utility_i64_t)(ua * ub); break;
                    case CCC_IR_OP_SDIV:    if (b != 0L && !(a == (-9223372036854775807L - 1L) && b == -1L)) r = a / b; else folded = 0; break;
                    case CCC_IR_OP_UDIV:    if (ub != 0UL) r = (utility_i64_t)(ua / ub); else folded = 0; break;
                    case CCC_IR_OP_SREM:    if (b != 0L && !(a == (-9223372036854775807L - 1L) && b == -1L)) r = a % b; else folded = 0; break;
                    case CCC_IR_OP_UREM:    if (ub != 0UL) r = (utility_i64_t)(ua % ub); else folded = 0; break;
                    case CCC_IR_OP_AND:     r = (utility_i64_t)(ua & ub); break;
                    case CCC_IR_OP_OR:      r = (utility_i64_t)(ua | ub); break;
                    case CCC_IR_OP_XOR:     r = (utility_i64_t)(ua ^ ub); break;
                    case CCC_IR_OP_SHL:     if (ub < 64UL) r = (utility_i64_t)(ua << ub); else folded = 0; break;
                    case CCC_IR_OP_SHR:     if (ub < 64UL) r = (utility_i64_t)(ua >> ub); else folded = 0; break;
                    case CCC_IR_OP_CMP_EQ:  r = (a == b) ? 1L : 0L; break;
                    case CCC_IR_OP_CMP_NE:  r = (a != b) ? 1L : 0L; break;
                    case CCC_IR_OP_CMP_SLT: r = (a <  b) ? 1L : 0L; break;
                    case CCC_IR_OP_CMP_SLE: r = (a <= b) ? 1L : 0L; break;
                    case CCC_IR_OP_CMP_SGT: r = (a >  b) ? 1L : 0L; break;
                    case CCC_IR_OP_CMP_SGE: r = (a >= b) ? 1L : 0L; break;
                    case CCC_IR_OP_CMP_ULT: r = (ua <  ub) ? 1L : 0L; break;
                    case CCC_IR_OP_CMP_ULE: r = (ua <= ub) ? 1L : 0L; break;
                    case CCC_IR_OP_CMP_UGT: r = (ua >  ub) ? 1L : 0L; break;
                    case CCC_IR_OP_CMP_UGE: r = (ua >= ub) ? 1L : 0L; break;
                    default: folded = 0; break;
                }
                if (folded) {
                    ins->op = (utility_u32_t)CCC_IR_OP_CONST_I64;
                    ins->src1 = 0U;
                    ins->src2 = 0U;
                    ins->imm_i64 = r;
                    is_const[ins->dst] = 1U;
                    cvals[ins->dst] = r;
                    mod->opt_folded_count++;
                }
            }

            if (ins->op == (utility_u32_t)CCC_IR_OP_BR ||
                ins->op == (utility_u32_t)CCC_IR_OP_CBR ||
                ins->op == (utility_u32_t)CCC_IR_OP_RET) {
                term = 1;
            }
        }
    }

    /* Pass 3: Dead-Code Elimination (2 sweeps to catch chained dead temps) */
    {
        int sweep;
        for (sweep = 0; sweep < 2; sweep++) {
            memset(use_cnt, 0, nv * sizeof(utility_u32_t));
            for (bi = 0U; bi < fn->block_count; bi++) {
                const ccc_ir_bb_t *bb = &fn->blocks[bi];
                for (ii = 0U; ii < bb->inst_count; ii++) {
                    const ccc_ir_inst_t *ins = &bb->insts[ii];
                    if (ins->op == (utility_u32_t)CCC_IR_OP_NOP) continue;
                    if (ins->src1 > 0U && ins->src1 < nv) use_cnt[ins->src1]++;
                    if (ins->src2 > 0U && ins->src2 < nv) use_cnt[ins->src2]++;
                    if (ins->op == (utility_u32_t)CCC_IR_OP_CALL && ins->call_args) {
                        utility_u32_t ai;
                        for (ai = 0U; ai < ins->aux_u32; ai++) {
                            if (ins->call_args[ai] > 0U && ins->call_args[ai] < nv) {
                                use_cnt[ins->call_args[ai]]++;
                            }
                        }
                    }
                }
            }
            for (bi = 0U; bi < fn->block_count; bi++) {
                ccc_ir_bb_t *bb = &fn->blocks[bi];
                size_t w = 0U;
                for (ii = 0U; ii < bb->inst_count; ii++) {
                    ccc_ir_inst_t *ins = &bb->insts[ii];
                    if (ins->op == (utility_u32_t)CCC_IR_OP_NOP) continue;
                    if (ir_op_is_pure(ins->op) && ins->dst > 0U && ins->dst < nv && use_cnt[ins->dst] == 0U) {
                        mod->opt_dce_count++;
                        continue;
                    }
                    if (w != ii) bb->insts[w] = bb->insts[ii];
                    w++;
                }
                bb->inst_count = w;
            }
        }
    }

    free(is_const);
    free(cvals);
    free(copy_of);
    free(use_cnt);
}

utility_error_t ccc_ir_opt_run(ccc_ir_module_t *mod) {
    size_t i;
    if (!mod || !mod->initialized) return UTILITY_ERROR_INVALID_INPUT;
    for (i = 0U; i < mod->func_count; i++) {
        ir_opt_func(mod, &mod->funcs[i]);
    }
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * Deterministic Plain-Text IR Dumper (`ccc ccc_c --emit-ir`)
 * ============================================================================ */

utility_error_t ccc_ir_dump_text(const ccc_ir_module_t *mod, FILE *out) {
    size_t i, j, k;
    if (!mod || !mod->initialized || !out) return UTILITY_ERROR_INVALID_INPUT;

    for (i = 0U; i < mod->global_count; i++) {
        const ccc_ir_global_t *g = &mod->globals[i];
        const char *sec = g->is_bss ? ".bss" : (g->is_rodata ? ".rodata" : ".data");
        fprintf(out, "global %s %s size=%lu align=%lu inits=%lu%s\n",
                sec, g->name ? g->name : "_anon",
                (unsigned long)g->size, (unsigned long)g->align,
                (unsigned long)g->init_count,
                g->has_ptr_reloc ? " [rela.data]" : "");
    }

    for (i = 0U; i < mod->func_count; i++) {
        const ccc_ir_func_t *fn = &mod->funcs[i];
        utility_u32_t pi;
        fprintf(out, "func %s %s %s(",
                fn->is_static ? "static" : "global",
                ccc_ir_type_name(fn->ret_ty),
                fn->name ? fn->name : "_fn");
        for (pi = 0U; pi < fn->param_count; pi++) {
            fprintf(out, "%s%s %%v%lu",
                    (pi > 0U) ? ", " : "",
                    ccc_ir_type_name(fn->param_tys[pi]),
                    (unsigned long)fn->param_vregs[pi]);
        }
        fprintf(out, ") {\n");
        for (j = 0U; j < fn->block_count; j++) {
            const ccc_ir_bb_t *bb = &fn->blocks[j];
            fprintf(out, "%s:\n", bb->label ? bb->label : "bb");
            for (k = 0U; k < bb->inst_count; k++) {
                const ccc_ir_inst_t *ins = &bb->insts[k];
                fprintf(out, "  ");
                if (ins->dst != CCC_IR_VREG_NONE) {
                    fprintf(out, "%%v%lu = ", (unsigned long)ins->dst);
                }
                fprintf(out, "%s.%s", ccc_ir_op_name(ins->op), ccc_ir_type_name(ins->ty));
                switch ((ccc_ir_op_t)ins->op) {
                    case CCC_IR_OP_CONST_I64:
                        fprintf(out, " %ld", (long)ins->imm_i64);
                        break;
                    case CCC_IR_OP_CONST_F64:
                        fprintf(out, " %.6g", ins->imm_f64);
                        break;
                    case CCC_IR_OP_CONST_ADDR:
                        fprintf(out, " @%s", ins->sym_name ? ins->sym_name : "?");
                        break;
                    case CCC_IR_OP_ALLOCA:
                        fprintf(out, " size=%ld align=%lu", (long)ins->imm_i64, (unsigned long)ins->aux_u32);
                        break;
                    case CCC_IR_OP_GEP:
                        fprintf(out, " %%v%lu + %ld", (unsigned long)ins->src1, (long)ins->imm_i64);
                        break;
                    case CCC_IR_OP_BR:
                        fprintf(out, " bb_%lu", (unsigned long)ins->bb_true);
                        break;
                    case CCC_IR_OP_CBR:
                        fprintf(out, " %%v%lu ? bb_%lu : bb_%lu",
                                (unsigned long)ins->src1,
                                (unsigned long)ins->bb_true,
                                (unsigned long)ins->bb_false);
                        break;
                    case CCC_IR_OP_CALL: {
                        utility_u32_t ai;
                        if (ins->sym_name) fprintf(out, " @%s(", ins->sym_name);
                        else fprintf(out, " %%v%lu(", (unsigned long)ins->src1);
                        for (ai = 0U; ai < ins->aux_u32; ai++) {
                            fprintf(out, "%s%%v%lu", (ai > 0U) ? ", " : "",
                                    (unsigned long)(ins->call_args ? ins->call_args[ai] : 0U));
                        }
                        fprintf(out, ")");
                        break;
                    }
                    case CCC_IR_OP_RET:
                        if (ins->src1 != CCC_IR_VREG_NONE) {
                            fprintf(out, " %%v%lu", (unsigned long)ins->src1);
                        }
                        break;
                    default:
                        if (ins->src1 != CCC_IR_VREG_NONE) fprintf(out, " %%v%lu", (unsigned long)ins->src1);
                        if (ins->src2 != CCC_IR_VREG_NONE) fprintf(out, ", %%v%lu", (unsigned long)ins->src2);
                        break;
                }
                fprintf(out, "\n");
            }
        }
        fprintf(out, "}\n");
    }
    return UTILITY_SUCCESS;
}
