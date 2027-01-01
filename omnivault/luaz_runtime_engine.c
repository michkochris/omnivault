/******************************************************************************
- Filename:    luaz_runtime_engine.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Clean-Room `luaz` Micro-Lua Register VM Engine, Virtual-Stack
               C89 API, Metatable Dispatch & Module Lifecycle.
               - Zero setjmp/longjmp (explicit status unwind for pcall/xpcall).
               - Lock-free const luaz_prog_t shared across isolated luaz_state_t.
               - Reverse-order fini_fn teardown BEFORE optional Stage-2 dlclose.
               - Pure ANSI C89, zero <ctype.h>, zero external libs, zero libdl.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "luaz_runtime_engine.h"
#include "luaz_bytecode_compiler.h"
#include "luaz_value_core.h"
#include "luaz_table_store.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Upvalue Management
 * ============================================================================ */
static luaz_upval_t *lz_capture_upval(luaz_state_t *L, utility_u32_t stack_idx) {
    luaz_upval_t **pp = &L->open_upvals;
    luaz_upval_t *uv;
    while (*pp && (*pp)->stack_idx > stack_idx) {
        pp = &(*pp)->next_open;
    }
    if (*pp && (*pp)->stack_idx == stack_idx) {
        return *pp;
    }
    uv = (luaz_upval_t *)calloc(1U, sizeof(luaz_upval_t));
    if (!uv) return NULL;
    luaz_obj_link(L, &uv->hdr, LUAZ_OBJ_UPVAL);
    uv->is_open = 1;
    uv->stack_idx = stack_idx;
    uv->closed = luaz_val_nil();
    uv->next_open = *pp;
    *pp = uv;
    return uv;
}

static void lz_close_upvals(luaz_state_t *L, utility_u32_t from_idx) {
    while (L->open_upvals && L->open_upvals->stack_idx >= from_idx) {
        luaz_upval_t *uv = L->open_upvals;
        L->open_upvals = uv->next_open;
        uv->next_open = NULL;
        if (uv->stack_idx < LUAZ_STACK_MAX) {
            uv->closed = L->stack[uv->stack_idx];
        }
        uv->is_open = 0;
    }
}

static luaz_val_t *lz_upval_ptr(luaz_state_t *L, luaz_upval_t *uv) {
    if (uv->is_open && uv->stack_idx < LUAZ_STACK_MAX) {
        return &L->stack[uv->stack_idx];
    }
    return &uv->closed;
}

static luaz_closure_t *lz_closure_new(luaz_state_t *L, const luaz_proto_t *proto) {
    luaz_closure_t *cl = (luaz_closure_t *)calloc(1U, sizeof(luaz_closure_t));
    if (!cl) return NULL;
    luaz_obj_link(L, &cl->hdr, LUAZ_OBJ_CLOSURE);
    cl->proto = proto;
    cl->upval_count = proto->upval_count;
    if (cl->upval_count > 0U) {
        cl->upvals = (luaz_upval_t **)calloc(cl->upval_count, sizeof(luaz_upval_t *));
        if (!cl->upvals) return NULL;
    }
    return cl;
}

/* ============================================================================
 * Output & Error Helpers
 * ============================================================================ */
void luaz_state_write_out(luaz_state_t *L, const char *s, size_t len) {
    if (!L || !s || len == 0U) return;
    if (L->out_buf && L->out_cap > 0U) {
        size_t cur = L->out_len ? *L->out_len : 0U;
        size_t avail = (cur + 1U < L->out_cap) ? (L->out_cap - 1U - cur) : 0U;
        size_t n = (len < avail) ? len : avail;
        if (n > 0U) memcpy(L->out_buf + cur, s, n);
        cur += n;
        L->out_buf[cur] = '\0';
        if (L->out_len) *L->out_len = cur;
    } else {
        (void)fwrite(s, 1U, len, stdout);
    }
}

LUAZ_API void luaz_state_set_output_buf(
    luaz_state_t *L,
    char *buf,
    size_t cap,
    size_t *out_len
) {
    if (!L) return;
    L->out_buf = buf;
    L->out_cap = cap;
    L->out_len = out_len;
    if (buf && cap > 0U) buf[0] = '\0';
    if (out_len) *out_len = 0U;
}

LUAZ_API void luaz_state_set_error(luaz_state_t *L, const char *msg) {
    size_t n;
    if (!L) return;
    L->has_err = 1;
    if (!msg) {
        L->err_msg[0] = '\0';
        return;
    }
    n = strlen(msg);
    if (n >= sizeof(L->err_msg)) n = sizeof(L->err_msg) - 1U;
    memcpy(L->err_msg, msg, n);
    L->err_msg[n] = '\0';
}

LUAZ_API const char *luaz_state_get_error(const luaz_state_t *L) {
    if (!L || !L->has_err) return "";
    return L->err_msg;
}

luaz_status_t luaz_state_track_dl_handle(luaz_state_t *L, void *handle,
                                         luaz_dl_close_fn_t close_fn) {
    if (!L || !handle || !close_fn) return LUAZ_ERR_INVALID;
    if (L->dl_handle_count >= LUAZ_MAX_DL_HANDLES) return LUAZ_ERR_OOM;
    L->dl_handles[L->dl_handle_count++] = handle;
    L->dl_close_fn = close_fn;
    return LUAZ_OK;
}

/* ============================================================================
 * Metatable-Aware Table Indexing & Arithmetic
 * ============================================================================ */
