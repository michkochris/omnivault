/******************************************************************************
- Filename:    utility_ccc_codegen_x64.c
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Layer 0 Clean-Room SysV AMD64 LP64 Code Generator (`ccc_codegen`).
               Emits native x86_64 machine code directly into `ccc_elf64_obj_t`
               with 16-byte stack alignment, SSE2 scalar doubles, `.rela.data`
               R_X86_64_64 static pointer relocations, and NX `.note.GNU-stack`.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_ccc_codegen_x64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * x86_64 Byte Emission Helpers
 * ============================================================================ */

static void x_u8(ccc_elf_buf_t *t, unsigned char b) {
    (void)ccc_elf64_buf_append_u8(t, b);
}

static void x_i32(ccc_elf_buf_t *t, utility_i32_t v) {
    (void)ccc_elf64_buf_append_u32(t, (utility_u32_t)v);
}

static void x_u64(ccc_elf_buf_t *t, utility_u64_t v) {
    (void)ccc_elf64_buf_append_u64(t, v);
}

static void x_patch_i32(ccc_elf_buf_t *t, size_t off, utility_i32_t v) {
    utility_u32_t u = (utility_u32_t)v;
    if (off + 4U > t->len) return;
    t->data[off + 0U] = (unsigned char)(u & 0xFFU);
    t->data[off + 1U] = (unsigned char)((u >> 8) & 0xFFU);
    t->data[off + 2U] = (unsigned char)((u >> 16) & 0xFFU);
    t->data[off + 3U] = (unsigned char)((u >> 24) & 0xFFU);
}

/* mov reg64, [rbp + disp32] */
static void x_load_rbp_rax(ccc_elf_buf_t *t, utility_i32_t disp) {
    x_u8(t, 0x48U); x_u8(t, 0x8BU); x_u8(t, 0x85U); x_i32(t, disp);
}

static void x_load_rbp_rcx(ccc_elf_buf_t *t, utility_i32_t disp) {
    x_u8(t, 0x48U); x_u8(t, 0x8BU); x_u8(t, 0x8DU); x_i32(t, disp);
}

static void x_store_rbp_rax(ccc_elf_buf_t *t, utility_i32_t disp) {
    x_u8(t, 0x48U); x_u8(t, 0x89U); x_u8(t, 0x85U); x_i32(t, disp);
}

static void x_lea_rbp_rax(ccc_elf_buf_t *t, utility_i32_t disp) {
    x_u8(t, 0x48U); x_u8(t, 0x8DU); x_u8(t, 0x85U); x_i32(t, disp);
}

/* movsd xmm0/xmm1, [rbp + disp32] and store */
static void x_load_rbp_xmm0(ccc_elf_buf_t *t, utility_i32_t disp) {
    x_u8(t, 0xF2U); x_u8(t, 0x0FU); x_u8(t, 0x10U); x_u8(t, 0x85U); x_i32(t, disp);
}

static void x_load_rbp_xmm1(ccc_elf_buf_t *t, utility_i32_t disp) {
    x_u8(t, 0xF2U); x_u8(t, 0x0FU); x_u8(t, 0x10U); x_u8(t, 0x8DU); x_i32(t, disp);
}

static void x_store_rbp_xmm0(ccc_elf_buf_t *t, utility_i32_t disp) {
    x_u8(t, 0xF2U); x_u8(t, 0x0FU); x_u8(t, 0x11U); x_u8(t, 0x85U); x_i32(t, disp);
}

/* Load integer argument register idx (0..5: rdi,rsi,rdx,rcx,r8,r9) from [rbp + disp] */
static void x_load_rbp_argreg(ccc_elf_buf_t *t, unsigned int idx, utility_i32_t disp) {
    switch (idx) {
        case 0U: x_u8(t, 0x48U); x_u8(t, 0x8BU); x_u8(t, 0xBDU); x_i32(t, disp); break; /* rdi */
        case 1U: x_u8(t, 0x48U); x_u8(t, 0x8BU); x_u8(t, 0xB5U); x_i32(t, disp); break; /* rsi */
        case 2U: x_u8(t, 0x48U); x_u8(t, 0x8BU); x_u8(t, 0x95U); x_i32(t, disp); break; /* rdx */
        case 3U: x_u8(t, 0x48U); x_u8(t, 0x8BU); x_u8(t, 0x8DU); x_i32(t, disp); break; /* rcx */
        case 4U: x_u8(t, 0x4CU); x_u8(t, 0x8BU); x_u8(t, 0x85U); x_i32(t, disp); break; /* r8  */
        case 5U: x_u8(t, 0x4CU); x_u8(t, 0x8BU); x_u8(t, 0x8DU); x_i32(t, disp); break; /* r9  */
        default: break;
    }
}