luaz_status_t luaz_vm_get_index(luaz_state_t *L, const luaz_val_t *tbl_v,
                                const luaz_val_t *key_v, luaz_val_t *out_v) {
    luaz_val_t cur = *tbl_v;
    int depth;
    for (depth = 0; depth < 16; depth++) {
        if (cur.type != LUAZ_TTABLE || !cur.u.tbl) {
            luaz_state_set_error(L, "attempt to index a non-table value");
            return LUAZ_ERR_TYPE;
        }
        {
            luaz_val_t v = luaz_tbl_rawget(cur.u.tbl, key_v);
            if (v.type != LUAZ_TNIL) {
                *out_v = v;
                return LUAZ_OK;
            }
        }
        {
            luaz_val_t mm = luaz_tbl_get_mm(cur.u.tbl, "__index");
            if (mm.type == LUAZ_TNIL) {
                *out_v = luaz_val_nil();
                return LUAZ_OK;
            }
            if (mm.type == LUAZ_TTABLE) {
                cur = mm;
                continue;
            }
            if (mm.type == LUAZ_TFUNC || mm.type == LUAZ_TCFUNC) {
                utility_u32_t fn_idx = L->top;
                luaz_status_t st;
                if (fn_idx + 4U >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
                L->stack[fn_idx] = mm;
                L->stack[fn_idx + 1U] = cur;
                L->stack[fn_idx + 2U] = *key_v;
                L->top = fn_idx + 3U;
                st = luaz_vm_call_value(L, fn_idx, 2U, 1);
                if (st != LUAZ_OK) return st;
                *out_v = L->stack[fn_idx];
                L->top = fn_idx;
                return LUAZ_OK;
            }
            luaz_state_set_error(L, "invalid __index metamethod");
            return LUAZ_ERR_TYPE;
        }
    }
    luaz_state_set_error(L, "__index chain too deep");
    return LUAZ_ERR_DEPTH;
}

luaz_status_t luaz_vm_set_index(luaz_state_t *L, const luaz_val_t *tbl_v,
                                const luaz_val_t *key_v, const luaz_val_t *val_v) {
    luaz_val_t cur = *tbl_v;
    int depth;
    for (depth = 0; depth < 16; depth++) {
        if (cur.type != LUAZ_TTABLE || !cur.u.tbl) {
            luaz_state_set_error(L, "attempt to index a non-table value");
            return LUAZ_ERR_TYPE;
        }
        {
            luaz_val_t existing = luaz_tbl_rawget(cur.u.tbl, key_v);
            if (existing.type != LUAZ_TNIL) {
                return luaz_tbl_rawset(cur.u.tbl, key_v, val_v);
            }
        }
        {
            luaz_val_t mm = luaz_tbl_get_mm(cur.u.tbl, "__newindex");
            if (mm.type == LUAZ_TNIL) {
                return luaz_tbl_rawset(cur.u.tbl, key_v, val_v);
            }
            if (mm.type == LUAZ_TTABLE) {
                cur = mm;
                continue;
            }
            if (mm.type == LUAZ_TFUNC || mm.type == LUAZ_TCFUNC) {
                utility_u32_t fn_idx = L->top;
                luaz_status_t st;
                if (fn_idx + 5U >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
                L->stack[fn_idx] = mm;
                L->stack[fn_idx + 1U] = cur;
                L->stack[fn_idx + 2U] = *key_v;
                L->stack[fn_idx + 3U] = *val_v;
                L->top = fn_idx + 4U;
                st = luaz_vm_call_value(L, fn_idx, 3U, 0);
                L->top = fn_idx;
                return st;
            }
            luaz_state_set_error(L, "invalid __newindex metamethod");
            return LUAZ_ERR_TYPE;
        }
    }
    luaz_state_set_error(L, "__newindex chain too deep");
    return LUAZ_ERR_DEPTH;
}

static luaz_status_t lz_try_bin_mm(luaz_state_t *L, const luaz_val_t *a, const luaz_val_t *b,
                                   const char *mm_name, luaz_val_t *out, int *handled) {
    luaz_val_t mm = luaz_val_nil();
    *handled = 0;
    if (a->type == LUAZ_TTABLE && a->u.tbl) mm = luaz_tbl_get_mm(a->u.tbl, mm_name);
    if (mm.type == LUAZ_TNIL && b->type == LUAZ_TTABLE && b->u.tbl) {
        mm = luaz_tbl_get_mm(b->u.tbl, mm_name);
    }
    if (mm.type == LUAZ_TFUNC || mm.type == LUAZ_TCFUNC) {
        utility_u32_t fn_idx = L->top;
        luaz_status_t st;
        if (fn_idx + 4U >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
        L->stack[fn_idx] = mm;
        L->stack[fn_idx + 1U] = *a;
        L->stack[fn_idx + 2U] = *b;
        L->top = fn_idx + 3U;
        st = luaz_vm_call_value(L, fn_idx, 2U, 1);
        if (st != LUAZ_OK) return st;
        *out = L->stack[fn_idx];
        L->top = fn_idx;
        *handled = 1;
        return LUAZ_OK;
    }
    return LUAZ_OK;
}

static luaz_val_t lz_const_to_val(luaz_state_t *L, const luaz_const_t *c) {
    switch (c->kind) {
        case LZ_CONST_NIL:   return luaz_val_nil();
        case LZ_CONST_BOOL:  return luaz_val_bool(c->u.b);
        case LZ_CONST_INT:   return luaz_val_int(c->u.i);
        case LZ_CONST_FLOAT: return luaz_val_float(c->u.f);
        case LZ_CONST_STR: {
            luaz_str_t *s = luaz_str_new(L, c->u.s.data, c->u.s.len);
            return s ? luaz_val_str(s) : luaz_val_nil();
        }
        default:
            return luaz_val_nil();
    }
}

/* ============================================================================
 * Core Register VM Execution Loop (Zero setjmp/longjmp)
 * ============================================================================ */
static luaz_status_t lz_vm_run_to_depth(luaz_state_t *L, utility_u32_t stop_depth) {
    while (L->frame_count > stop_depth) {
        luaz_frame_t *fr = &L->frames[L->frame_count - 1U];
        const luaz_proto_t *pr = fr->closure->proto;
        utility_u32_t base = fr->base;
        utility_u32_t instr;
        luaz_op_t op;
        utility_u32_t a, b, c, bx;
        int sbx;

        if (++L->steps > L->max_steps) {
            luaz_state_set_error(L, "step limit exceeded");
            return LUAZ_ERR_STEPS;
        }
        if (fr->pc >= pr->code_len) {
            lz_close_upvals(L, base);
            L->frame_count--;
            if (fr->nresults > 0) {
                int k;
                for (k = 0; k < fr->nresults; k++) {
                    L->stack[fr->ret_base + (utility_u32_t)k] = luaz_val_nil();
                }
                L->top = fr->ret_base + (utility_u32_t)fr->nresults;
            } else {
                L->top = fr->ret_base;
            }
            continue;
        }

        instr = pr->code[fr->pc++];
        op = LZ_GET_OP(instr);
        a = LZ_GET_A(instr);
        b = LZ_GET_B(instr);
        c = LZ_GET_C(instr);
        bx = LZ_GET_BX(instr);
        sbx = LZ_GET_SBX(instr);

        switch (op) {
            case LZ_OP_LOADNIL: {
                utility_u32_t i;
                for (i = 0U; i <= b; i++) {
                    L->stack[base + a + i] = luaz_val_nil();
                }
                break;
            }
            case LZ_OP_LOADBOOL:
                L->stack[base + a] = luaz_val_bool(b != 0U);
                if (c != 0U) fr->pc++;
                break;
            case LZ_OP_LOADK:
                L->stack[base + a] = lz_const_to_val(L, &pr->consts[bx]);
                break;
            case LZ_OP_LOADINT:
                L->stack[base + a] = luaz_val_int((utility_i64_t)sbx);
                break;
            case LZ_OP_MOVE:
                L->stack[base + a] = L->stack[base + b];
                break;
            case LZ_OP_GETGLOBAL: {
                luaz_val_t kv = lz_const_to_val(L, &pr->consts[bx]);
                L->stack[base + a] = luaz_tbl_rawget(L->globals, &kv);
                break;
            }
            case LZ_OP_SETGLOBAL: {
                luaz_val_t kv = lz_const_to_val(L, &pr->consts[bx]);
                luaz_status_t st = luaz_tbl_rawset(L->globals, &kv, &L->stack[base + a]);
                if (st != LUAZ_OK) return st;
                break;
            }
            case LZ_OP_GETUPVAL:
                if (b < fr->closure->upval_count && fr->closure->upvals[b]) {
                    L->stack[base + a] = *lz_upval_ptr(L, fr->closure->upvals[b]);
                } else {
                    L->stack[base + a] = luaz_val_nil();
                }
                break;
            case LZ_OP_SETUPVAL:
                if (b < fr->closure->upval_count && fr->closure->upvals[b]) {
                    *lz_upval_ptr(L, fr->closure->upvals[b]) = L->stack[base + a];
                }
                break;
            case LZ_OP_NEWTABLE: {
                luaz_table_t *t = luaz_tbl_new(L);
                if (!t) return LUAZ_ERR_OOM;
                L->stack[base + a] = luaz_val_tbl(t);
                break;
            }
            case LZ_OP_GETTABLE: {
                luaz_val_t res;
                luaz_status_t st;
                L->top = base + pr->max_regs + 2U;
                st = luaz_vm_get_index(L, &L->stack[base + b], &L->stack[base + c], &res);
                if (st != LUAZ_OK) return st;
                L->stack[base + a] = res;
                break;
            }
            case LZ_OP_SETTABLE: {
                luaz_status_t st;
                L->top = base + pr->max_regs + 2U;
                st = luaz_vm_set_index(L, &L->stack[base + a], &L->stack[base + b], &L->stack[base + c]);
                if (st != LUAZ_OK) return st;
                break;
            }
            case LZ_OP_SETLIST: {
                luaz_val_t tv = L->stack[base + a];
                utility_u32_t src_start = base + b;
                utility_u32_t count = (L->top > src_start) ? (L->top - src_start) : 0U;
                utility_u32_t i;
                if (tv.type != LUAZ_TTABLE || !tv.u.tbl) return LUAZ_ERR_TYPE;
                for (i = 0U; i < count; i++) {
                    luaz_status_t st = luaz_tbl_rawset_i(tv.u.tbl, (utility_i64_t)(c + i), &L->stack[src_start + i]);
                    if (st != LUAZ_OK) return st;
                }
                L->top = base + pr->max_regs;
                break;
            }
            case LZ_OP_ADD:
            case LZ_OP_SUB:
            case LZ_OP_MUL:
            case LZ_OP_DIV:
            case LZ_OP_IDIV:
            case LZ_OP_MOD:
            case LZ_OP_POW: {
                luaz_val_t *va = &L->stack[base + b];
                luaz_val_t *vb = &L->stack[base + c];
                double fa = 0.0, fb = 0.0;
                utility_i64_t ia = 0, ib = 0;
                int isa = 0, isb = 0;
                if (luaz_val_to_number(va, &fa, &ia, &isa) && luaz_val_to_number(vb, &fb, &ib, &isb)) {
                    if (isa && isb && op != LZ_OP_DIV && op != LZ_OP_POW) {
                        if (op == LZ_OP_ADD) L->stack[base + a] = luaz_val_int(ia + ib);
                        else if (op == LZ_OP_SUB) L->stack[base + a] = luaz_val_int(ia - ib);
                        else if (op == LZ_OP_MUL) L->stack[base + a] = luaz_val_int(ia * ib);
                        else if (op == LZ_OP_IDIV) {
                            if (ib == 0) { luaz_state_set_error(L, "integer division by zero"); return LUAZ_ERR_RUNTIME; }
                            L->stack[base + a] = luaz_val_int(ia / ib);
                        } else if (op == LZ_OP_MOD) {
                            if (ib == 0) { luaz_state_set_error(L, "modulo by zero"); return LUAZ_ERR_RUNTIME; }
                            L->stack[base + a] = luaz_val_int(ia % ib);
                        }
                    } else {
                        if (op == LZ_OP_ADD) L->stack[base + a] = luaz_val_float(fa + fb);
                        else if (op == LZ_OP_SUB) L->stack[base + a] = luaz_val_float(fa - fb);
                        else if (op == LZ_OP_MUL) L->stack[base + a] = luaz_val_float(fa * fb);
                        else if (op == LZ_OP_DIV) L->stack[base + a] = luaz_val_float(fa / fb);
                        else if (op == LZ_OP_IDIV) L->stack[base + a] = luaz_val_float(floor(fa / fb));
                        else if (op == LZ_OP_MOD) L->stack[base + a] = luaz_val_float(fmod(fa, fb));
                        else L->stack[base + a] = luaz_val_float(pow(fa, fb));
                    }
                } else {
                    const char *mm = (op == LZ_OP_ADD) ? "__add" : (op == LZ_OP_SUB) ? "__sub" : "__mul";
                    luaz_val_t mm_res;
                    int handled = 0;
                    luaz_status_t st;
                    L->top = base + pr->max_regs + 2U;
                    st = lz_try_bin_mm(L, va, vb, mm, &mm_res, &handled);
                    if (st != LUAZ_OK) return st;
                    if (!handled) {
                        luaz_state_set_error(L, "attempt to perform arithmetic on non-number");
                        return LUAZ_ERR_TYPE;
                    }
                    L->stack[base + a] = mm_res;
                }
                break;
            }
            case LZ_OP_CONCAT: {
                luaz_str_t *sa = luaz_val_to_string(L, &L->stack[base + b]);
                luaz_str_t *sb = luaz_val_to_string(L, &L->stack[base + c]);
                luaz_str_t *sc = (sa && sb) ? luaz_str_concat(L, sa, sb) : NULL;
                if (!sc) return LUAZ_ERR_OOM;
                L->stack[base + a] = luaz_val_str(sc);
                break;
            }
            case LZ_OP_UNM: {
                double f = 0.0;
                utility_i64_t iv = 0;
                int isi = 0;
                if (!luaz_val_to_number(&L->stack[base + b], &f, &iv, &isi)) {
                    luaz_state_set_error(L, "attempt to negate non-number");
                    return LUAZ_ERR_TYPE;
                }
                L->stack[base + a] = isi ? luaz_val_int(-iv) : luaz_val_float(-f);
                break;
            }
            case LZ_OP_NOT:
                L->stack[base + a] = luaz_val_bool(!luaz_val_truthy(&L->stack[base + b]));
                break;
            case LZ_OP_LEN: {
                luaz_val_t *v = &L->stack[base + b];
                if (v->type == LUAZ_TSTRING && v->u.str) {
                    L->stack[base + a] = luaz_val_int((utility_i64_t)v->u.str->len);
                } else if (v->type == LUAZ_TTABLE && v->u.tbl) {
                    L->stack[base + a] = luaz_val_int((utility_i64_t)luaz_tbl_len(v->u.tbl));
                } else {
                    luaz_state_set_error(L, "attempt to get length of unsupported type");
                    return LUAZ_ERR_TYPE;
                }
                break;
            }
            case LZ_OP_EQ: {
                luaz_val_t *va = &L->stack[base + b];
                luaz_val_t *vb = &L->stack[base + c];
                int eq = luaz_val_rawequal(va, vb);
                if (!eq && va->type == LUAZ_TTABLE && vb->type == LUAZ_TTABLE) {
                    luaz_val_t mm_res;
                    int handled = 0;
                    luaz_status_t st;
                    L->top = base + pr->max_regs + 2U;
                    st = lz_try_bin_mm(L, va, vb, "__eq", &mm_res, &handled);
                    if (st != LUAZ_OK) return st;
                    if (handled) eq = luaz_val_truthy(&mm_res);
                }
                if (eq != (int)(a != 0U)) fr->pc++;
                break;
            }
            case LZ_OP_LT:
            case LZ_OP_LE: {
                luaz_val_t *va = &L->stack[base + b];
                luaz_val_t *vb = &L->stack[base + c];
                int cmp = 0;
                if ((va->type == LUAZ_TINT || va->type == LUAZ_TFLOAT) &&
                    (vb->type == LUAZ_TINT || vb->type == LUAZ_TFLOAT)) {
                    double da = (va->type == LUAZ_TINT) ? (double)va->u.i : va->u.f;
                    double db = (vb->type == LUAZ_TINT) ? (double)vb->u.i : vb->u.f;
                    cmp = (op == LZ_OP_LT) ? (da < db) : (da <= db);
                } else if (va->type == LUAZ_TSTRING && vb->type == LUAZ_TSTRING && va->u.str && vb->u.str) {
                    size_t m = (va->u.str->len < vb->u.str->len) ? va->u.str->len : vb->u.str->len;
                    int r = (m > 0U) ? memcmp(va->u.str->data, vb->u.str->data, m) : 0;
                    if (r == 0) {
                        r = (va->u.str->len < vb->u.str->len) ? -1 : (va->u.str->len > vb->u.str->len ? 1 : 0);
                    }
                    cmp = (op == LZ_OP_LT) ? (r < 0) : (r <= 0);
                } else {
                    luaz_state_set_error(L, "attempt to compare incompatible types");
                    return LUAZ_ERR_TYPE;
                }
                if (cmp != (int)(a != 0U)) fr->pc++;
                break;
            }
            case LZ_OP_TEST: {
                int tr = luaz_val_truthy(&L->stack[base + a]);
                if (tr != (int)(c != 0U)) fr->pc++;
                break;
            }
            case LZ_OP_TESTSET: {
                int tr = luaz_val_truthy(&L->stack[base + b]);
                if (tr != (int)(c != 0U)) fr->pc++;
                else L->stack[base + a] = L->stack[base + b];
                break;
            }
            case LZ_OP_JMP:
                fr->pc = (utility_u32_t)((int)fr->pc + sbx);
                break;
            case LZ_OP_SELF: {
                luaz_val_t tbl = L->stack[base + b];
                luaz_val_t res;
                luaz_status_t st;
                L->stack[base + a + 1U] = tbl;
                L->top = base + pr->max_regs + 2U;
                st = luaz_vm_get_index(L, &tbl, &L->stack[base + c], &res);
                if (st != LUAZ_OK) return st;
                L->stack[base + a] = res;
                break;
            }
            case LZ_OP_CALL: {
                utility_u32_t fn_idx = base + a;
                utility_u32_t nargs = (b == 0U) ? (L->top > fn_idx + 1U ? (L->top - (fn_idx + 1U)) : 0U) : (b - 1U);
                int nres = (c == 0U) ? -1 : (int)(c - 1U);
                luaz_val_t fn = L->stack[fn_idx];

                if ((fn.type == LUAZ_TCFUNC && fn.u.cfunc) || (fn.type == LUAZ_TTABLE && fn.u.tbl)) {
                    luaz_status_t st = luaz_vm_call_value(L, fn_idx, nargs, nres);
                    if (st != LUAZ_OK) return st;
                } else if (fn.type == LUAZ_TFUNC && fn.u.cl) {
                    luaz_closure_t *cl = fn.u.cl;
                    const luaz_proto_t *cpr = cl->proto;
                    utility_u32_t new_base = fn_idx + 1U;
                    utility_u32_t var_base = new_base + cpr->num_params;
                    utility_u32_t var_cnt = (nargs > cpr->num_params) ? (nargs - cpr->num_params) : 0U;
                    utility_u32_t i;
                    luaz_frame_t *nfr;

                    if (L->frame_count >= LUAZ_MAX_CALL_DEPTH) {
                        luaz_state_set_error(L, "call stack depth exceeded");
                        return LUAZ_ERR_DEPTH;
                    }
                    if (new_base + cpr->max_regs + var_cnt + 16U >= LUAZ_STACK_MAX) {
                        luaz_state_set_error(L, "Lua stack overflow");
                        return LUAZ_ERR_STACK;
                    }
                    /* If varargs exist, stash them above registers or shift locals cleanly */
                    if (var_cnt > 0U) {
                        /* Copy varargs to high area after cpr->num_params; copy params into place */
                        utility_u32_t vstore = new_base + cpr->max_regs + 2U;
                        for (i = 0U; i < var_cnt; i++) {
                            L->stack[vstore + i] = L->stack[new_base + cpr->num_params + i];
                        }
                        var_base = vstore;
                    }
                    for (i = nargs; i < cpr->num_params; i++) {
                        L->stack[new_base + i] = luaz_val_nil();
                    }
                    nfr = &L->frames[L->frame_count++];
                    memset(nfr, 0, sizeof(*nfr));
                    nfr->closure = cl;
                    nfr->pc = 0U;
                    nfr->base = new_base;
                    nfr->ret_base = fn_idx;
                    nfr->nresults = nres;
                    nfr->vararg_base = var_base;
                    nfr->vararg_count = var_cnt;
                    nfr->is_c = 0;
                    L->top = new_base + cpr->max_regs;
                } else {
                    luaz_state_set_error(L, "attempt to call a non-function value");
                    return LUAZ_ERR_TYPE;
                }
                break;
            }
            case LZ_OP_RETURN: {
                utility_u32_t ret_start = base + a;
                utility_u32_t nret = (b == 0U) ? (L->top > ret_start ? (L->top - ret_start) : 0U) : (b - 1U);
                utility_u32_t dst = fr->ret_base;
                int want = fr->nresults;
                utility_u32_t i;

                lz_close_upvals(L, base);
                L->frame_count--;

                if (want < 0) {
                    for (i = 0U; i < nret; i++) {
                        L->stack[dst + i] = L->stack[ret_start + i];
                    }
                    L->top = dst + nret;
                } else {
                    for (i = 0U; i < (utility_u32_t)want; i++) {
                        L->stack[dst + i] = (i < nret) ? L->stack[ret_start + i] : luaz_val_nil();
                    }
                    L->top = dst + (utility_u32_t)want;
                }
                break;
            }
            case LZ_OP_CLOSURE: {
                const luaz_proto_t *child_pr = pr->protos[bx];
                luaz_closure_t *cl = lz_closure_new(L, child_pr);
                utility_u32_t i;
                if (!cl) return LUAZ_ERR_OOM;
                for (i = 0U; i < child_pr->upval_count; i++) {
                    if (child_pr->upvals[i].in_stack) {
                        cl->upvals[i] = lz_capture_upval(L, base + (utility_u32_t)child_pr->upvals[i].idx);
                    } else if (child_pr->upvals[i].idx < fr->closure->upval_count) {
                        cl->upvals[i] = fr->closure->upvals[child_pr->upvals[i].idx];
                    }
                }
                L->stack[base + a] = luaz_val_closure(cl);
                break;
            }
            case LZ_OP_CLOSE:
                lz_close_upvals(L, base + a);
                break;
            case LZ_OP_FORPREP: {
                double f0 = 0.0, f1 = 0.0, f2 = 0.0;
                utility_i64_t i0 = 0, i1 = 0, i2 = 0;
                int is0 = 0, is1 = 0, is2 = 0;
                if (!luaz_val_to_number(&L->stack[base + a], &f0, &i0, &is0) ||
                    !luaz_val_to_number(&L->stack[base + a + 1U], &f1, &i1, &is1) ||
                    !luaz_val_to_number(&L->stack[base + a + 2U], &f2, &i2, &is2)) {
                    luaz_state_set_error(L, "'for' initial/limit/step must be numbers");
                    return LUAZ_ERR_TYPE;
                }
                if (is0 && is1 && is2) {
                    L->stack[base + a] = luaz_val_int(i0 - i2);
                    L->stack[base + a + 1U] = luaz_val_int(i1);
                    L->stack[base + a + 2U] = luaz_val_int(i2);
                } else {
                    L->stack[base + a] = luaz_val_float(f0 - f2);
                    L->stack[base + a + 1U] = luaz_val_float(f1);
                    L->stack[base + a + 2U] = luaz_val_float(f2);
                }
                fr->pc = (utility_u32_t)((int)fr->pc + sbx);
                break;
            }
            case LZ_OP_FORLOOP: {
                if (L->stack[base + a].type == LUAZ_TINT &&
                    L->stack[base + a + 1U].type == LUAZ_TINT &&
                    L->stack[base + a + 2U].type == LUAZ_TINT) {
                    utility_i64_t step = L->stack[base + a + 2U].u.i;
                    utility_i64_t idx = L->stack[base + a].u.i + step;
                    utility_i64_t lim = L->stack[base + a + 1U].u.i;
                    L->stack[base + a].u.i = idx;
                    if ((step >= 0 && idx <= lim) || (step < 0 && idx >= lim)) {
                        L->stack[base + a + 3U] = luaz_val_int(idx);
                        fr->pc = (utility_u32_t)((int)fr->pc + sbx);
                    }
                } else {
                    double step = L->stack[base + a + 2U].u.f;
                    double idx = L->stack[base + a].u.f + step;
                    double lim = L->stack[base + a + 1U].u.f;
                    L->stack[base + a].u.f = idx;
                    if ((step >= 0.0 && idx <= lim) || (step < 0.0 && idx >= lim)) {
                        L->stack[base + a + 3U] = luaz_val_float(idx);
                        fr->pc = (utility_u32_t)((int)fr->pc + sbx);
                    }
                }
                break;
            }
            case LZ_OP_TFORCALL: {
                utility_u32_t cb = base + a + 3U;
                luaz_status_t st;
                L->stack[cb] = L->stack[base + a];
                L->stack[cb + 1U] = L->stack[base + a + 1U];
                L->stack[cb + 2U] = L->stack[base + a + 2U];
                L->top = cb + 3U;
                st = luaz_vm_call_value(L, cb, 2U, (int)c);
                if (st != LUAZ_OK) return st;
                break;
            }
            case LZ_OP_TFORLOOP: {
                if (L->stack[base + a + 1U].type != LUAZ_TNIL) {
                    L->stack[base + a] = L->stack[base + a + 1U];
                    fr->pc = (utility_u32_t)((int)fr->pc + sbx);
                }
                break;
            }
            case LZ_OP_VARARG: {
                utility_u32_t want = (b == 0U) ? fr->vararg_count : (b - 1U);
                utility_u32_t i;
                for (i = 0U; i < want; i++) {
                    L->stack[base + a + i] = (i < fr->vararg_count)
                        ? L->stack[fr->vararg_base + i]
                        : luaz_val_nil();
                }
                if (b == 0U) L->top = base + a + fr->vararg_count;
                break;
            }
            default:
                luaz_state_set_error(L, "invalid bytecode opcode");
                return LUAZ_ERR_RUNTIME;
        }
    }
    return LUAZ_OK;
}

luaz_status_t luaz_vm_run_to_depth(luaz_state_t *L, utility_u32_t stop_depth) {
    return lz_vm_run_to_depth(L, stop_depth);
}

luaz_status_t luaz_vm_call_value(luaz_state_t *L, utility_u32_t func_idx,
                                 utility_u32_t nargs, int nresults) {
    luaz_val_t fn;
    if (!L || func_idx >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
    if (L->frame_count >= LUAZ_MAX_CALL_DEPTH) {
        luaz_state_set_error(L, "call stack depth exceeded");
        return LUAZ_ERR_DEPTH;
    }
    fn = L->stack[func_idx];
    if (fn.type == LUAZ_TTABLE && fn.u.tbl) {
        luaz_val_t mm = luaz_tbl_get_mm(fn.u.tbl, "__call");
        if (mm.type == LUAZ_TFUNC || mm.type == LUAZ_TCFUNC) {
            utility_u32_t k;
            if (func_idx + nargs + 2U >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
            for (k = nargs; k > 0U; k--) {
                L->stack[func_idx + 1U + k] = L->stack[func_idx + k];
            }
            L->stack[func_idx + 1U] = fn;
            L->stack[func_idx] = mm;
            return luaz_vm_call_value(L, func_idx, nargs + 1U, nresults);
        }
    }
    if (fn.type == LUAZ_TCFUNC && fn.u.cfunc) {
        luaz_frame_t *fr = &L->frames[L->frame_count++];
        utility_u32_t arg_base = func_idx + 1U;
        utility_u32_t before_top = arg_base + nargs;
        luaz_status_t st;
        utility_u32_t nret, i;

        memset(fr, 0, sizeof(*fr));
        fr->is_c = 1;
        fr->cfunc = fn.u.cfunc;
        fr->base = arg_base;
        fr->ret_base = func_idx;
        fr->nresults = nresults;
        fr->c_nargs = nargs;
        L->top = before_top;

        st = fn.u.cfunc(L);
        L->frame_count--;
        if (st != LUAZ_OK) return st;

        nret = (L->top > before_top) ? (L->top - before_top) : 0U;
        if (nresults < 0) {
            for (i = 0U; i < nret; i++) {
                L->stack[func_idx + i] = L->stack[before_top + i];
            }
            L->top = func_idx + nret;
        } else {
            for (i = 0U; i < (utility_u32_t)nresults; i++) {
                L->stack[func_idx + i] = (i < nret) ? L->stack[before_top + i] : luaz_val_nil();
            }
            L->top = func_idx + (utility_u32_t)nresults;
        }
        return LUAZ_OK;
    }
    if (fn.type == LUAZ_TFUNC && fn.u.cl) {
        luaz_closure_t *cl = fn.u.cl;
        const luaz_proto_t *pr = cl->proto;
        utility_u32_t stop_depth = L->frame_count;
        utility_u32_t new_base = func_idx + 1U;
        utility_u32_t var_cnt = (nargs > pr->num_params) ? (nargs - pr->num_params) : 0U;
        utility_u32_t var_base = new_base + pr->num_params;
        utility_u32_t i;
        luaz_frame_t *fr;

        if (new_base + pr->max_regs + var_cnt + 16U >= LUAZ_STACK_MAX) {
            luaz_state_set_error(L, "Lua stack overflow");
            return LUAZ_ERR_STACK;
        }
        if (var_cnt > 0U) {
            utility_u32_t vstore = new_base + pr->max_regs + 2U;
            for (i = 0U; i < var_cnt; i++) {
                L->stack[vstore + i] = L->stack[new_base + pr->num_params + i];
            }
            var_base = vstore;
        }
        for (i = nargs; i < pr->num_params; i++) {
            L->stack[new_base + i] = luaz_val_nil();
        }
        fr = &L->frames[L->frame_count++];
        memset(fr, 0, sizeof(*fr));
        fr->closure = cl;
        fr->pc = 0U;
        fr->base = new_base;
        fr->ret_base = func_idx;
        fr->nresults = nresults;
        fr->vararg_base = var_base;
        fr->vararg_count = var_cnt;
        fr->is_c = 0;
        L->top = new_base + pr->max_regs;
        return lz_vm_run_to_depth(L, stop_depth);
    }
    luaz_state_set_error(L, "attempt to call a non-function value");
    return LUAZ_ERR_TYPE;
}

/* ============================================================================
 * Public Lifecycle APIs
 * ============================================================================ */
LUAZ_API luaz_status_t luaz_prog_compile(
    const char *src,
    size_t src_len,
    const char *chunk_name,
    luaz_prog_t **out_prog,
    char *err_buf,
    size_t err_cap
) {
    luaz_prog_t *prog;
    luaz_proto_t *root = NULL;
    luaz_status_t st;
    const char *cn = chunk_name ? chunk_name : "<chunk>";
    size_t cn_len;

    if (!src || !out_prog) return LUAZ_ERR_INVALID;
    *out_prog = NULL;

    st = luaz_compile_chunk(src, src_len, cn, &root, err_buf, err_cap);
    if (st != LUAZ_OK) return st;

    prog = (luaz_prog_t *)calloc(1U, sizeof(luaz_prog_t));
    if (!prog) {
        luaz_proto_destroy(root);
        return LUAZ_ERR_OOM;
    }
    cn_len = strlen(cn);
    prog->chunk_name = (char *)malloc(cn_len + 1U);
    if (prog->chunk_name) memcpy(prog->chunk_name, cn, cn_len + 1U);
    prog->root = root;
    *out_prog = prog;
    return LUAZ_OK;
}

LUAZ_API void luaz_prog_destroy(luaz_prog_t *prog) {
    if (!prog) return;
    luaz_proto_destroy(prog->root);
    free(prog->chunk_name);
    free(prog);
}

LUAZ_API luaz_status_t luaz_validate_module_desc(const luaz_module_desc_t *desc) {
    utility_u32_t i;
    if (!desc) return LUAZ_ERR_ABI;
    if (desc->abi_magic != LUAZ_ABI_MAGIC) return LUAZ_ERR_ABI;
    if (desc->abi_version != LUAZ_ABI_VERSION_1) return LUAZ_ERR_ABI;
    if (desc->struct_size != (utility_u32_t)sizeof(luaz_module_desc_t)) return LUAZ_ERR_ABI;
    if (!desc->module_name || desc->module_name[0] == '\0') return LUAZ_ERR_ABI;
    if (desc->function_count > 0U && !desc->functions) return LUAZ_ERR_ABI;
    for (i = 0U; i < desc->function_count; i++) {
        if (!desc->functions[i].name || !desc->functions[i].fn) return LUAZ_ERR_ABI;
    }
    return LUAZ_OK;
}

LUAZ_API luaz_status_t luaz_prog_register_module(
    luaz_prog_t *prog,
    const luaz_module_desc_t *desc
) {
    luaz_status_t st;
    if (!prog || !desc) return LUAZ_ERR_INVALID;
    st = luaz_validate_module_desc(desc);
    if (st != LUAZ_OK) return st;
    if (prog->module_count >= LUAZ_MAX_MODULES) return LUAZ_ERR_OOM;
    prog->modules[prog->module_count++] = desc;
    return LUAZ_OK;
}

static luaz_table_t *lz_ensure_nested_table(luaz_state_t *L, const char *mod_name) {
    luaz_table_t *cur = L->globals;
    const char *p = mod_name;
    while (*p != '\0') {
        char seg[64];
        size_t slen = 0U;
        luaz_val_t existing;
        while (*p != '\0' && *p != '.' && !(*p == ':' && *(p + 1) == ':')) {
            if (slen + 1U < sizeof(seg)) seg[slen++] = *p;
            p++;
        }
        seg[slen] = '\0';
        if (*p == '.') p++;
        else if (*p == ':' && *(p + 1) == ':') p += 2;
        if (slen == 0U) continue;
        existing = luaz_tbl_rawget_cstr(cur, seg);
        if (existing.type == LUAZ_TTABLE && existing.u.tbl) {
            cur = existing.u.tbl;
        } else {
            luaz_table_t *nt = luaz_tbl_new(L);
            luaz_val_t tv;
            if (!nt) return NULL;
            tv = luaz_val_tbl(nt);
            if (luaz_tbl_rawset_cstr(L, cur, seg, &tv) != LUAZ_OK) return NULL;
            cur = nt;
        }
    }
    return cur;
}

LUAZ_API luaz_status_t luaz_register_module(
    luaz_state_t *L,
    const luaz_module_desc_t *desc
) {
    luaz_status_t st;
    luaz_table_t *mt;
    utility_u32_t i;

    if (!L || !desc) return LUAZ_ERR_INVALID;
    st = luaz_validate_module_desc(desc);
    if (st != LUAZ_OK) return st;
    if (L->reg_mod_count >= LUAZ_MAX_MODULES) return LUAZ_ERR_OOM;

    mt = lz_ensure_nested_table(L, desc->module_name);
    if (!mt) return LUAZ_ERR_OOM;

    /* Also alias exact module_name in _G if it contains :: or . */
    if (strchr(desc->module_name, ':') || strchr(desc->module_name, '.')) {
        luaz_val_t tv = luaz_val_tbl(mt);
        st = luaz_tbl_rawset_cstr(L, L->globals, desc->module_name, &tv);
        if (st != LUAZ_OK) return st;
    }

    for (i = 0U; i < desc->function_count; i++) {
        luaz_val_t fv = luaz_val_cfunc(desc->functions[i].fn);
        st = luaz_tbl_rawset_cstr(L, mt, desc->functions[i].name, &fv);
        if (st != LUAZ_OK) return st;
    }

    if (desc->boot_fn) {
        st = desc->boot_fn(L);
        if (st != LUAZ_OK) return st;
    }

    L->reg_mods[L->reg_mod_count++] = desc;
    return LUAZ_OK;
}

LUAZ_API luaz_state_t *luaz_state_new(const luaz_prog_t *prog) {
    luaz_state_t *L;
    utility_u32_t i;
    luaz_val_t gv;

    L = (luaz_state_t *)calloc(1U, sizeof(luaz_state_t));
    if (!L) return NULL;
    L->prog = prog;
    L->max_steps = LUAZ_DEFAULT_MAX_STEPS;
    L->allow_io = 1;

    L->globals = luaz_tbl_new(L);
    if (!L->globals) {
        luaz_state_destroy(L);
        return NULL;
    }
    gv = luaz_val_tbl(L->globals);
    (void)luaz_tbl_rawset_cstr(L, L->globals, "_G", &gv);

    if (luaz_register_core_libs(L) != LUAZ_OK ||
        luaz_register_cdef_lib(L) != LUAZ_OK ||
        luaz_register_coroutine_lib(L) != LUAZ_OK ||
        luaz_register_module_lib(L) != LUAZ_OK) {
        luaz_state_destroy(L);
        return NULL;
    }

    if (prog) {
        for (i = 0U; i < prog->module_count; i++) {
            if (luaz_register_module(L, prog->modules[i]) != LUAZ_OK) {
                luaz_state_destroy(L);
                return NULL;
            }
        }
    }
    return L;
}

LUAZ_API void luaz_state_destroy(luaz_state_t *L) {
    int i;
    if (!L) return;
    /* Step 1: Run all module fini_fn hooks in strict REVERSE order BEFORE dlclose! */
    for (i = (int)L->reg_mod_count - 1; i >= 0; i--) {
        if (L->reg_mods[i] && L->reg_mods[i]->fini_fn) {
            (void)L->reg_mods[i]->fini_fn(L);
        }
    }
    /* Step 2: Deterministically free all state-owned heap objects (cycle-safe) */
    L->open_upvals = NULL;
    luaz_obj_free_all(L);
    for (i = 0; i < (int)L->search_path_count; i++) {
        free(L->search_paths[i]);
        L->search_paths[i] = NULL;
    }
    L->search_path_count = 0U;
    /* Step 3: Close any Stage-2 dlopen handles in strict REVERSE order */
    if (L->dl_close_fn) {
        for (i = (int)L->dl_handle_count - 1; i >= 0; i--) {
            if (L->dl_handles[i]) {
                L->dl_close_fn(L->dl_handles[i]);
                L->dl_handles[i] = NULL;
            }
        }
    }
    free(L);
}

LUAZ_API luaz_status_t luaz_state_run(luaz_state_t *L) {
    luaz_closure_t *cl;
    if (!L || !L->prog || !L->prog->root) return LUAZ_ERR_INVALID;
    L->has_err = 0;
    L->err_msg[0] = '\0';
    cl = lz_closure_new(L, L->prog->root);
    if (!cl) return LUAZ_ERR_OOM;
    L->stack[0] = luaz_val_closure(cl);
    L->top = 1U;
    return luaz_vm_call_value(L, 0U, 0U, 0);
}

/* ============================================================================
 * Virtual-Stack C89 API (Frame-Relative Positive & Negative Indices)
 * ============================================================================ */
static utility_u32_t lz_frame_base(const luaz_state_t *L) {
    if (!L || L->frame_count == 0U) return 0U;
    return L->frames[L->frame_count - 1U].base;
}

static int lz_resolve_idx(const luaz_state_t *L, int idx, utility_u32_t *out_abs) {
    utility_u32_t base = lz_frame_base(L);
    int top_rel = (L->top >= base) ? (int)(L->top - base) : 0;
    int rel;
    if (idx > 0) {
        rel = idx - 1;
    } else if (idx < 0) {
        rel = top_rel + idx;
    } else {
        return 0;
    }
    if (rel < 0 || rel >= top_rel) return 0;
    *out_abs = base + (utility_u32_t)rel;
    return 1;
}

LUAZ_API int luaz_gettop(const luaz_state_t *L) {
    utility_u32_t base;
    if (!L) return 0;
    base = lz_frame_base(L);
    return (L->top >= base) ? (int)(L->top - base) : 0;
}

LUAZ_API luaz_status_t luaz_settop(luaz_state_t *L, int idx) {
    utility_u32_t base, ntop;
    int cur;
    if (!L) return LUAZ_ERR_INVALID;
    base = lz_frame_base(L);
    cur = luaz_gettop(L);
    if (idx >= 0) {
        ntop = base + (utility_u32_t)idx;
    } else {
        int target = cur + idx + 1;
        if (target < 0) return LUAZ_ERR_STACK;
        ntop = base + (utility_u32_t)target;
    }
    if (ntop >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
    while (L->top < ntop) {
        L->stack[L->top++] = luaz_val_nil();
    }
    L->top = ntop;
    return LUAZ_OK;
}

LUAZ_API luaz_type_t luaz_type(const luaz_state_t *L, int idx) {
    utility_u32_t pos = 0U;
    if (!L || !lz_resolve_idx(L, idx, &pos)) return LUAZ_TNONE;
    return L->stack[pos].type;
}

static luaz_status_t lz_push_val(luaz_state_t *L, luaz_val_t v) {
    if (!L) return LUAZ_ERR_INVALID;
    if (L->top >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
    L->stack[L->top++] = v;
    return LUAZ_OK;
}

LUAZ_API luaz_status_t luaz_push_nil(luaz_state_t *L) { return lz_push_val(L, luaz_val_nil()); }
LUAZ_API luaz_status_t luaz_push_bool(luaz_state_t *L, int b) { return lz_push_val(L, luaz_val_bool(b)); }
LUAZ_API luaz_status_t luaz_push_i64(luaz_state_t *L, utility_i64_t v) { return lz_push_val(L, luaz_val_int(v)); }
LUAZ_API luaz_status_t luaz_push_f64(luaz_state_t *L, double v) { return lz_push_val(L, luaz_val_float(v)); }
LUAZ_API luaz_status_t luaz_push_cfunc(luaz_state_t *L, luaz_cfunc_t fn) { return lz_push_val(L, luaz_val_cfunc(fn)); }
LUAZ_API luaz_status_t luaz_push_opaque(luaz_state_t *L, utility_u64_t tag, void *ptr) {
    return lz_push_val(L, luaz_val_opaque(tag, ptr));
}

LUAZ_API luaz_status_t luaz_push_slice(luaz_state_t *L, utility_slice_t s) {
    luaz_str_t *str;
    if (!L) return LUAZ_ERR_INVALID;
    str = luaz_str_new(L, s.data ? s.data : "", s.len);
    if (!str) return LUAZ_ERR_OOM;
    return lz_push_val(L, luaz_val_str(str));
}

LUAZ_API luaz_status_t luaz_push_cstr(luaz_state_t *L, const char *s) {
    luaz_str_t *str;
    if (!L) return LUAZ_ERR_INVALID;
    if (!s) return lz_push_val(L, luaz_val_nil());
    str = luaz_str_from_cstr(L, s);
    if (!str) return LUAZ_ERR_OOM;
    return lz_push_val(L, luaz_val_str(str));
}

LUAZ_API luaz_status_t luaz_to_bool(const luaz_state_t *L, int idx, int *out) {
    utility_u32_t pos = 0U;
    if (!L || !out || !lz_resolve_idx(L, idx, &pos)) return LUAZ_ERR_ARITY;
    *out = luaz_val_truthy(&L->stack[pos]);
    return LUAZ_OK;
}

LUAZ_API luaz_status_t luaz_to_i64(const luaz_state_t *L, int idx, utility_i64_t *out) {
    utility_u32_t pos = 0U;
    double f = 0.0;
    utility_i64_t iv = 0;
    int isi = 0;
    if (!L || !out || !lz_resolve_idx(L, idx, &pos)) return LUAZ_ERR_ARITY;
    if (!luaz_val_to_number(&L->stack[pos], &f, &iv, &isi)) return LUAZ_ERR_TYPE;
    *out = iv;
    return LUAZ_OK;
}

LUAZ_API luaz_status_t luaz_to_f64(const luaz_state_t *L, int idx, double *out) {
    utility_u32_t pos = 0U;
    double f = 0.0;
    utility_i64_t iv = 0;
    int isi = 0;
    if (!L || !out || !lz_resolve_idx(L, idx, &pos)) return LUAZ_ERR_ARITY;
    if (!luaz_val_to_number(&L->stack[pos], &f, &iv, &isi)) return LUAZ_ERR_TYPE;
    *out = f;
    return LUAZ_OK;
}

LUAZ_API luaz_status_t luaz_to_slice(const luaz_state_t *L, int idx, utility_slice_t *out) {
    utility_u32_t pos = 0U;
    if (!L || !out || !lz_resolve_idx(L, idx, &pos)) return LUAZ_ERR_ARITY;
    if (L->stack[pos].type != LUAZ_TSTRING || !L->stack[pos].u.str) return LUAZ_ERR_TYPE;
    out->data = L->stack[pos].u.str->data;
    out->len = L->stack[pos].u.str->len;
    return LUAZ_OK;
}

LUAZ_API luaz_status_t luaz_to_cstr(luaz_state_t *L, int idx, const char **out) {
    utility_u32_t pos = 0U;
    const luaz_str_t *s;
    if (!L || !out || !lz_resolve_idx(L, idx, &pos)) return LUAZ_ERR_ARITY;
    if (L->stack[pos].type != LUAZ_TSTRING || !L->stack[pos].u.str) return LUAZ_ERR_TYPE;
    s = L->stack[pos].u.str;
    if (s->len > 0U && memchr(s->data, '\0', s->len) != NULL) {
        return LUAZ_ERR_NUL_BYTE;
    }
    *out = s->data;
    return LUAZ_OK;
}

LUAZ_API luaz_status_t luaz_to_opaque(
    const luaz_state_t *L,
    int idx,
    utility_u64_t expected_tag,
    void **out
) {
    utility_u32_t pos = 0U;
    if (!L || !out || !lz_resolve_idx(L, idx, &pos)) return LUAZ_ERR_ARITY;
    if (L->stack[pos].type != LUAZ_TOPAQUE) return LUAZ_ERR_TYPE;
    if (expected_tag != 0UL && L->stack[pos].u.opq.tag != expected_tag) {
        return LUAZ_ERR_OPAQUE;
    }
    *out = L->stack[pos].u.opq.ptr;
    return LUAZ_OK;
}

LUAZ_API luaz_status_t luaz_new_table(luaz_state_t *L) {
    luaz_table_t *t;
    if (!L) return LUAZ_ERR_INVALID;
    t = luaz_tbl_new(L);
    if (!t) return LUAZ_ERR_OOM;
    return lz_push_val(L, luaz_val_tbl(t));
}

LUAZ_API luaz_status_t luaz_table_get(luaz_state_t *L, int tbl_idx, const char *key) {
    utility_u32_t pos = 0U;
    luaz_val_t v;
    if (!L || !key || !lz_resolve_idx(L, tbl_idx, &pos)) return LUAZ_ERR_INVALID;
    if (L->stack[pos].type != LUAZ_TTABLE || !L->stack[pos].u.tbl) return LUAZ_ERR_TYPE;
    v = luaz_tbl_rawget_cstr(L->stack[pos].u.tbl, key);
    return lz_push_val(L, v);
}

LUAZ_API luaz_status_t luaz_table_set(luaz_state_t *L, int tbl_idx, const char *key) {
    utility_u32_t pos = 0U;
    luaz_val_t val;
    if (!L || !key || !lz_resolve_idx(L, tbl_idx, &pos)) return LUAZ_ERR_INVALID;
    if (L->stack[pos].type != LUAZ_TTABLE || !L->stack[pos].u.tbl) return LUAZ_ERR_TYPE;
    if (L->top <= lz_frame_base(L)) return LUAZ_ERR_STACK;
    val = L->stack[--L->top];
    return luaz_tbl_rawset_cstr(L, L->stack[pos].u.tbl, key, &val);
}

LUAZ_API luaz_status_t luaz_set_global(luaz_state_t *L, const char *name) {
    luaz_val_t val;
    if (!L || !name || L->top <= lz_frame_base(L)) return LUAZ_ERR_INVALID;
    val = L->stack[--L->top];
    return luaz_tbl_rawset_cstr(L, L->globals, name, &val);
}

LUAZ_API luaz_status_t luaz_get_global(luaz_state_t *L, const char *name) {
    luaz_val_t val;
    if (!L || !name) return LUAZ_ERR_INVALID;
    val = luaz_tbl_rawget_cstr(L->globals, name);
    return lz_push_val(L, val);
}

LUAZ_API luaz_status_t luaz_pcall(luaz_state_t *L, int nargs, int nresults) {
    utility_u32_t saved_frames;
    utility_u32_t fn_idx;
    luaz_status_t st;

    if (!L || nargs < 0) return LUAZ_ERR_INVALID;
    if (L->top < (utility_u32_t)(nargs + 1)) return LUAZ_ERR_STACK;
    fn_idx = L->top - (utility_u32_t)(nargs + 1);
    saved_frames = L->frame_count;
    L->has_err = 0;
    L->err_msg[0] = '\0';

    st = luaz_vm_call_value(L, fn_idx, (utility_u32_t)nargs, nresults);
    if (st != LUAZ_OK) {
        lz_close_upvals(L, fn_idx);
        L->frame_count = saved_frames;
        L->top = fn_idx;
        (void)luaz_push_cstr(L, L->has_err ? L->err_msg : "runtime error");
    }
    return st;
}

LUAZ_API luaz_status_t luaz_state_add_search_path(luaz_state_t *L, const char *dir) {
    size_t n;
    char *cp;
    if (!L || !dir || dir[0] == '\0') return LUAZ_ERR_INVALID;
    if (L->search_path_count >= LUAZ_MAX_SEARCH_PATHS) return LUAZ_ERR_OOM;
    n = strlen(dir);
    cp = (char *)malloc(n + 1U);
    if (!cp) return LUAZ_ERR_OOM;
    memcpy(cp, dir, n + 1U);
    L->search_paths[L->search_path_count++] = cp;
    return LUAZ_OK;
}

LUAZ_API void luaz_state_set_io_policy(luaz_state_t *L, int allow_io) {
    if (L) L->allow_io = allow_io ? 1 : 0;
}

LUAZ_API void luaz_state_set_env_provider(luaz_state_t *L, luaz_env_getter_fn_t fn) {
    if (L) L->env_getter = fn;
}

LUAZ_API void luaz_state_set_c_loader(luaz_state_t *L, luaz_c_mod_loader_fn_t fn) {
    if (L) L->c_mod_loader = fn;
}