/* Store incoming integer argument register idx (0..5) into [rbp + disp] */
static void x_store_argreg_rbp(ccc_elf_buf_t *t, unsigned int idx, utility_i32_t disp) {
    switch (idx) {
        case 0U: x_u8(t, 0x48U); x_u8(t, 0x89U); x_u8(t, 0xBDU); x_i32(t, disp); break; /* rdi */
        case 1U: x_u8(t, 0x48U); x_u8(t, 0x89U); x_u8(t, 0xB5U); x_i32(t, disp); break; /* rsi */
        case 2U: x_u8(t, 0x48U); x_u8(t, 0x89U); x_u8(t, 0x95U); x_i32(t, disp); break; /* rdx */
        case 3U: x_u8(t, 0x48U); x_u8(t, 0x89U); x_u8(t, 0x8DU); x_i32(t, disp); break; /* rcx */
        case 4U: x_u8(t, 0x4CU); x_u8(t, 0x89U); x_u8(t, 0x85U); x_i32(t, disp); break; /* r8  */
        case 5U: x_u8(t, 0x4CU); x_u8(t, 0x89U); x_u8(t, 0x8DU); x_i32(t, disp); break; /* r9  */
        default: break;
    }
}

/* Load/store xmm0..xmm7 to/from [rbp + disp] */
static void x_load_rbp_xmmn(ccc_elf_buf_t *t, unsigned int idx, utility_i32_t disp) {
    if (idx > 7U) return;
    x_u8(t, 0xF2U); x_u8(t, 0x0FU); x_u8(t, 0x10U);
    x_u8(t, (unsigned char)(0x85U | (idx << 3)));
    x_i32(t, disp);
}

static void x_store_xmmn_rbp(ccc_elf_buf_t *t, unsigned int idx, utility_i32_t disp) {
    if (idx > 7U) return;
    x_u8(t, 0xF2U); x_u8(t, 0x0FU); x_u8(t, 0x11U);
    x_u8(t, (unsigned char)(0x85U | (idx << 3)));
    x_i32(t, disp);
}

/* ============================================================================
 * Branch Patch List
 * ============================================================================ */

typedef struct {
    size_t        patch_off; /* byte offset of rel32 in .text */
    utility_u32_t target_bb; /* target basic block index */
} x64_jmp_fix_t;

/* ============================================================================
 * Emit Globals (.rodata, .data + .rela.data R_X86_64_64, .bss)
 * ============================================================================ */

static utility_error_t x64_emit_globals(const ccc_ir_module_t *mod, ccc_elf64_obj_t *obj) {
    size_t i, k;
    for (i = 0U; i < mod->global_count; i++) {
        const ccc_ir_global_t *g = &mod->globals[i];
        utility_u32_t bind = g->is_static ? CCC_STB_LOCAL : CCC_STB_GLOBAL;
        size_t align = (g->align > 0U) ? (size_t)g->align : 1U;

        if (g->is_bss) {
            size_t rem = obj->bss_size % align;
            if (rem != 0U) obj->bss_size += (align - rem);
            (void)ccc_elf64_define_sym(obj, g->name, CCC_ELF_SEC_BSS, bind,
                                       CCC_STT_OBJECT, (utility_u64_t)obj->bss_size,
                                       (utility_u64_t)g->size);
            obj->bss_size += (size_t)g->size;
        } else if (g->raw_bytes != NULL && g->is_rodata && !g->has_ptr_reloc) {
            size_t off;
            (void)ccc_elf64_buf_align(&obj->rodata, align, 0U);
            off = obj->rodata.len;
            (void)ccc_elf64_buf_append(&obj->rodata, g->raw_bytes, g->raw_len);
            (void)ccc_elf64_define_sym(obj, g->name, CCC_ELF_SEC_RODATA, bind,
                                       CCC_STT_OBJECT, (utility_u64_t)off,
                                       (utility_u64_t)g->raw_len);
        } else {
            /* Emit into .data (forced for pointer-bearing PIE descriptors) or .rodata */
            int use_ro = (g->is_rodata && !g->has_ptr_reloc) ? 1 : 0;
            ccc_elf_buf_t *sec = use_ro ? &obj->rodata : &obj->data;
            utility_u32_t sec_id = use_ro ? CCC_ELF_SEC_RODATA : CCC_ELF_SEC_DATA;
            size_t start_off;

            (void)ccc_elf64_buf_align(sec, align, 0U);
            start_off = sec->len;

            for (k = 0U; k < g->init_count; k++) {
                const ccc_ir_init_item_t *it = &g->inits[k];
                if (it->kind == (utility_u32_t)CCC_IR_INIT_ZERO) {
                    (void)ccc_elf64_buf_append(sec, NULL, (size_t)it->size);
                } else if (it->kind == (utility_u32_t)CCC_IR_INIT_INT) {
                    if (it->size == 1U) {
                        (void)ccc_elf64_buf_append_u8(sec, (unsigned char)(it->imm_u64 & 0xFFUL));
                    } else if (it->size == 2U) {
                        unsigned char le[2];
                        le[0] = (unsigned char)(it->imm_u64 & 0xFFUL);
                        le[1] = (unsigned char)((it->imm_u64 >> 8) & 0xFFUL);
                        (void)ccc_elf64_buf_append(sec, le, 2U);
                    } else if (it->size == 4U) {
                        (void)ccc_elf64_buf_append_u32(sec, (utility_u32_t)it->imm_u64);
                    } else {
                        (void)ccc_elf64_buf_append_u64(sec, it->imm_u64);
                    }
                } else if (it->kind == (utility_u32_t)CCC_IR_INIT_F64) {
                    utility_u64_t bits = 0UL;
                    memcpy(&bits, &it->imm_f64, sizeof(bits));
                    (void)ccc_elf64_buf_append_u64(sec, bits);
                } else if (it->kind == (utility_u32_t)CCC_IR_INIT_PTR) {
                    size_t roff = sec->len;
                    (void)ccc_elf64_buf_append_u64(sec, 0UL);
                    if (it->sym_name) {
                        (void)ccc_elf64_add_rela_data(obj, (utility_u64_t)roff,
                                                      it->sym_name, CCC_R_X86_64_64,
                                                      it->addend);
                    }
                }
            }

            /* Pad remaining bytes if declared size > emitted init bytes */
            if (sec->len - start_off < (size_t)g->size) {
                (void)ccc_elf64_buf_append(sec, NULL, (size_t)g->size - (sec->len - start_off));
            }

            (void)ccc_elf64_define_sym(obj, g->name, sec_id, bind,
                                       CCC_STT_OBJECT, (utility_u64_t)start_off,
                                       (utility_u64_t)g->size);
        }
    }
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * Emit Single Function (SysV AMD64 LP64)
 * ============================================================================ */

static utility_error_t x64_emit_func(const ccc_ir_func_t *fn, ccc_elf64_obj_t *obj) {
    ccc_elf_buf_t *t = &obj->text;
    size_t fn_start, bi, ii;
    utility_u32_t nv = fn->next_vreg + 1U;
    utility_i32_t *vreg_off = (utility_i32_t *)calloc(nv, sizeof(utility_i32_t));
    utility_u32_t *vreg_ty  = (utility_u32_t *)calloc(nv, sizeof(utility_u32_t));
    size_t        *bb_offs  = (size_t *)calloc(fn->block_count + 1U, sizeof(size_t));
    x64_jmp_fix_t *fixups   = NULL;
    size_t         fix_cnt  = 0U;
    size_t         fix_cap  = 0U;
    size_t        *ret_fix  = NULL;
    size_t         ret_cnt  = 0U;
    size_t         ret_cap  = 0U;
    utility_i32_t  cur_frame = 0;
    utility_u32_t  v;
    size_t         sub_rsp_patch;

    if (!vreg_off || !vreg_ty || !bb_offs) {
        free(vreg_off); free(vreg_ty); free(bb_offs);
        return UTILITY_ERROR_MEMORY_ALLOCATION;
    }

    /* Record parameter types */
    for (v = 0U; v < fn->param_count; v++) {
        if (fn->param_vregs[v] < nv) vreg_ty[fn->param_vregs[v]] = fn->param_tys[v];
    }
    /* Record instruction result types */
    for (bi = 0U; bi < fn->block_count; bi++) {
        for (ii = 0U; ii < fn->blocks[bi].inst_count; ii++) {
            const ccc_ir_inst_t *ins = &fn->blocks[bi].insts[ii];
            if (ins->dst > 0U && ins->dst < nv) vreg_ty[ins->dst] = ins->ty;
        }
    }

    /* Assign 8-byte stack slots for every vreg */
    for (v = 1U; v < nv; v++) {
        cur_frame += 8;
        vreg_off[v] = -cur_frame;
    }

    /* Align function entry to 16 bytes in .text */
    (void)ccc_elf64_buf_align(t, 16U, 0x90U);
    fn_start = t->len;

    /* Prologue: push rbp; mov rbp, rsp; sub rsp, imm32 (patched at end) */
    x_u8(t, 0x55U);
    x_u8(t, 0x48U); x_u8(t, 0x89U); x_u8(t, 0xE5U);
    x_u8(t, 0x48U); x_u8(t, 0x81U); x_u8(t, 0xECU);
    sub_rsp_patch = t->len;
    x_i32(t, 0);

    /* Spill incoming SysV AMD64 parameters into their vreg slots */
    {
        unsigned int int_idx = 0U;
        unsigned int xmm_idx = 0U;
        utility_i32_t stk_arg_off = 16; /* [rbp + 16] is first stack arg */
        utility_u32_t pi;
        for (pi = 0U; pi < fn->param_count; pi++) {
            utility_u32_t pv = fn->param_vregs[pi];
            utility_u32_t pt = fn->param_tys[pi];
            if (pt == (utility_u32_t)CCC_IR_TY_F64) {
                if (xmm_idx < 8U) {
                    x_store_xmmn_rbp(t, xmm_idx++, vreg_off[pv]);
                } else {
                    x_load_rbp_rax(t, stk_arg_off);
                    x_store_rbp_rax(t, vreg_off[pv]);
                    stk_arg_off += 8;
                }
            } else {
                if (int_idx < 6U) {
                    x_store_argreg_rbp(t, int_idx++, vreg_off[pv]);
                } else {
                    x_load_rbp_rax(t, stk_arg_off);
                    x_store_rbp_rax(t, vreg_off[pv]);
                    stk_arg_off += 8;
                }
            }
        }
    }

    /* Emit basic blocks */
    for (bi = 0U; bi < fn->block_count; bi++) {
        const ccc_ir_bb_t *bb = &fn->blocks[bi];
        bb_offs[bi] = t->len;

        for (ii = 0U; ii < bb->inst_count; ii++) {
            const ccc_ir_inst_t *ins = &bb->insts[ii];
            switch ((ccc_ir_op_t)ins->op) {
                case CCC_IR_OP_NOP:
                    break;

                case CCC_IR_OP_CONST_I64:
                    /* movabs rax, imm64; mov [rbp+dst], rax */
                    x_u8(t, 0x48U); x_u8(t, 0xB8U); x_u64(t, (utility_u64_t)ins->imm_i64);
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_CONST_F64: {
                    utility_u64_t bits = 0UL;
                    memcpy(&bits, &ins->imm_f64, sizeof(bits));
                    x_u8(t, 0x48U); x_u8(t, 0xB8U); x_u64(t, bits);
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;
                }

                case CCC_IR_OP_CONST_ADDR:
                    /* lea rax, [rip + disp32] (R_X86_64_PC32, addend = -4) */
                    x_u8(t, 0x48U); x_u8(t, 0x8DU); x_u8(t, 0x05U);
                    if (ins->sym_name) {
                        (void)ccc_elf64_add_rela_text(obj, (utility_u64_t)t->len,
                                                      ins->sym_name, CCC_R_X86_64_PC32, -4L);
                    }
                    x_i32(t, 0);
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_COPY:
                    x_load_rbp_rax(t, vreg_off[ins->src1]);
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_ALLOCA: {
                    utility_i32_t sz = (ins->imm_i64 > 0L) ? (utility_i32_t)ins->imm_i64 : 8;
                    utility_i32_t al = (ins->aux_u32 > 0U) ? (utility_i32_t)ins->aux_u32 : 8;
                    if (al < 8) al = 8;
                    sz = (sz + 7) & ~7;
                    cur_frame += sz;
                    if ((cur_frame % al) != 0) cur_frame += (al - (cur_frame % al));
                    x_lea_rbp_rax(t, -cur_frame);
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;
                }

                case CCC_IR_OP_GEP:
                    x_load_rbp_rax(t, vreg_off[ins->src1]);
                    if (ins->imm_i64 != 0L) {
                        /* movabs rcx, imm64; add rax, rcx */
                        x_u8(t, 0x48U); x_u8(t, 0xB9U); x_u64(t, (utility_u64_t)ins->imm_i64);
                        x_u8(t, 0x48U); x_u8(t, 0x01U); x_u8(t, 0xC8U);
                    }
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_LOAD:
                    x_load_rbp_rax(t, vreg_off[ins->src1]);
                    switch ((ccc_ir_type_t)ins->ty) {
                        case CCC_IR_TY_I8:  x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0xBEU); x_u8(t, 0x00U); break;
                        case CCC_IR_TY_U8:  x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0xB6U); x_u8(t, 0x00U); break;
                        case CCC_IR_TY_I16: x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0xBFU); x_u8(t, 0x00U); break;
                        case CCC_IR_TY_U16: x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0xB7U); x_u8(t, 0x00U); break;
                        case CCC_IR_TY_I32: x_u8(t, 0x48U); x_u8(t, 0x63U); x_u8(t, 0x00U); break;
                        case CCC_IR_TY_U32: x_u8(t, 0x8BU); x_u8(t, 0x00U); break;
                        default:            x_u8(t, 0x48U); x_u8(t, 0x8BU); x_u8(t, 0x00U); break;
                    }
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_STORE:
                    x_load_rbp_rax(t, vreg_off[ins->src1]);
                    x_load_rbp_rcx(t, vreg_off[ins->src2]);
                    switch ((ccc_ir_type_t)ins->ty) {
                        case CCC_IR_TY_I8:
                        case CCC_IR_TY_U8:  x_u8(t, 0x88U); x_u8(t, 0x08U); break;
                        case CCC_IR_TY_I16:
                        case CCC_IR_TY_U16: x_u8(t, 0x66U); x_u8(t, 0x89U); x_u8(t, 0x08U); break;
                        case CCC_IR_TY_I32:
                        case CCC_IR_TY_U32: x_u8(t, 0x89U); x_u8(t, 0x08U); break;
                        default:            x_u8(t, 0x48U); x_u8(t, 0x89U); x_u8(t, 0x08U); break;
                    }
                    break;

                case CCC_IR_OP_CAST:
                    x_load_rbp_rax(t, vreg_off[ins->src1]);
                    switch ((ccc_ir_type_t)ins->ty) {
                        case CCC_IR_TY_I8:  x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0xBEU); x_u8(t, 0xC0U); break;
                        case CCC_IR_TY_U8:  x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0xB6U); x_u8(t, 0xC0U); break;
                        case CCC_IR_TY_I16: x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0xBFU); x_u8(t, 0xC0U); break;
                        case CCC_IR_TY_U16: x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0xB7U); x_u8(t, 0xC0U); break;
                        case CCC_IR_TY_I32: x_u8(t, 0x48U); x_u8(t, 0x63U); x_u8(t, 0xC0U); break;
                        case CCC_IR_TY_U32: x_u8(t, 0x89U); x_u8(t, 0xC0U); break;
                        default: break;
                    }
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_ADD:
                case CCC_IR_OP_SUB:
                case CCC_IR_OP_MUL:
                case CCC_IR_OP_SDIV:
                case CCC_IR_OP_UDIV:
                case CCC_IR_OP_SREM:
                case CCC_IR_OP_UREM:
                case CCC_IR_OP_AND:
                case CCC_IR_OP_OR:
                case CCC_IR_OP_XOR:
                case CCC_IR_OP_SHL:
                case CCC_IR_OP_SHR:
                case CCC_IR_OP_SAR:
                    x_load_rbp_rax(t, vreg_off[ins->src1]);
                    x_load_rbp_rcx(t, vreg_off[ins->src2]);
                    switch ((ccc_ir_op_t)ins->op) {
                        case CCC_IR_OP_ADD:  x_u8(t, 0x48U); x_u8(t, 0x01U); x_u8(t, 0xC8U); break;
                        case CCC_IR_OP_SUB:  x_u8(t, 0x48U); x_u8(t, 0x29U); x_u8(t, 0xC8U); break;
                        case CCC_IR_OP_MUL:  x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0xAFU); x_u8(t, 0xC1U); break;
                        case CCC_IR_OP_SDIV: x_u8(t, 0x48U); x_u8(t, 0x99U); x_u8(t, 0x48U); x_u8(t, 0xF7U); x_u8(t, 0xF9U); break;
                        case CCC_IR_OP_SREM: x_u8(t, 0x48U); x_u8(t, 0x99U); x_u8(t, 0x48U); x_u8(t, 0xF7U); x_u8(t, 0xF9U);
                                             x_u8(t, 0x48U); x_u8(t, 0x89U); x_u8(t, 0xD0U); break;
                        case CCC_IR_OP_UDIV: x_u8(t, 0x48U); x_u8(t, 0x31U); x_u8(t, 0xD2U); x_u8(t, 0x48U); x_u8(t, 0xF7U); x_u8(t, 0xF1U); break;
                        case CCC_IR_OP_UREM: x_u8(t, 0x48U); x_u8(t, 0x31U); x_u8(t, 0xD2U); x_u8(t, 0x48U); x_u8(t, 0xF7U); x_u8(t, 0xF1U);
                                             x_u8(t, 0x48U); x_u8(t, 0x89U); x_u8(t, 0xD0U); break;
                        case CCC_IR_OP_AND:  x_u8(t, 0x48U); x_u8(t, 0x21U); x_u8(t, 0xC8U); break;
                        case CCC_IR_OP_OR:   x_u8(t, 0x48U); x_u8(t, 0x09U); x_u8(t, 0xC8U); break;
                        case CCC_IR_OP_XOR:  x_u8(t, 0x48U); x_u8(t, 0x31U); x_u8(t, 0xC8U); break;
                        case CCC_IR_OP_SHL:  x_u8(t, 0x48U); x_u8(t, 0xD3U); x_u8(t, 0xE0U); break;
                        case CCC_IR_OP_SHR:  x_u8(t, 0x48U); x_u8(t, 0xD3U); x_u8(t, 0xE8U); break;
                        case CCC_IR_OP_SAR:  x_u8(t, 0x48U); x_u8(t, 0xD3U); x_u8(t, 0xF8U); break;
                        default: break;
                    }
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_NEG:
                    x_load_rbp_rax(t, vreg_off[ins->src1]);
                    x_u8(t, 0x48U); x_u8(t, 0xF7U); x_u8(t, 0xD8U);
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_NOT:
                    x_load_rbp_rax(t, vreg_off[ins->src1]);
                    x_u8(t, 0x48U); x_u8(t, 0xF7U); x_u8(t, 0xD0U);
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_FADD:
                case CCC_IR_OP_FSUB:
                case CCC_IR_OP_FMUL:
                case CCC_IR_OP_FDIV:
                    x_load_rbp_xmm0(t, vreg_off[ins->src1]);
                    x_load_rbp_xmm1(t, vreg_off[ins->src2]);
                    x_u8(t, 0xF2U); x_u8(t, 0x0FU);
                    if (ins->op == (utility_u32_t)CCC_IR_OP_FADD) x_u8(t, 0x58U);
                    else if (ins->op == (utility_u32_t)CCC_IR_OP_FSUB) x_u8(t, 0x5CU);
                    else if (ins->op == (utility_u32_t)CCC_IR_OP_FMUL) x_u8(t, 0x59U);
                    else x_u8(t, 0x5EU);
                    x_u8(t, 0xC1U);
                    x_store_rbp_xmm0(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_FNEG:
                    x_load_rbp_rax(t, vreg_off[ins->src1]);
                    x_u8(t, 0x48U); x_u8(t, 0xB9U); x_u64(t, 0x8000000000000000UL);
                    x_u8(t, 0x48U); x_u8(t, 0x31U); x_u8(t, 0xC8U);
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_I64_TO_F64:
                    x_load_rbp_rax(t, vreg_off[ins->src1]);
                    x_u8(t, 0xF2U); x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0x2AU); x_u8(t, 0xC0U);
                    x_store_rbp_xmm0(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_F64_TO_I64:
                    x_load_rbp_xmm0(t, vreg_off[ins->src1]);
                    x_u8(t, 0xF2U); x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0x2CU); x_u8(t, 0xC0U);
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;

                case CCC_IR_OP_CMP_EQ:
                case CCC_IR_OP_CMP_NE:
                case CCC_IR_OP_CMP_SLT:
                case CCC_IR_OP_CMP_SLE:
                case CCC_IR_OP_CMP_SGT:
                case CCC_IR_OP_CMP_SGE:
                case CCC_IR_OP_CMP_ULT:
                case CCC_IR_OP_CMP_ULE:
                case CCC_IR_OP_CMP_UGT:
                case CCC_IR_OP_CMP_UGE: {
                    unsigned char cc = 0x94U;
                    x_load_rbp_rax(t, vreg_off[ins->src1]);
                    x_load_rbp_rcx(t, vreg_off[ins->src2]);
                    x_u8(t, 0x48U); x_u8(t, 0x39U); x_u8(t, 0xC8U); /* cmp rax, rcx */
                    switch ((ccc_ir_op_t)ins->op) {
                        case CCC_IR_OP_CMP_EQ:  cc = 0x94U; break;
                        case CCC_IR_OP_CMP_NE:  cc = 0x95U; break;
                        case CCC_IR_OP_CMP_SLT: cc = 0x9CU; break;
                        case CCC_IR_OP_CMP_SLE: cc = 0x9EU; break;
                        case CCC_IR_OP_CMP_SGT: cc = 0x9FU; break;
                        case CCC_IR_OP_CMP_SGE: cc = 0x9DU; break;
                        case CCC_IR_OP_CMP_ULT: cc = 0x92U; break;
                        case CCC_IR_OP_CMP_ULE: cc = 0x96U; break;
                        case CCC_IR_OP_CMP_UGT: cc = 0x97U; break;
                        case CCC_IR_OP_CMP_UGE: cc = 0x93U; break;
                        default: break;
                    }
                    x_u8(t, 0x0FU); x_u8(t, cc); x_u8(t, 0xC0U);
                    x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0xB6U); x_u8(t, 0xC0U);
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;
                }

                case CCC_IR_OP_FCMP_EQ:
                case CCC_IR_OP_FCMP_LT:
                case CCC_IR_OP_FCMP_LE: {
                    unsigned char cc = (ins->op == (utility_u32_t)CCC_IR_OP_FCMP_EQ) ? 0x94U
                                     : ((ins->op == (utility_u32_t)CCC_IR_OP_FCMP_LT) ? 0x92U : 0x96U);
                    x_load_rbp_xmm0(t, vreg_off[ins->src1]);
                    x_load_rbp_xmm1(t, vreg_off[ins->src2]);
                    x_u8(t, 0x66U); x_u8(t, 0x0FU); x_u8(t, 0x2EU); x_u8(t, 0xC1U);
                    x_u8(t, 0x0FU); x_u8(t, cc); x_u8(t, 0xC0U);
                    x_u8(t, 0x48U); x_u8(t, 0x0FU); x_u8(t, 0xB6U); x_u8(t, 0xC0U);
                    x_store_rbp_rax(t, vreg_off[ins->dst]);
                    break;
                }

                case CCC_IR_OP_BR: {
                    x_u8(t, 0xE9U);
                    if (fix_cnt >= fix_cap) {
                        size_t nc = (fix_cap == 0U) ? 16U : (fix_cap * 2U);
                        x64_jmp_fix_t *nf = (x64_jmp_fix_t *)realloc(fixups, nc * sizeof(x64_jmp_fix_t));
                        if (nf) { fixups = nf; fix_cap = nc; }
                    }
                    if (fix_cnt < fix_cap) {
                        fixups[fix_cnt].patch_off = t->len;
                        fixups[fix_cnt].target_bb = ins->bb_true;
                        fix_cnt++;
                    }
                    x_i32(t, 0);
                    break;
                }

                case CCC_IR_OP_CBR: {
                    x_load_rbp_rax(t, vreg_off[ins->src1]);
                    x_u8(t, 0x48U); x_u8(t, 0x85U); x_u8(t, 0xC0U); /* test rax, rax */
                    x_u8(t, 0x0FU); x_u8(t, 0x85U);                 /* jne rel32 */
                    if (fix_cnt + 2U >= fix_cap) {
                        size_t nc = (fix_cap == 0U) ? 16U : (fix_cap * 2U);
                        x64_jmp_fix_t *nf = (x64_jmp_fix_t *)realloc(fixups, nc * sizeof(x64_jmp_fix_t));
                        if (nf) { fixups = nf; fix_cap = nc; }
                    }
                    if (fix_cnt < fix_cap) {
                        fixups[fix_cnt].patch_off = t->len;
                        fixups[fix_cnt].target_bb = ins->bb_true;
                        fix_cnt++;
                    }
                    x_i32(t, 0);
                    x_u8(t, 0xE9U);                                 /* jmp rel32 */
                    if (fix_cnt < fix_cap) {
                        fixups[fix_cnt].patch_off = t->len;
                        fixups[fix_cnt].target_bb = ins->bb_false;
                        fix_cnt++;
                    }
                    x_i32(t, 0);
                    break;
                }

                case CCC_IR_OP_CALL: {
                    utility_u32_t int_args[CCC_IR_MAX_CALL_ARGS];
                    utility_u32_t xmm_args[CCC_IR_MAX_CALL_ARGS];
                    utility_u32_t stk_args[CCC_IR_MAX_CALL_ARGS];
                    unsigned int n_int = 0U, n_xmm = 0U, n_stk = 0U;
                    utility_u32_t ai;
                    utility_i32_t pushed = 0;

                    for (ai = 0U; ai < ins->aux_u32 && ins->call_args; ai++) {
                        utility_u32_t av = ins->call_args[ai];
                        utility_u32_t at = (av < nv) ? vreg_ty[av] : (utility_u32_t)CCC_IR_TY_I64;
                        if (at == (utility_u32_t)CCC_IR_TY_F64) {
                            if (n_xmm < 8U) xmm_args[n_xmm++] = av;
                            else stk_args[n_stk++] = av;
                        } else {
                            if (n_int < 6U) int_args[n_int++] = av;
                            else stk_args[n_stk++] = av;
                        }
                    }

                    /* Keep strict 16-byte RSP alignment before call */
                    if ((n_stk & 1U) != 0U) {
                        x_u8(t, 0x48U); x_u8(t, 0x83U); x_u8(t, 0xECU); x_u8(t, 0x08U); /* sub rsp, 8 */
                        pushed += 8;
                    }
                    for (ai = n_stk; ai > 0U; ai--) {
                        x_load_rbp_rax(t, vreg_off[stk_args[ai - 1U]]);
                        x_u8(t, 0x50U); /* push rax */
                        pushed += 8;
                    }
                    for (ai = 0U; ai < n_xmm; ai++) {
                        x_load_rbp_xmmn(t, ai, vreg_off[xmm_args[ai]]);
                    }
                    for (ai = 0U; ai < n_int; ai++) {
                        x_load_rbp_argreg(t, ai, vreg_off[int_args[ai]]);
                    }
                    /* mov al, n_xmm (SysV variadic ABI) */
                    x_u8(t, 0xB0U); x_u8(t, (unsigned char)n_xmm);

                    if (ins->sym_name) {
                        x_u8(t, 0xE8U); /* call rel32 */
                        (void)ccc_elf64_add_rela_text(obj, (utility_u64_t)t->len,
                                                      ins->sym_name, CCC_R_X86_64_PLT32, -4L);
                        x_i32(t, 0);
                    } else {
                        x_load_rbp_rax(t, vreg_off[ins->src1]);
                        x_u8(t, 0xFFU); x_u8(t, 0xD0U); /* call rax */
                    }

                    if (pushed > 0) {
                        x_u8(t, 0x48U); x_u8(t, 0x81U); x_u8(t, 0xC4U); x_i32(t, pushed); /* add rsp, pushed */
                    }
                    if (ins->dst != CCC_IR_VREG_NONE) {
                        if (ins->ty == (utility_u32_t)CCC_IR_TY_F64) {
                            x_store_rbp_xmm0(t, vreg_off[ins->dst]);
                        } else {
                            x_store_rbp_rax(t, vreg_off[ins->dst]);
                        }
                    }
                    break;
                }

                case CCC_IR_OP_RET:
                    if (ins->src1 != CCC_IR_VREG_NONE) {
                        if (fn->ret_ty == (utility_u32_t)CCC_IR_TY_F64) {
                            x_load_rbp_xmm0(t, vreg_off[ins->src1]);
                        } else {
                            x_load_rbp_rax(t, vreg_off[ins->src1]);
                        }
                    }
                    x_u8(t, 0xE9U);
                    if (ret_cnt >= ret_cap) {
                        size_t nc = (ret_cap == 0U) ? 8U : (ret_cap * 2U);
                        size_t *nr = (size_t *)realloc(ret_fix, nc * sizeof(size_t));
                        if (nr) { ret_fix = nr; ret_cap = nc; }
                    }
                    if (ret_cnt < ret_cap) ret_fix[ret_cnt++] = t->len;
                    x_i32(t, 0);
                    break;

                default:
                    break;
            }
        }
    }

    /* Function Epilogue */
    {
        size_t epi_off = t->len;
        size_t i;
        x_u8(t, 0x48U); x_u8(t, 0x89U); x_u8(t, 0xECU); /* mov rsp, rbp */
        x_u8(t, 0x5DU);                                 /* pop rbp */
        x_u8(t, 0xC3U);                                 /* ret */

        /* Patch frame size rounded up to 16-byte multiple */
        cur_frame = (cur_frame + 15) & ~15;
        x_patch_i32(t, sub_rsp_patch, cur_frame);

        /* Patch block branches */
        for (i = 0U; i < fix_cnt; i++) {
            utility_u32_t tb = fixups[i].target_bb;
            if (tb < fn->block_count) {
                utility_i32_t rel = (utility_i32_t)((long)bb_offs[tb] - (long)(fixups[i].patch_off + 4U));
                x_patch_i32(t, fixups[i].patch_off, rel);
            }
        }
        /* Patch return jumps to epilogue */
        for (i = 0U; i < ret_cnt; i++) {
            utility_i32_t rel = (utility_i32_t)((long)epi_off - (long)(ret_fix[i] + 4U));
            x_patch_i32(t, ret_fix[i], rel);
        }
    }

    (void)ccc_elf64_define_sym(obj, fn->name, CCC_ELF_SEC_TEXT,
                               fn->is_static ? CCC_STB_LOCAL : CCC_STB_GLOBAL,
                               CCC_STT_FUNC, (utility_u64_t)fn_start,
                               (utility_u64_t)(t->len - fn_start));

    free(vreg_off);
    free(vreg_ty);
    free(bb_offs);
    free(fixups);
    free(ret_fix);
    return UTILITY_SUCCESS;
}

utility_error_t ccc_codegen_x64_emit_module(const ccc_ir_module_t *mod, ccc_elf64_obj_t *out_obj) {
    size_t i;
    utility_error_t rc;
    if (!mod || !mod->initialized || !out_obj) return UTILITY_ERROR_INVALID_INPUT;
    rc = x64_emit_globals(mod, out_obj);
    if (rc != UTILITY_SUCCESS) return rc;
    for (i = 0U; i < mod->func_count; i++) {
        rc = x64_emit_func(&mod->funcs[i], out_obj);
        if (rc != UTILITY_SUCCESS) return rc;
    }
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * End-to-End C89 -> ELF64 `.o` Driver
 * ============================================================================ */

utility_error_t ccc_c_compile_mem_to_obj(
    const char *src,
    size_t src_len,
    const char *logical_name,
    const char *const *inc_dirs,
    size_t inc_count,
    const char *const *sys_dirs,
    size_t sys_count,
    const char *out_obj_path,
    utility_diag_bag_t *opt_diag
) {
    ccc_pp_ctx_t pp;
    ccc_pp_cfg_t cfg;
    ccc_c89_ctx_t c89;
    ccc_c89_tu_t tu;
    ccc_ir_module_t mod;
    ccc_elf64_obj_t obj;
    utility_error_t rc;
    size_t i;

    if (!src || !out_obj_path) return UTILITY_ERROR_INVALID_INPUT;

    memset(&pp, 0, sizeof(pp));
    memset(&c89, 0, sizeof(c89));
    memset(&tu, 0, sizeof(tu));
    memset(&mod, 0, sizeof(mod));
    ccc_elf64_init(&obj);

    cfg = ccc_pp_cfg_default();
    rc = ccc_pp_init(&pp, &cfg);
    if (rc != UTILITY_SUCCESS) return rc;
    for (i = 0U; i < inc_count; i++) {
        if (inc_dirs && inc_dirs[i]) (void)ccc_pp_add_include_dir(&pp, inc_dirs[i]);
    }
    for (i = 0U; i < sys_count; i++) {
        if (sys_dirs && sys_dirs[i]) (void)ccc_pp_add_sys_dir(&pp, sys_dirs[i]);
    }

    {
        utility_slice_t sl;
        sl.data = src;
        sl.len = src_len;
        rc = ccc_pp_run_mem(&pp, logical_name ? logical_name : "<mem>", sl);
    }
    if (rc != UTILITY_SUCCESS || utility_diag_bag_has_errors(&pp.diag)) {
        ccc_pp_destroy(&pp);
        return UTILITY_ERROR_INVALID_INPUT;
    }

    rc = ccc_c89_init(&c89, &pp.arena, &pp.intern, &pp.diag);
    if (rc != UTILITY_SUCCESS) { ccc_pp_destroy(&pp); return rc; }

    rc = ccc_c89_parse_pp_stream(&c89, pp.output.items, pp.output.count, &tu);
    if (rc != UTILITY_SUCCESS || c89.had_error) {
        ccc_c89_destroy(&c89);
        ccc_pp_destroy(&pp);
        return UTILITY_ERROR_INVALID_INPUT;
    }

    rc = ccc_ir_module_init(&mod);
    if (rc == UTILITY_SUCCESS) rc = ccc_ir_lower_tu(&mod, &c89, &tu, opt_diag ? opt_diag : &pp.diag);
    if (rc == UTILITY_SUCCESS) rc = ccc_ir_opt_run(&mod);
    if (rc == UTILITY_SUCCESS) rc = ccc_codegen_x64_emit_module(&mod, &obj);
    if (rc == UTILITY_SUCCESS) rc = ccc_elf64_write_file(&obj, out_obj_path);

    ccc_elf64_destroy(&obj);
    ccc_ir_module_destroy(&mod);
    ccc_c89_destroy(&c89);
    ccc_pp_destroy(&pp);
    return rc;
}

utility_error_t ccc_c_compile_file_to_obj(
    const char *in_c_path,
    const char *const *inc_dirs,
    size_t inc_count,
    const char *const *sys_dirs,
    size_t sys_count,
    const char *out_obj_path,
    utility_diag_bag_t *opt_diag
) {
    FILE *fp;
    long sz;
    char *buf;
    size_t nr;
    utility_error_t rc;

    if (!in_c_path || !out_obj_path) return UTILITY_ERROR_INVALID_INPUT;
    fp = fopen(in_c_path, "rb");
    if (!fp) return UTILITY_ERROR;
    if (fseek(fp, 0L, SEEK_END) != 0) { fclose(fp); return UTILITY_ERROR; }
    sz = ftell(fp);
    if (sz < 0L || fseek(fp, 0L, SEEK_SET) != 0) { fclose(fp); return UTILITY_ERROR; }
    buf = (char *)malloc((size_t)sz + 1U);
    if (!buf) { fclose(fp); return UTILITY_ERROR_MEMORY_ALLOCATION; }
    nr = (sz > 0L) ? fread(buf, 1U, (size_t)sz, fp) : 0U;
    buf[nr] = '\0';
    fclose(fp);

    rc = ccc_c_compile_mem_to_obj(buf, nr, in_c_path, inc_dirs, inc_count,
                                  sys_dirs, sys_count, out_obj_path, opt_diag);
    free(buf);
    return rc;
}
