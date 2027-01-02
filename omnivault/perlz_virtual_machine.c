/******************************************************************************
- Filename:    perlz_virtual_machine.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Zero-GIL, Iterative Flat Bytecode VM for perlz (Phase 1 + 2):
               - Value-owned @arr & %hash (TOMBSTONE open-addressing)
               - Immutable shared Layer 0 Pike VM utility_regex_t + thread-local
                 utility_regex_ctx_t in rewindable scratch_arena
               - Pinned thr->re_subject for $0..$15 (ASan-safe after overwrite)
               - Zero-length s///g infinite-loop guard + step/memory metering
               Pure ANSI C89, zero <ctype.h>, zero //, zero %zu/%lld.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_internal.h"
#include "perlz_core_builtins.h"

static int pz_vm_push(perlz_thr_t *thr, perlz_val_t v) {
    if (thr->sp >= thr->stack_cap) {
        perlz_val_drop(thr, &v);
        thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
        return -1;
    }
    thr->stack[thr->sp++] = v;
    return 0;
}

static int pz_vm_pop(perlz_thr_t *thr, perlz_val_t *out) {
    if (thr->sp == 0U) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        return -1;
    }
    *out = thr->stack[--thr->sp];
    return 0;
}

static int pz_vm_write_out(perlz_thr_t *thr, const char *s, size_t len) {
    int rc = 0;
    if (len == 0U) return 0;
    if (thr->run_ctx) (void)pthread_mutex_lock(&thr->run_ctx->out_mtx);
    if (thr->cfg.write_fn) {
        thr->cfg.write_fn(thr->cfg.userdata, s, len);
    } else if (thr->out_mem) {
        if (perlz_strbuf_append(thr->out_mem, s, len, (size_t)thr->cfg.max_thr_mem) != 0) {
            thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
            rc = -1;
        }
    } else if (thr->out_fp) {
        if (fwrite(s, 1U, len, thr->out_fp) != len) {
            thr->fault = UTILITY_ERROR;
            rc = -1;
        }
    }
    if (thr->run_ctx) (void)pthread_mutex_unlock(&thr->run_ctx->out_mtx);
    return rc;
}

/* Forward declaration for worker thread entrypoint */
static void pz_vm_exec(perlz_thr_t *thr, const perlz_prog_t *prog, utility_u32_t start_pc);

typedef struct {
    const perlz_prog_t *prog;
    perlz_cfg_t         cfg;
    perlz_run_ctx_t    *run_ctx;
    FILE               *out_fp;
    perlz_strbuf_t     *out_mem;
    FILE               *err_fp;
    utility_u32_t       sub_idx;
    utility_u32_t       argc;
    perlz_chan_msg_t   *args;
} perlz_spawn_pkt_t;

static void pz_spawn_pkt_free(perlz_spawn_pkt_t *pkt) {
    utility_u32_t i;
    if (!pkt) return;
    if (pkt->args) {
        for (i = 0U; i < pkt->argc; i++) {
            perlz_msg_free(&pkt->args[i]);
        }
        free(pkt->args);
    }
    free(pkt);
}

static void *pz_worker_entry(void *arg) {
    perlz_spawn_pkt_t *pkt = (perlz_spawn_pkt_t *)arg;
    perlz_thr_t *thr;
    const perlz_sub_t *sub;
    utility_u32_t i;

    if (!pkt) return NULL;
    thr = (perlz_thr_t *)calloc(1U, sizeof(perlz_thr_t));
    if (!thr) {
        perlz_run_signal_abort(pkt->run_ctx, UTILITY_ERROR_MEMORY_ALLOCATION);
        pz_spawn_pkt_free(pkt);
        return NULL;
    }

    thr->prog = pkt->prog;
    thr->cfg = pkt->cfg;
    thr->run_ctx = pkt->run_ctx;
    thr->out_fp = pkt->out_fp;
    thr->out_mem = pkt->out_mem;
    thr->err_fp = pkt->err_fp;
    thr->fault = UTILITY_SUCCESS;

    thr->stack_cap = PERLZ_STACK_MAX;
    thr->locals_cap = PERLZ_LOCALS_MAX;
    thr->ours_cap = (pkt->prog->our_count > 0U) ? pkt->prog->our_count : 1U;
    thr->frames_cap = thr->cfg.max_call_depth + 4U;

    thr->stack = (perlz_val_t *)calloc(thr->stack_cap, sizeof(perlz_val_t));
    thr->locals = (perlz_val_t *)calloc(thr->locals_cap, sizeof(perlz_val_t));
    thr->ours = (perlz_val_t *)calloc(thr->ours_cap, sizeof(perlz_val_t));
    thr->frames = (perlz_vm_frame_t *)calloc(thr->frames_cap, sizeof(perlz_vm_frame_t));
    if (!thr->stack || !thr->locals || !thr->ours || !thr->frames ||
        perlz_arena_init_heap_safe(&thr->scratch_arena, 8192U, 4U * 1024U * 1024U) != UTILITY_SUCCESS) {
        perlz_run_signal_abort(pkt->run_ctx, UTILITY_ERROR_MEMORY_ALLOCATION);
        free(thr->stack);
        free(thr->locals);
        free(thr->ours);
        free(thr->frames);
        free(thr);
        pz_spawn_pkt_free(pkt);
        return NULL;
    }

    /* Run per-module init thunks into this thread's isolated `our` slots (TSan-safe!) */
    for (i = 0U; i < pkt->prog->mod_init_count && thr->fault == UTILITY_SUCCESS; i++) {
        utility_u32_t msub = pkt->prog->mod_init_subs[i];
        if (msub < pkt->prog->sub_len) {
            pz_vm_exec(thr, thr->prog, pkt->prog->subs[msub].entry_pc);
        }
    }

    sub = &pkt->prog->subs[pkt->sub_idx];
    for (i = 0U; i < pkt->argc && i < sub->param_count && thr->fault == UTILITY_SUCCESS; i++) {
        perlz_val_t v;
        if (perlz_msg_to_val(thr, &pkt->args[i], &v, 0U) == 0) {
            thr->locals[i] = v;
        }
    }
    pz_spawn_pkt_free(pkt);

    if (thr->fault == UTILITY_SUCCESS) {
        pz_vm_exec(thr, thr->prog, sub->entry_pc);
    }

    if (thr->fault != UTILITY_SUCCESS) {
        perlz_run_signal_abort(thr->run_ctx, thr->fault);
    }

    for (i = 0U; i < thr->sp; i++) {
        perlz_val_drop(thr, &thr->stack[i]);
    }
    for (i = 0U; i < thr->locals_cap; i++) {
        perlz_val_drop(thr, &thr->locals[i]);
    }
    for (i = 0U; i < thr->ours_cap; i++) {
        perlz_val_drop(thr, &thr->ours[i]);
    }
    for (i = 0U; i < thr->local_sp; i++) {
        perlz_val_drop(thr, &thr->local_stack[i].old_val);
    }
    perlz_io_close_all(thr);
    perlz_dir_close_all(thr);
    perlz_re_clear_captures(thr);
    if (thr->dyn_xs_reg != NULL) {
        perlz_xs_reg_destroy(thr->dyn_xs_reg);
        free(thr->dyn_xs_reg);
        thr->dyn_xs_reg = NULL;
    }

    utility_arena_destroy(&thr->scratch_arena);
    free(thr->stack);
    free(thr->locals);
    free(thr->ours);
    free(thr->frames);
    free(thr);
    return NULL;
}

/* --- Layer 0 Pike VM Match & s///g Helpers (Rewindable scratch_arena) --- */
static int pz_vm_run_regex_match(perlz_thr_t *thr, const perlz_regex_entry_t *ent,
                                 const perlz_val_t *subj_val, int *out_matched) {
    char tmp[64];
    utility_slice_t sv;
    utility_arena_mark_t mk;
    utility_regex_ctx_t rctx;
    utility_regex_match_t m;
    utility_error_t rc;
    int matched = 0;

    *out_matched = 0;
    (void)perlz_val_to_str_view(thr, subj_val, tmp, &sv);

    mk = utility_arena_mark(&thr->scratch_arena);
    rc = utility_regex_ctx_init(&rctx, &ent->re, &thr->scratch_arena, 0U);
    if (rc != UTILITY_SUCCESS) {
        (void)utility_arena_reset_to(&thr->scratch_arena, mk);
        thr->fault = rc;
        return -1;
    }
    rc = utility_regex_search(&ent->re, &rctx, sv, 0U, &matched, &m, NULL);
    (void)utility_arena_reset_to(&thr->scratch_arena, mk);
    if (rc != UTILITY_SUCCESS) {
        thr->fault = rc;
        return -1;
    }
    if (matched) {
        if (perlz_re_pin_match(thr, sv.data, sv.len, &m) != 0) return -1;
    } else {
        perlz_re_clear_captures(thr);
    }
    *out_matched = matched;
    return 0;
}

static int pz_vm_run_regex_subst(perlz_thr_t *thr, const perlz_regex_entry_t *ent,
                                 perlz_val_t *slot_val, utility_i64_t *out_count) {
    char tmp[64];
    utility_slice_t sv;
    utility_arena_mark_t mk;
    utility_regex_ctx_t rctx;
    utility_regex_match_t m;
    perlz_strbuf_t outb;
    size_t cursor = 0U;
    utility_i64_t count = 0;
    utility_error_t rc;

    *out_count = 0;
    (void)perlz_val_to_str_view(thr, slot_val, tmp, &sv);
    if (ent->is_subst == 2U) {
        perlz_val_t nv;
        size_t ti;
        if (perlz_val_str_owned(thr, sv.data, sv.len, &nv) != 0) return -1;
        for (ti = 0U; ti < nv.u.s.len; ti++) {
            unsigned char b = (unsigned char)nv.u.s.data[ti];
            if (ent->tr_has[b]) {
                ((char *)nv.u.s.data)[ti] = (char)ent->tr_map[b];
                count++;
            }
        }
        perlz_val_drop(thr, slot_val);
        *slot_val = nv;
        *out_count = count;
        return 0;
    }
    perlz_strbuf_init(&outb);

    mk = utility_arena_mark(&thr->scratch_arena);
    rc = utility_regex_ctx_init(&rctx, &ent->re, &thr->scratch_arena, 0U);
    if (rc != UTILITY_SUCCESS) {
        (void)utility_arena_reset_to(&thr->scratch_arena, mk);
        thr->fault = rc;
        return -1;
    }

    while (cursor <= sv.len) {
        int matched = 0;
        size_t m_start, m_end, m_len;

        if (++thr->steps > thr->cfg.max_steps) {
            thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
            break;
        }
        rc = utility_regex_search(&ent->re, &rctx, sv, cursor, &matched, &m, NULL);
        if (rc != UTILITY_SUCCESS) {
            thr->fault = rc;
            break;
        }
        if (!matched) {
            if (cursor < sv.len) {
                if (perlz_strbuf_append(&outb, sv.data + cursor, sv.len - cursor,
                                        (size_t)thr->cfg.max_thr_mem) != 0) {
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                }
            }
            break;
        }

        m_start = (size_t)(m.groups[0].data - sv.data);
        m_len = m.groups[0].len;
        m_end = m_start + m_len;

        if (m_start > cursor) {
            if (perlz_strbuf_append(&outb, sv.data + cursor, m_start - cursor,
                                    (size_t)thr->cfg.max_thr_mem) != 0) {
                thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                break;
            }
        }
        if (ent->repl_len > 0U) {
            if (perlz_strbuf_append(&outb, ent->repl, ent->repl_len,
                                    (size_t)thr->cfg.max_thr_mem) != 0) {
                thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                break;
            }
        }
        count++;
        if (perlz_re_pin_match(thr, sv.data, sv.len, &m) != 0) break;

        if (!ent->is_global) {
            if (m_end < sv.len) {
                if (perlz_strbuf_append(&outb, sv.data + m_end, sv.len - m_end,
                                        (size_t)thr->cfg.max_thr_mem) != 0) {
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                }
            }
            break;
        }

        /* Zero-length /g guard: emit 1 literal byte and advance past empty match! */
        if (m_len == 0U) {
            if (m_end < sv.len) {
                if (perlz_strbuf_append(&outb, sv.data + m_end, 1U,
                                        (size_t)thr->cfg.max_thr_mem) != 0) {
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                    break;
                }
                cursor = m_end + 1U;
            } else {
                break;
            }
        } else {
            cursor = m_end;
        }
    }

    (void)utility_arena_reset_to(&thr->scratch_arena, mk);

    if (thr->fault == UTILITY_SUCCESS && count > 0) {
        perlz_val_t nv;
        if (perlz_val_str_owned(thr, outb.data ? outb.data : "", outb.len, &nv) == 0) {
            perlz_val_drop(thr, slot_val);
            *slot_val = nv;
        }
    } else if (count == 0) {
        perlz_re_clear_captures(thr);
    }

    perlz_strbuf_free(&outb);
    *out_count = count;
    return (thr->fault == UTILITY_SUCCESS) ? 0 : -1;
}

/* Zero-longjmp exception unwind into enclosing eval { ... } try_stack frame */
static int pz_vm_unwind_try(
    perlz_thr_t *thr,
    const char *msg,
    utility_u32_t *pc_io,
    utility_u32_t *base_slot_io
) {
    perlz_try_frame_t tf;
    utility_u32_t k;
    if (!thr || thr->try_sp == 0U) return 0;
    tf = thr->try_stack[--thr->try_sp];
    while (thr->local_sp > tf.saved_local_sp) {
        perlz_local_save_t ls = thr->local_stack[--thr->local_sp];
        if (ls.our_slot < thr->ours_cap) {
            perlz_val_drop(thr, &thr->ours[ls.our_slot]);
            thr->ours[ls.our_slot] = ls.old_val;
        } else {
            perlz_val_drop(thr, &ls.old_val);
        }
    }
    while (thr->fp > tf.saved_fp) {
        utility_u32_t cur_cnt;
        thr->fp--;
        perlz_val_drop(thr, &thr->frames[thr->fp].active_closure);
        cur_cnt = thr->frames[thr->fp].local_count;
        for (k = 0U; k < cur_cnt; k++) {
            if (*base_slot_io + k < thr->locals_cap) {
                perlz_val_drop(thr, &thr->locals[*base_slot_io + k]);
            }
        }
        *base_slot_io = thr->frames[thr->fp].base_slot;
    }
    while (thr->sp > tf.saved_sp) {
        perlz_val_t dv;
        (void)pz_vm_pop(thr, &dv);
        perlz_val_drop(thr, &dv);
    }
    *base_slot_io = tf.saved_base_slot;
    *pc_io = tf.catch_pc;
    (void)snprintf(thr->eval_err, sizeof(thr->eval_err), "%s", msg ? msg : "died");
    thr->fault = UTILITY_SUCCESS;
    thr->abi_fault_override = PERLZ_OK;
    (void)pz_vm_push(thr, perlz_val_undef());
    return 1;
}

static double pz_pow_double_c89(double base, double ex) {
    /* Pure ANSI C89 exponentiation without libm (-lm) for static musl parity */
    long iex;
    if (ex == 0.0) return 1.0;
    if (base == 0.0) return 0.0;
    if (base == 1.0) return 1.0;
    iex = (long)ex;
    if ((double)iex == ex) {
        double res = 1.0;
        double b = base;
        unsigned long e = (iex < 0L) ? (unsigned long)(-iex) : (unsigned long)iex;
        while (e > 0UL) {
            if ((e & 1UL) != 0UL) res *= b;
            b *= b;
            e >>= 1;
        }
        return (iex < 0L) ? (1.0 / res) : res;
    }
    if (base > 0.0) {
        double x = base;
        int k = 0;
        double y, y2, term, ln_x, z, exp_sum, exp_t;
        int n;
        while (x > 1.5) { x *= 0.5; k++; }
        while (x < 0.75) { x *= 2.0; k--; }
        y = (x - 1.0) / (x + 1.0);
        y2 = y * y;
        term = y;
        ln_x = 0.0;
        for (n = 1; n <= 29; n += 2) {
            ln_x += term / (double)n;
            term *= y2;
        }
        ln_x = 2.0 * ln_x + (double)k * 0.693147180559945309417;
        z = ex * ln_x;
        exp_sum = 1.0;
        exp_t = 1.0;
        for (n = 1; n <= 40; n++) {
            exp_t *= z / (double)n;
            exp_sum += exp_t;
            if (exp_t > -1e-15 && exp_t < 1e-15) break;
        }
        return exp_sum;
    }
    return 0.0;
}

static void pz_vm_exec(perlz_thr_t *thr, const perlz_prog_t *prog, utility_u32_t start_pc) {
    utility_u32_t pc = start_pc;
    utility_u32_t base_slot = 0U;

    while (pc < prog->code_len && thr->fault == UTILITY_SUCCESS && !thr->halted) {
        utility_u32_t ins;
        perlz_op_t op;
        utility_u32_t arg;

        if (++thr->steps > thr->cfg.max_steps) {
            thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
            break;
        }
        if ((thr->steps & 1023U) == 0U && perlz_run_is_aborted(thr->run_ctx)) {
            break;
        }

        ins = prog->code[pc++];
        op = PERLZ_DEC_OP(ins);
        arg = PERLZ_DEC_ARG(ins);

        switch (op) {
            case PERLZ_OP_HALT:
                return;

            case PERLZ_OP_PUSH_UNDEF:
                (void)pz_vm_push(thr, perlz_val_undef());
                break;

            case PERLZ_OP_PUSH_BOOL:
                (void)pz_vm_push(thr, perlz_val_bool(arg != 0U ? 1 : 0));
                break;

            case PERLZ_OP_PUSH_INT:
                if (arg >= prog->const_len) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                (void)pz_vm_push(thr, perlz_val_int(prog->consts[arg].i));
                break;

            case PERLZ_OP_PUSH_FLOAT:
                if (arg >= prog->const_len) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                (void)pz_vm_push(thr, perlz_val_float(prog->consts[arg].f));
                break;

            case PERLZ_OP_PUSH_STR:
                if (arg >= prog->const_len) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                (void)pz_vm_push(thr, perlz_val_str_borrowed(prog->consts[arg].str,
                                                             prog->consts[arg].str_len));
                break;

            case PERLZ_OP_POP: {
                perlz_val_t v;
                if (pz_vm_pop(thr, &v) == 0) perlz_val_drop(thr, &v);
                break;
            }

            case PERLZ_OP_DUP: {
                perlz_val_t dupv;
                if (thr->sp == 0U) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                if (perlz_val_clone(thr, &thr->stack[thr->sp - 1U], &dupv) == 0) {
                    (void)pz_vm_push(thr, dupv);
                }
                break;
            }

            case PERLZ_OP_LOAD_LOCAL: {
                utility_u32_t slot = ((arg & 0x400000U) != 0U) ? (arg & 0x3FFFFFU) : (base_slot + arg);
                perlz_val_t v;
                if (slot >= thr->locals_cap) { thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break; }
                if (perlz_val_clone(thr, &thr->locals[slot], &v) == 0) {
                    (void)pz_vm_push(thr, v);
                }
                break;
            }

            case PERLZ_OP_STORE_LOCAL: {
                utility_u32_t slot = ((arg & 0x400000U) != 0U) ? (arg & 0x3FFFFFU) : (base_slot + arg);
                perlz_val_t v;
                if (slot >= thr->locals_cap) { thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break; }
                if (pz_vm_pop(thr, &v) == 0) {
                    perlz_val_drop(thr, &thr->locals[slot]);
                    thr->locals[slot] = v;
                }
                break;
            }

            case PERLZ_OP_ADD:
            case PERLZ_OP_SUB:
            case PERLZ_OP_MUL:
            case PERLZ_OP_DIV:
            case PERLZ_OP_MOD: {
                perlz_val_t b, a;
                int af = 0, bf = 0;
                utility_i64_t ai = 0, bi = 0;
                double ad = 0.0, bd = 0.0;
                if (pz_vm_pop(thr, &b) != 0 || pz_vm_pop(thr, &a) != 0) break;
                if (perlz_val_to_num(&a, &af, &ai, &ad) != 0 ||
                    perlz_val_to_num(&b, &bf, &bi, &bd) != 0) {
                    perlz_val_drop(thr, &a);
                    perlz_val_drop(thr, &b);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                perlz_val_drop(thr, &a);
                perlz_val_drop(thr, &b);
                if (af || bf) {
                    double r = 0.0;
                    if (op == PERLZ_OP_ADD) r = ad + bd;
                    else if (op == PERLZ_OP_SUB) r = ad - bd;
                    else if (op == PERLZ_OP_MUL) r = ad * bd;
                    else if (op == PERLZ_OP_DIV) {
                        if (bd == 0.0) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                        r = ad / bd;
                    } else { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                    (void)pz_vm_push(thr, perlz_val_float(r));
                } else {
                    utility_i64_t r = 0;
                    if (op == PERLZ_OP_ADD) r = ai + bi;
                    else if (op == PERLZ_OP_SUB) r = ai - bi;
                    else if (op == PERLZ_OP_MUL) r = ai * bi;
                    else if (op == PERLZ_OP_DIV) {
                        if (bi == 0 || (ai == (utility_i64_t)((utility_u64_t)1U << 63) && bi == -1)) {
                            thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                        }
                        r = ai / bi;
                    } else {
                        if (bi == 0 || (ai == (utility_i64_t)((utility_u64_t)1U << 63) && bi == -1)) {
                            thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                        }
                        r = ai % bi;
                    }
                    (void)pz_vm_push(thr, perlz_val_int(r));
                }
                break;
            }

            case PERLZ_OP_POW: {
                perlz_val_t b, a;
                int af = 0, bf = 0;
                utility_i64_t ai = 0, bi = 0;
                double ad = 0.0, bd = 0.0;
                if (pz_vm_pop(thr, &b) != 0) break;
                if (pz_vm_pop(thr, &a) != 0) { perlz_val_drop(thr, &b); break; }
                if (perlz_val_to_num(&a, &af, &ai, &ad) != 0 ||
                    perlz_val_to_num(&b, &bf, &bi, &bd) != 0) {
                    perlz_val_drop(thr, &a);
                    perlz_val_drop(thr, &b);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                perlz_val_drop(thr, &a);
                perlz_val_drop(thr, &b);
                if (!af && !bf && bi >= 0 && bi <= 62) {
                    utility_i64_t res = 1;
                    utility_i64_t base = ai;
                    utility_u64_t e = (utility_u64_t)bi;
                    int overflow = 0;
                    while (e > 0U) {
                        if ((e & 1U) != 0U) {
                            double prod = (double)res * (double)base;
                            if (prod > 9.0e18 || prod < -9.0e18) {
                                overflow = 1; break;
                            }
                            res *= base;
                        }
                        e >>= 1;
                        if (e > 0U) {
                            double sq = (double)base * (double)base;
                            if (sq > 9.0e18) {
                                overflow = 1; break;
                            }
                            base *= base;
                        }
                    }
                    if (!overflow) {
                        (void)pz_vm_push(thr, perlz_val_int(res));
                        break;
                    }
                }
                (void)pz_vm_push(thr, perlz_val_float(pz_pow_double_c89(af ? ad : (double)ai, bf ? bd : (double)bi)));
                break;
            }

            case PERLZ_OP_RANGE: {
                perlz_val_t b, a, av;
                if (pz_vm_pop(thr, &b) != 0) break;
                if (pz_vm_pop(thr, &a) != 0) { perlz_val_drop(thr, &b); break; }
                if (a.tag == (utility_u32_t)PERLZ_VAL_STR && b.tag == (utility_u32_t)PERLZ_VAL_STR &&
                    a.u.s.len == 1U && b.u.s.len == 1U) {
                    unsigned char ca = (unsigned char)a.u.s.data[0];
                    unsigned char cb = (unsigned char)b.u.s.data[0];
                    utility_u32_t cnt = (ca <= cb) ? (utility_u32_t)(cb - ca + 1U) : 0U;
                    unsigned int ch;
                    perlz_val_drop(thr, &a);
                    perlz_val_drop(thr, &b);
                    if (perlz_arr_create(thr, cnt > 0U ? cnt : 4U, &av) != 0) break;
                    for (ch = ca; ch <= cb && thr->fault == UTILITY_SUCCESS; ch++) {
                        char cbuf[2];
                        perlz_val_t sv;
                        cbuf[0] = (char)ch; cbuf[1] = '\0';
                        if (perlz_val_str_owned(thr, cbuf, 1U, &sv) != 0) break;
                        if (perlz_arr_push(thr, av.u.arr, sv) != 0) break;
                    }
                    if (thr->fault == UTILITY_SUCCESS) (void)pz_vm_push(thr, av);
                    else perlz_val_drop(thr, &av);
                } else {
                    int af = 0, bf = 0;
                    utility_i64_t ai = 0, bi = 0;
                    double ad = 0.0, bd = 0.0;
                    utility_i64_t cur;
                    utility_u32_t cnt;
                    if (perlz_val_to_num(&a, &af, &ai, &ad) != 0 ||
                        perlz_val_to_num(&b, &bf, &bi, &bd) != 0) {
                        perlz_val_drop(thr, &a);
                        perlz_val_drop(thr, &b);
                        thr->fault = UTILITY_ERROR_INVALID_INPUT;
                        break;
                    }
                    if (af) ai = (utility_i64_t)ad;
                    if (bf) bi = (utility_i64_t)bd;
                    perlz_val_drop(thr, &a);
                    perlz_val_drop(thr, &b);
                    if (bi < ai) {
                        cnt = 0U;
                    } else if ((bi - ai) > 65536) {
                        thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                        break;
                    } else {
                        cnt = (utility_u32_t)(bi - ai + 1);
                    }
                    if (perlz_arr_create(thr, cnt > 0U ? cnt : 4U, &av) != 0) break;
                    for (cur = ai; cur <= bi && thr->fault == UTILITY_SUCCESS; cur++) {
                        if (perlz_arr_push(thr, av.u.arr, perlz_val_int(cur)) != 0) break;
                    }
                    if (thr->fault == UTILITY_SUCCESS) (void)pz_vm_push(thr, av);
                    else perlz_val_drop(thr, &av);
                }
                break;
            }

            case PERLZ_OP_NEG: {
                perlz_val_t a;
                int af = 0;
                utility_i64_t ai = 0;
                double ad = 0.0;
                if (pz_vm_pop(thr, &a) != 0) break;
                if (perlz_val_to_num(&a, &af, &ai, &ad) != 0) {
                    perlz_val_drop(thr, &a);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                perlz_val_drop(thr, &a);
                (void)pz_vm_push(thr, af ? perlz_val_float(-ad) : perlz_val_int(-ai));
                break;
            }

            case PERLZ_OP_NOT: {
                perlz_val_t a;
                int tr;
                if (pz_vm_pop(thr, &a) != 0) break;
                tr = perlz_val_is_truthy(&a);
                perlz_val_drop(thr, &a);
                (void)pz_vm_push(thr, perlz_val_bool(!tr));
                break;
            }

            case PERLZ_OP_EQ_NUM:
            case PERLZ_OP_NE_NUM:
            case PERLZ_OP_LT_NUM:
            case PERLZ_OP_LE_NUM:
            case PERLZ_OP_GT_NUM:
            case PERLZ_OP_GE_NUM: {
                perlz_val_t b, a;
                int af = 0, bf = 0, res = 0;
                utility_i64_t ai = 0, bi = 0;
                double ad = 0.0, bd = 0.0;
                if (pz_vm_pop(thr, &b) != 0 || pz_vm_pop(thr, &a) != 0) break;
                if (perlz_val_to_num(&a, &af, &ai, &ad) != 0 ||
                    perlz_val_to_num(&b, &bf, &bi, &bd) != 0) {
                    perlz_val_drop(thr, &a);
                    perlz_val_drop(thr, &b);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                perlz_val_drop(thr, &a);
                perlz_val_drop(thr, &b);
                if (af || bf) {
                    if (op == PERLZ_OP_EQ_NUM) res = (ad == bd);
                    else if (op == PERLZ_OP_NE_NUM) res = (ad != bd);
                    else if (op == PERLZ_OP_LT_NUM) res = (ad < bd);
                    else if (op == PERLZ_OP_LE_NUM) res = (ad <= bd);
                    else if (op == PERLZ_OP_GT_NUM) res = (ad > bd);
                    else res = (ad >= bd);
                } else {
                    if (op == PERLZ_OP_EQ_NUM) res = (ai == bi);
                    else if (op == PERLZ_OP_NE_NUM) res = (ai != bi);
                    else if (op == PERLZ_OP_LT_NUM) res = (ai < bi);
                    else if (op == PERLZ_OP_LE_NUM) res = (ai <= bi);
                    else if (op == PERLZ_OP_GT_NUM) res = (ai > bi);
                    else res = (ai >= bi);
                }
                (void)pz_vm_push(thr, perlz_val_bool(res));
                break;
            }

            case PERLZ_OP_STR_CAT: {
                perlz_val_t b, a, out;
                if (pz_vm_pop(thr, &b) != 0 || pz_vm_pop(thr, &a) != 0) break;
                if (perlz_val_str_cat(thr, &a, &b, &out) == 0) {
                    perlz_val_drop(thr, &a);
                    perlz_val_drop(thr, &b);
                    (void)pz_vm_push(thr, out);
                } else {
                    perlz_val_drop(thr, &a);
                    perlz_val_drop(thr, &b);
                }
                break;
            }

            case PERLZ_OP_EQ_STR:
            case PERLZ_OP_NE_STR:
            case PERLZ_OP_LT_STR:
            case PERLZ_OP_GT_STR: {
                perlz_val_t b, a;
                char ta[64], tb[64];
                utility_slice_t sa, sb;
                size_t mlen;
                int cmp, res = 0;
                if (pz_vm_pop(thr, &b) != 0 || pz_vm_pop(thr, &a) != 0) break;
                (void)perlz_val_to_str_view(thr, &a, ta, &sa);
                (void)perlz_val_to_str_view(thr, &b, tb, &sb);
                mlen = (sa.len < sb.len) ? sa.len : sb.len;
                cmp = (mlen > 0U) ? memcmp(sa.data, sb.data, mlen) : 0;
                if (cmp == 0) {
                    if (sa.len < sb.len) cmp = -1;
                    else if (sa.len > sb.len) cmp = 1;
                }
                if (op == PERLZ_OP_EQ_STR) res = (cmp == 0);
                else if (op == PERLZ_OP_NE_STR) res = (cmp != 0);
                else if (op == PERLZ_OP_LT_STR) res = (cmp < 0);
                else res = (cmp > 0);
                perlz_val_drop(thr, &a);
                perlz_val_drop(thr, &b);
                (void)pz_vm_push(thr, perlz_val_bool(res));
                break;
            }

            case PERLZ_OP_STR_LEN: {
                perlz_val_t a;
                char ta[64];
                utility_slice_t sa;
                utility_i64_t len;
                if (pz_vm_pop(thr, &a) != 0) break;
                (void)perlz_val_to_str_view(thr, &a, ta, &sa);
                len = (utility_i64_t)sa.len;
                perlz_val_drop(thr, &a);
                (void)pz_vm_push(thr, perlz_val_int(len));
                break;
            }

            case PERLZ_OP_JMP:
                pc = arg;
                break;

            case PERLZ_OP_JMP_FALSE: {
                perlz_val_t cnd;
                int tr;
                if (pz_vm_pop(thr, &cnd) != 0) break;
                tr = perlz_val_is_truthy(&cnd);
                perlz_val_drop(thr, &cnd);
                if (!tr) pc = arg;
                break;
            }

            case PERLZ_OP_JMP_TRUE: {
                perlz_val_t cnd;
                int tr;
                if (pz_vm_pop(thr, &cnd) != 0) break;
                tr = perlz_val_is_truthy(&cnd);
                perlz_val_drop(thr, &cnd);
                if (tr) pc = arg;
                break;
            }

            case PERLZ_OP_CALL: {
                utility_u32_t argc, new_base, k;
                const perlz_sub_t *sub;
                if (arg >= prog->sub_len || pc >= prog->code_len) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                argc = prog->code[pc++];
                sub = &prog->subs[arg];
                if (thr->fp >= thr->cfg.max_call_depth || thr->fp >= thr->frames_cap) {
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                }
                if (thr->sp < argc) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                new_base = base_slot + ((thr->fp == 0U)
                                            ? prog->main_locals
                                            : thr->frames[thr->fp - 1U].local_count);
                if (new_base + sub->local_count >= thr->locals_cap) {
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                }
                for (k = 0U; k < sub->local_count; k++) {
                    thr->locals[new_base + k] = perlz_val_undef();
                }
                if (sub->has_args_arr && sub->args_arr_slot < sub->local_count) {
                    perlz_val_t args_v;
                    if (perlz_arr_create(thr, argc > 0U ? argc : 4U, &args_v) != 0) break;
                    for (k = 0U; k < argc; k++) {
                        perlz_val_t ev = thr->stack[thr->sp - argc + k];
                        thr->stack[thr->sp - argc + k] = perlz_val_undef();
                        if (perlz_arr_push(thr, args_v.u.arr, ev) != 0) break;
                    }
                    thr->sp -= argc;
                    thr->locals[new_base + sub->args_arr_slot] = args_v;
                } else {
                    for (k = argc; k > 0U; k--) {
                        perlz_val_t av;
                        (void)pz_vm_pop(thr, &av);
                        if (k - 1U < sub->param_count) thr->locals[new_base + (k - 1U)] = av;
                        else perlz_val_drop(thr, &av);
                    }
                }
                thr->frames[thr->fp].return_pc = pc;
                thr->frames[thr->fp].base_slot = base_slot;
                thr->frames[thr->fp].local_count = sub->local_count;
                thr->frames[thr->fp].stack_base = thr->sp;
                thr->frames[thr->fp].sub_idx = arg;
                thr->frames[thr->fp].active_closure = perlz_val_undef();
                thr->fp++;
                base_slot = new_base;
                pc = sub->entry_pc;
                break;
            }

            case PERLZ_OP_RET: {
                perlz_val_t retv;
                utility_u32_t k, cur_cnt;
                if (pz_vm_pop(thr, &retv) != 0) break;
                if (thr->fp == 0U) { perlz_val_drop(thr, &retv); return; }
                thr->fp--;
                if (thr->frames[thr->fp].active_closure.tag == (utility_u32_t)PERLZ_VAL_CLOSURE &&
                    thr->frames[thr->fp].active_closure.u.closure != NULL) {
                    perlz_closure_t *acl = thr->frames[thr->fp].active_closure.u.closure;
                    for (k = 0U; k < acl->cap_count && k < thr->frames[thr->fp].local_count; k++) {
                        perlz_val_t upd;
                        if (perlz_val_clone(thr, &thr->locals[base_slot + k], &upd) == 0) {
                            perlz_val_drop(thr, &acl->caps[k]);
                            acl->caps[k] = upd;
                        }
                    }
                    perlz_val_drop(thr, &thr->frames[thr->fp].active_closure);
                }
                cur_cnt = thr->frames[thr->fp].local_count;
                for (k = 0U; k < cur_cnt; k++) {
                    perlz_val_drop(thr, &thr->locals[base_slot + k]);
                }
                base_slot = thr->frames[thr->fp].base_slot;
                pc = thr->frames[thr->fp].return_pc;
                (void)pz_vm_push(thr, retv);
                break;
            }

            case PERLZ_OP_PRINT:
            case PERLZ_OP_SAY: {
                utility_u32_t k;
                perlz_strbuf_t line;
                if (thr->sp < arg) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                perlz_strbuf_init(&line);
                for (k = 0U; k < arg; k++) {
                    char tb[64];
                    utility_slice_t sv;
                    perlz_val_t *pv = &thr->stack[thr->sp - arg + k];
                    (void)perlz_val_to_str_view(thr, pv, tb, &sv);
                    if (perlz_strbuf_append(&line, sv.data, sv.len, (size_t)thr->cfg.max_thr_mem) != 0) {
                        thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                        break;
                    }
                }
                for (k = 0U; k < arg; k++) {
                    perlz_val_t tmpv;
                    (void)pz_vm_pop(thr, &tmpv);
                    perlz_val_drop(thr, &tmpv);
                }
                if (op == PERLZ_OP_SAY && thr->fault == UTILITY_SUCCESS) {
                    if (perlz_strbuf_append(&line, "\n", 1U, (size_t)thr->cfg.max_thr_mem) != 0) {
                        thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                    }
                }
                if (thr->fault == UTILITY_SUCCESS && line.len > 0U) {
                    (void)pz_vm_write_out(thr, line.data, line.len);
                }
                perlz_strbuf_free(&line);
                break;
            }

            /* --- Phase 2: @arr Opcodes --- */
            case PERLZ_OP_ARR_NEW: {
                perlz_val_t av;
                utility_u32_t k;
                if (thr->sp < arg) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                if (perlz_arr_create(thr, arg > 0U ? arg : 4U, &av) != 0) break;
                for (k = 0U; k < arg; k++) {
                    perlz_val_t ev = thr->stack[thr->sp - arg + k];
                    thr->stack[thr->sp - arg + k] = perlz_val_undef();
                    if (perlz_arr_push(thr, av.u.arr, ev) != 0) break;
                }
                thr->sp -= arg;
                if (thr->fault == UTILITY_SUCCESS) (void)pz_vm_push(thr, av);
                else perlz_val_drop(thr, &av);
                break;
            }

            case PERLZ_OP_ARR_LEN: {
                utility_i64_t len = 0;
                if (arg == 0xFFFFFFU) {
                    perlz_val_t av;
                    if (pz_vm_pop(thr, &av) != 0) break;
                    if (av.tag != (utility_u32_t)PERLZ_VAL_ARR) {
                        perlz_val_drop(thr, &av);
                        thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                    }
                    len = (utility_i64_t)av.u.arr->len;
                    perlz_val_drop(thr, &av);
                    (void)pz_vm_push(thr, perlz_val_int(len));
                    break;
                }
                {
                    utility_u32_t slot = base_slot + arg;
                    if (slot >= thr->locals_cap ||
                        thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_ARR) {
                        thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                    }
                    len = (utility_i64_t)thr->locals[slot].u.arr->len;
                    (void)pz_vm_push(thr, perlz_val_int(len));
                }
                break;
            }

            case PERLZ_OP_ARR_GET: {
                utility_u32_t slot = base_slot + arg;
                perlz_val_t iv, out;
                int fl = 0; utility_i64_t idx = 0; double df = 0.0;
                if (pz_vm_pop(thr, &iv) != 0) break;
                if (slot >= thr->locals_cap ||
                    perlz_val_to_num(&iv, &fl, &idx, &df) != 0) {
                    perlz_val_drop(thr, &iv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                perlz_val_drop(thr, &iv);
                if (thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_ARR) {
                    if (idx == 0) {
                        if (perlz_val_clone(thr, &thr->locals[slot], &out) == 0) {
                            (void)pz_vm_push(thr, out);
                        }
                    } else {
                        (void)pz_vm_push(thr, perlz_val_undef());
                    }
                    break;
                }
                if (perlz_arr_get(thr, thr->locals[slot].u.arr, idx, &out) == 0) {
                    (void)pz_vm_push(thr, out);
                }
                break;
            }

            case PERLZ_OP_ARR_SET: {
                utility_u32_t slot = base_slot + arg;
                perlz_val_t val, iv;
                int fl = 0; utility_i64_t idx = 0; double df = 0.0;
                if (pz_vm_pop(thr, &val) != 0 || pz_vm_pop(thr, &iv) != 0) break;
                if (slot >= thr->locals_cap ||
                    thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_ARR ||
                    perlz_val_to_num(&iv, &fl, &idx, &df) != 0) {
                    perlz_val_drop(thr, &val);
                    perlz_val_drop(thr, &iv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                perlz_val_drop(thr, &iv);
                (void)perlz_arr_set(thr, thr->locals[slot].u.arr, idx, val);
                break;
            }

            case PERLZ_OP_ARR_PUSH: {
                utility_u32_t slot = base_slot + arg;
                perlz_val_t val;
                if (pz_vm_pop(thr, &val) != 0) break;
                if (slot >= thr->locals_cap ||
                    thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_ARR) {
                    perlz_val_drop(thr, &val);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_arr_push(thr, thr->locals[slot].u.arr, val);
                break;
            }

            case PERLZ_OP_ARR_POP: {
                utility_u32_t slot = base_slot + arg;
                perlz_val_t out;
                if (slot >= thr->locals_cap ||
                    thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_ARR) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_arr_pop(thr, thr->locals[slot].u.arr, &out);
                (void)pz_vm_push(thr, out);
                break;
            }

            case PERLZ_OP_ARR_SORT: {
                perlz_val_t av;
                if (pz_vm_pop(thr, &av) != 0) break;
                if (av.tag != (utility_u32_t)PERLZ_VAL_ARR) {
                    perlz_val_drop(thr, &av);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                if (arg == 1U || arg == 2U) {
                    /* Numeric insertion sort for `sort { $a <=> $b }` / `sort { $b <=> $a }` */
                    perlz_arr_t *arr = av.u.arr;
                    utility_u32_t si;
                    for (si = 1U; si < arr->len; si++) {
                        perlz_val_t key = arr->items[si];
                        int kf = 0; utility_i64_t ki = 0; double kd = 0.0;
                        double kv;
                        utility_u32_t sj = si;
                        (void)perlz_val_to_num(&key, &kf, &ki, &kd);
                        kv = kf ? kd : (double)ki;
                        while (sj > 0U) {
                            int jf = 0; utility_i64_t ji = 0; double jd = 0.0;
                            double jv;
                            (void)perlz_val_to_num(&arr->items[sj - 1U], &jf, &ji, &jd);
                            jv = jf ? jd : (double)ji;
                            if ((arg == 1U && jv <= kv) || (arg == 2U && jv >= kv)) break;
                            arr->items[sj] = arr->items[sj - 1U];
                            sj--;
                        }
                        arr->items[sj] = key;
                    }
                } else {
                    (void)perlz_arr_sort_lex(thr, av.u.arr);
                    if (arg == 3U && av.u.arr->len > 1U) {
                        utility_u32_t lo = 0U, hi = av.u.arr->len - 1U;
                        while (lo < hi) {
                            perlz_val_t tmpv = av.u.arr->items[lo];
                            av.u.arr->items[lo] = av.u.arr->items[hi];
                            av.u.arr->items[hi] = tmpv;
                            lo++;
                            hi--;
                        }
                    }
                }
                (void)pz_vm_push(thr, av);
                break;
            }

            case PERLZ_OP_ARR_SPLICE: {
                utility_u32_t slot = base_slot + arg;
                utility_u32_t repl_cnt, k, old_len, uoff, urem, tail_cnt, new_len;
                perlz_val_t repls[32];
                perlz_val_t lenv, offv, rem_arr, new_arr;
                int fl = 0; utility_i64_t off_i = 0, len_i = 0; double df = 0.0;
                perlz_arr_t *a;
                if (pc >= prog->code_len) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                repl_cnt = prog->code[pc++];
                if (repl_cnt > 32U || thr->sp < repl_cnt + 2U || slot >= thr->locals_cap ||
                    thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_ARR) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                for (k = repl_cnt; k > 0U; k--) {
                    (void)pz_vm_pop(thr, &repls[k - 1U]);
                }
                (void)pz_vm_pop(thr, &lenv);
                (void)pz_vm_pop(thr, &offv);
                (void)perlz_val_to_num(&offv, &fl, &off_i, &df);
                (void)perlz_val_to_num(&lenv, &fl, &len_i, &df);
                perlz_val_drop(thr, &offv);
                perlz_val_drop(thr, &lenv);
                a = thr->locals[slot].u.arr;
                old_len = a->len;
                if (off_i < 0) off_i += (utility_i64_t)old_len;
                if (off_i < 0) off_i = 0;
                if ((utility_u64_t)off_i > (utility_u64_t)old_len) off_i = (utility_i64_t)old_len;
                uoff = (utility_u32_t)off_i;
                if (len_i < 0) len_i = 0;
                if (uoff + (utility_u64_t)len_i > (utility_u64_t)old_len) {
                    urem = old_len - uoff;
                } else {
                    urem = (utility_u32_t)len_i;
                }
                tail_cnt = old_len - uoff - urem;
                new_len = uoff + repl_cnt + tail_cnt;
                if (perlz_arr_create(thr, urem > 0U ? urem : 4U, &rem_arr) != 0 ||
                    perlz_arr_create(thr, new_len > 0U ? new_len : 4U, &new_arr) != 0) {
                    for (k = 0U; k < repl_cnt; k++) perlz_val_drop(thr, &repls[k]);
                    break;
                }
                for (k = 0U; k < uoff; k++) {
                    perlz_val_t cv;
                    if (perlz_val_clone(thr, &a->items[k], &cv) == 0) (void)perlz_arr_push(thr, new_arr.u.arr, cv);
                }
                for (k = 0U; k < urem; k++) {
                    perlz_val_t cv;
                    if (perlz_val_clone(thr, &a->items[uoff + k], &cv) == 0) (void)perlz_arr_push(thr, rem_arr.u.arr, cv);
                }
                for (k = 0U; k < repl_cnt; k++) {
                    (void)perlz_arr_push(thr, new_arr.u.arr, repls[k]);
                }
                for (k = 0U; k < tail_cnt; k++) {
                    perlz_val_t cv;
                    if (perlz_val_clone(thr, &a->items[uoff + urem + k], &cv) == 0) (void)perlz_arr_push(thr, new_arr.u.arr, cv);
                }
                perlz_val_drop(thr, &thr->locals[slot]);
                thr->locals[slot] = new_arr;
                (void)pz_vm_push(thr, rem_arr);
                break;
            }

            case PERLZ_OP_STR_JOIN: {
                perlz_val_t av, sepv, outv;
                char tsep[64];
                utility_slice_t ssep;
                perlz_strbuf_t jb;
                utility_u32_t k;
                if (pz_vm_pop(thr, &av) != 0 || pz_vm_pop(thr, &sepv) != 0) break;
                if (av.tag != (utility_u32_t)PERLZ_VAL_ARR) {
                    perlz_val_drop(thr, &av); perlz_val_drop(thr, &sepv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_val_to_str_view(thr, &sepv, tsep, &ssep);
                perlz_strbuf_init(&jb);
                for (k = 0U; k < av.u.arr->len; k++) {
                    char te[64];
                    utility_slice_t se;
                    if (k > 0U && ssep.len > 0U) {
                        if (perlz_strbuf_append(&jb, ssep.data, ssep.len, (size_t)thr->cfg.max_thr_mem) != 0) {
                            thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                        }
                    }
                    (void)perlz_val_to_str_view(thr, &av.u.arr->items[k], te, &se);
                    if (perlz_strbuf_append(&jb, se.data, se.len, (size_t)thr->cfg.max_thr_mem) != 0) {
                        thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                    }
                }
                perlz_val_drop(thr, &av);
                perlz_val_drop(thr, &sepv);
                if (thr->fault == UTILITY_SUCCESS &&
                    perlz_val_str_owned(thr, jb.data ? jb.data : "", jb.len, &outv) == 0) {
                    (void)pz_vm_push(thr, outv);
                }
                perlz_strbuf_free(&jb);
                break;
            }

            case PERLZ_OP_STR_SPLIT: {
                perlz_val_t strv, sepv, av;
                char ts[64], tsep[64];
                utility_slice_t ss, ssep;
                size_t pos = 0U;
                if (pz_vm_pop(thr, &strv) != 0 || pz_vm_pop(thr, &sepv) != 0) break;
                (void)perlz_val_to_str_view(thr, &strv, ts, &ss);
                (void)perlz_val_to_str_view(thr, &sepv, tsep, &ssep);
                if (perlz_arr_create(thr, 8U, &av) != 0) {
                    perlz_val_drop(thr, &strv); perlz_val_drop(thr, &sepv); break;
                }
                if (ssep.len == 0U) {
                    for (pos = 0U; pos < ss.len; pos++) {
                        perlz_val_t chv;
                        if (perlz_val_str_owned(thr, ss.data + pos, 1U, &chv) != 0 ||
                            perlz_arr_push(thr, av.u.arr, chv) != 0) break;
                    }
                } else {
                    while (pos <= ss.len) {
                        size_t found = ss.len;
                        size_t k;
                        perlz_val_t part;
                        for (k = pos; k + ssep.len <= ss.len; k++) {
                            if (memcmp(ss.data + k, ssep.data, ssep.len) == 0) {
                                found = k;
                                break;
                            }
                        }
                        if (perlz_val_str_owned(thr, ss.data + pos, found - pos, &part) != 0 ||
                            perlz_arr_push(thr, av.u.arr, part) != 0) break;
                        if (found == ss.len) break;
                        pos = found + ssep.len;
                    }
                }
                perlz_val_drop(thr, &strv);
                perlz_val_drop(thr, &sepv);
                if (thr->fault == UTILITY_SUCCESS) (void)pz_vm_push(thr, av);
                else perlz_val_drop(thr, &av);
                break;
            }

            /* --- Phase 2: %hash Opcodes --- */
            case PERLZ_OP_HASH_NEW: {
                perlz_val_t hv;
                utility_u32_t k, need = arg * 2U;
                if (thr->sp < need) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                if (perlz_hash_create(thr, arg > 4U ? arg * 2U : 8U, &hv) != 0) break;
                for (k = 0U; k < arg; k++) {
                    char tk[64];
                    utility_slice_t sk;
                    perlz_val_t kv = thr->stack[thr->sp - need + k * 2U];
                    perlz_val_t vv = thr->stack[thr->sp - need + k * 2U + 1U];
                    thr->stack[thr->sp - need + k * 2U] = perlz_val_undef();
                    thr->stack[thr->sp - need + k * 2U + 1U] = perlz_val_undef();
                    (void)perlz_val_to_str_view(thr, &kv, tk, &sk);
                    if (perlz_hash_set(thr, hv.u.hash, sk.data, sk.len, vv) != 0) {
                        perlz_val_drop(thr, &kv);
                        break;
                    }
                    perlz_val_drop(thr, &kv);
                }
                thr->sp -= need;
                if (thr->fault == UTILITY_SUCCESS) (void)pz_vm_push(thr, hv);
                else perlz_val_drop(thr, &hv);
                break;
            }

            case PERLZ_OP_HASH_GET: {
                utility_u32_t slot = base_slot + arg;
                perlz_val_t kv, out;
                char tk[64];
                utility_slice_t sk;
                if (pz_vm_pop(thr, &kv) != 0) break;
                if (slot >= thr->locals_cap ||
                    thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_HASH) {
                    perlz_val_drop(thr, &kv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_val_to_str_view(thr, &kv, tk, &sk);
                if (perlz_hash_get(thr, thr->locals[slot].u.hash, sk.data, sk.len, &out) == 0) {
                    (void)pz_vm_push(thr, out);
                }
                perlz_val_drop(thr, &kv);
                break;
            }

            case PERLZ_OP_HASH_SET: {
                utility_u32_t slot = base_slot + arg;
                perlz_val_t vv, kv;
                char tk[64];
                utility_slice_t sk;
                if (pz_vm_pop(thr, &vv) != 0 || pz_vm_pop(thr, &kv) != 0) break;
                if (slot >= thr->locals_cap ||
                    thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_HASH) {
                    perlz_val_drop(thr, &vv); perlz_val_drop(thr, &kv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_val_to_str_view(thr, &kv, tk, &sk);
                (void)perlz_hash_set(thr, thr->locals[slot].u.hash, sk.data, sk.len, vv);
                perlz_val_drop(thr, &kv);
                break;
            }

            case PERLZ_OP_HASH_EXISTS: {
                utility_u32_t slot = base_slot + arg;
                perlz_val_t kv;
                char tk[64];
                utility_slice_t sk;
                int ex;
                if (pz_vm_pop(thr, &kv) != 0) break;
                if (slot >= thr->locals_cap ||
                    thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_HASH) {
                    perlz_val_drop(thr, &kv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_val_to_str_view(thr, &kv, tk, &sk);
                ex = perlz_hash_exists(thr->locals[slot].u.hash, sk.data, sk.len);
                perlz_val_drop(thr, &kv);
                (void)pz_vm_push(thr, perlz_val_bool(ex));
                break;
            }

            case PERLZ_OP_HASH_DELETE: {
                utility_u32_t slot = base_slot + arg;
                perlz_val_t kv, oldv;
                char tk[64];
                utility_slice_t sk;
                if (pz_vm_pop(thr, &kv) != 0) break;
                if (slot >= thr->locals_cap ||
                    thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_HASH) {
                    perlz_val_drop(thr, &kv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_val_to_str_view(thr, &kv, tk, &sk);
                (void)perlz_hash_delete(thr, thr->locals[slot].u.hash, sk.data, sk.len, &oldv);
                perlz_val_drop(thr, &kv);
                (void)pz_vm_push(thr, oldv);
                break;
            }

            case PERLZ_OP_HASH_KEYS:
            case PERLZ_OP_HASH_VALUES: {
                perlz_val_t *hv = NULL;
                perlz_val_t av;
                if ((arg & 0x800000U) != 0U) {
                    utility_u32_t oslot = arg & 0x7FFFFFU;
                    if (oslot < thr->ours_cap) hv = &thr->ours[oslot];
                } else {
                    utility_u32_t slot = base_slot + arg;
                    if (slot < thr->locals_cap) hv = &thr->locals[slot];
                }
                if (!hv || hv->tag != (utility_u32_t)PERLZ_VAL_HASH) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                if ((op == PERLZ_OP_HASH_KEYS
                         ? perlz_hash_keys(thr, hv->u.hash, &av)
                         : perlz_hash_values(thr, hv->u.hash, &av)) == 0) {
                    (void)pz_vm_push(thr, av);
                }
                break;
            }

            /* --- Phase 2: Layer 0 Pike VM Regex Opcodes --- */
            case PERLZ_OP_REGEX_MATCH: {
                perlz_val_t sv;
                int matched = 0;
                if (arg >= prog->regex_len) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                if (pz_vm_pop(thr, &sv) != 0) break;
                if (pz_vm_run_regex_match(thr, &prog->regexes[arg], &sv, &matched) == 0) {
                    (void)pz_vm_push(thr, perlz_val_bool(matched));
                }
                perlz_val_drop(thr, &sv);
                break;
            }

            case PERLZ_OP_REGEX_SUBST: {
                utility_u32_t ridx;
                utility_i64_t cnt = 0;
                if (pc >= prog->code_len) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                ridx = prog->code[pc++];
                if (ridx >= prog->regex_len) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                if ((arg & 0x800000U) != 0U) {
                    utility_u32_t oslot = arg & 0x7FFFFFU;
                    if (oslot >= thr->ours_cap) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                    if (pz_vm_run_regex_subst(thr, &prog->regexes[ridx], &thr->ours[oslot], &cnt) == 0) {
                        (void)pz_vm_push(thr, perlz_val_int(cnt));
                    }
                } else {
                    utility_u32_t slot = base_slot + arg;
                    if (slot >= thr->locals_cap) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                    if (pz_vm_run_regex_subst(thr, &prog->regexes[ridx], &thr->locals[slot], &cnt) == 0) {
                        (void)pz_vm_push(thr, perlz_val_int(cnt));
                    }
                }
                break;
            }

            case PERLZ_OP_LOAD_CAPTURE: {
                if (arg < thr->re_cap_count && arg < UTILITY_REGEX_MAX_GROUPS &&
                    thr->re_cap_present[arg] && thr->re_subject != NULL) {
                    perlz_val_t cv;
                    if (perlz_val_str_owned(thr,
                                            thr->re_subject + thr->re_cap_off[arg],
                                            thr->re_cap_len[arg], &cv) == 0) {
                        (void)pz_vm_push(thr, cv);
                    }
                } else {
                    (void)pz_vm_push(thr, perlz_val_undef());
                }
                break;
            }

            /* --- Phase 3: OS Threads, Bounded Channels & defined() --- */
            case PERLZ_OP_IS_DEFINED: {
                perlz_val_t v;
                int def;
                if (pz_vm_pop(thr, &v) != 0) break;
                def = (v.tag != (utility_u32_t)PERLZ_VAL_UNDEF);
                perlz_val_drop(thr, &v);
                (void)pz_vm_push(thr, perlz_val_bool(def));
                break;
            }

            case PERLZ_OP_CHAN_NEW: {
                perlz_val_t capv, chv;
                int fl = 0; utility_i64_t cap_i = 0; double df = 0.0;
                perlz_chan_t *ch;
                if (pz_vm_pop(thr, &capv) != 0) break;
                if (perlz_val_to_num(&capv, &fl, &cap_i, &df) != 0 || cap_i < 1 ||
                    (utility_u64_t)cap_i > (utility_u64_t)PERLZ_CHAN_MAX_CAP) {
                    perlz_val_drop(thr, &capv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                perlz_val_drop(thr, &capv);
                ch = perlz_chan_create((utility_u32_t)cap_i, thr->run_ctx);
                if (!ch) { thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION; break; }
                chv.tag = (utility_u32_t)PERLZ_VAL_CHAN;
                chv.flags = PERLZ_VFLAG_NONE;
                chv.u.chan = ch;
                (void)pz_vm_push(thr, chv);
                break;
            }

            case PERLZ_OP_CHAN_SEND: {
                perlz_val_t val, chv;
                perlz_chan_msg_t msg;
                int rc_send;
                if (pz_vm_pop(thr, &val) != 0 || pz_vm_pop(thr, &chv) != 0) break;
                if (chv.tag != (utility_u32_t)PERLZ_VAL_CHAN || !chv.u.chan) {
                    perlz_val_drop(thr, &val);
                    perlz_val_drop(thr, &chv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                if (perlz_msg_from_val(&val, &msg, 0U) != 0) {
                    perlz_val_drop(thr, &val);
                    perlz_val_drop(thr, &chv);
                    thr->fault = UTILITY_ERR_SEC_OVERFLOW;
                    break;
                }
                perlz_val_drop(thr, &val);
                rc_send = perlz_chan_send(chv.u.chan, &msg, thr->run_ctx);
                perlz_val_drop(thr, &chv);
                (void)pz_vm_push(thr, perlz_val_bool(rc_send == 0));
                break;
            }

            case PERLZ_OP_CHAN_RECV: {
                perlz_val_t chv, outv;
                perlz_chan_msg_t msg;
                int got;
                if (pz_vm_pop(thr, &chv) != 0) break;
                if (chv.tag != (utility_u32_t)PERLZ_VAL_CHAN || !chv.u.chan) {
                    perlz_val_drop(thr, &chv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                got = perlz_chan_recv(chv.u.chan, &msg, thr->run_ctx);
                perlz_val_drop(thr, &chv);
                if (got) {
                    if (perlz_msg_to_val(thr, &msg, &outv, 0U) == 0) {
                        (void)pz_vm_push(thr, outv);
                    }
                    perlz_msg_free(&msg);
                } else {
                    (void)pz_vm_push(thr, perlz_val_undef());
                }
                break;
            }

            case PERLZ_OP_CHAN_CLOSE: {
                perlz_val_t chv;
                if (pz_vm_pop(thr, &chv) != 0) break;
                if (chv.tag != (utility_u32_t)PERLZ_VAL_CHAN || !chv.u.chan) {
                    perlz_val_drop(thr, &chv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }
                perlz_chan_close(chv.u.chan);
                perlz_val_drop(thr, &chv);
                break;
            }

            case PERLZ_OP_SPAWN: {
                utility_u32_t argc, k;
                perlz_spawn_pkt_t *pkt;
                pthread_t tid;
                int p_rc;
                if (pc >= prog->code_len || arg >= prog->sub_len) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                argc = prog->code[pc++];
                if (thr->sp < argc) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }

                pkt = (perlz_spawn_pkt_t *)calloc(1U, sizeof(perlz_spawn_pkt_t));
                if (!pkt) { thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION; break; }
                pkt->prog = prog;
                pkt->cfg = thr->cfg;
                pkt->run_ctx = thr->run_ctx;
                pkt->out_fp = thr->out_fp;
                pkt->out_mem = thr->out_mem;
                pkt->err_fp = thr->err_fp;
                pkt->sub_idx = arg;
                pkt->argc = argc;

                if (argc > 0U) {
                    pkt->args = (perlz_chan_msg_t *)calloc(argc, sizeof(perlz_chan_msg_t));
                    if (!pkt->args) {
                        pz_spawn_pkt_free(pkt);
                        thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION;
                        break;
                    }
                }
                /* Deep-copy args & bump channel refcnts in parent BEFORE pthread_create */
                for (k = argc; k > 0U; k--) {
                    perlz_val_t av;
                    (void)pz_vm_pop(thr, &av);
                    if (thr->fault == UTILITY_SUCCESS) {
                        if (perlz_msg_from_val(&av, &pkt->args[k - 1U], 0U) != 0) {
                            thr->fault = UTILITY_ERR_SEC_OVERFLOW;
                        }
                    }
                    perlz_val_drop(thr, &av);
                }
                if (thr->fault != UTILITY_SUCCESS) {
                    pz_spawn_pkt_free(pkt);
                    break;
                }

                /* Check worker cap before spawning */
                (void)pthread_mutex_lock(&thr->run_ctx->mtx);
                if (thr->run_ctx->worker_count >= PERLZ_MAX_THREADS) {
                    (void)pthread_mutex_unlock(&thr->run_ctx->mtx);
                    pz_spawn_pkt_free(pkt);
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                    break;
                }
                p_rc = pthread_create(&tid, NULL, pz_worker_entry, pkt);
                if (p_rc != 0) {
                    (void)pthread_mutex_unlock(&thr->run_ctx->mtx);
                    pz_spawn_pkt_free(pkt);
                    thr->fault = UTILITY_ERROR;
                    break;
                }
                thr->run_ctx->workers[thr->run_ctx->worker_count++] = tid;
                (void)pthread_mutex_unlock(&thr->run_ctx->mtx);
                break;
            }

            case PERLZ_OP_JOIN_ALL:
                perlz_run_join_all(thr->run_ctx, 0);
                break;

            /* --- Tier 3 ABI: Registered Host C/C++ Callback or Unified XS Registry --- */
            case PERLZ_OP_CALL_HOST: {
                utility_u32_t argc, k;
                perlz_val_t stack_args[16];
                perlz_val_t *args = stack_args;
                const perlz_xs_fn_t *xsfn = NULL;

                if (pc >= prog->code_len || arg >= prog->host_len) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                argc = prog->code[pc++];
                if (thr->sp < argc) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }

                if (prog->hosts[arg].fn != NULL) {
                    perlz_call_t call;
                    utility_i32_t hrc;
                    if (argc > 16U) {
                        args = (perlz_val_t *)calloc(argc, sizeof(perlz_val_t));
                        if (!args) { thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION; break; }
                    }
                    for (k = argc; k > 0U; k--) {
                        (void)pz_vm_pop(thr, &args[k - 1U]);
                    }
                    memset(&call, 0, sizeof(call));
                    call.thr = thr;
                    call.args = args;
                    call.argc = argc;
                    call.ret = perlz_val_undef();
                    call.has_ret = 0;

                    hrc = prog->hosts[arg].fn(&call, prog->hosts[arg].userdata);

                    for (k = 0U; k < argc; k++) {
                        perlz_val_drop(thr, &args[k]);
                    }
                    if (args != stack_args) free(args);

                    if (hrc != PERLZ_OK) {
                        perlz_val_drop(thr, &call.ret);
                        if (pz_vm_unwind_try(thr, perlz_xs_status_name(hrc), &pc, &base_slot)) {
                            break;
                        }
                        if (thr->fault == UTILITY_SUCCESS) {
                            thr->fault = (hrc == PERLZ_ERR_LIMIT)
                                             ? UTILITY_ERR_SEC_BOMB_CAP
                                             : UTILITY_ERROR_INVALID_INPUT;
                        }
                        break;
                    }
                    (void)pz_vm_push(thr, call.has_ret ? call.ret : perlz_val_undef());
                    break;
                }

                /* Unified Tier 3 XS Registry lookup: static/prog table first, then Stage-2 dynamic */
                xsfn = perlz_xs_reg_lookup(&prog->xs_reg, prog->hosts[arg].name, prog->hosts[arg].name_len);
                if (!xsfn && thr->dyn_xs_reg != NULL) {
                    xsfn = perlz_xs_reg_lookup(thr->dyn_xs_reg, prog->hosts[arg].name, prog->hosts[arg].name_len);
                }
                if (!xsfn || !xsfn->fn) {
                    char emsg[160];
                    for (k = 0U; k < argc; k++) {
                        perlz_val_t dv;
                        if (pz_vm_pop(thr, &dv) == 0) perlz_val_drop(thr, &dv);
                    }
                    (void)snprintf(emsg, sizeof(emsg), "undefined XS/host function '%s'",
                                   prog->hosts[arg].name ? prog->hosts[arg].name : "");
                    if (pz_vm_unwind_try(thr, emsg, &pc, &base_slot)) break;
                    (void)snprintf(thr->eval_err, sizeof(thr->eval_err), "%s", emsg);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT;
                    break;
                }

                {
                    perlz_frame_t frame;
                    utility_arena_mark_t mk;
                    perlz_status_t hrc;
                    if (argc > 16U) {
                        args = (perlz_val_t *)calloc(argc, sizeof(perlz_val_t));
                        if (!args) { thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION; break; }
                    }
                    for (k = argc; k > 0U; k--) {
                        (void)pz_vm_pop(thr, &args[k - 1U]);
                    }
                    memset(&frame, 0, sizeof(frame));
                    frame.thr = thr;
                    frame.args = args;
                    frame.argc = argc;
                    frame.ret = perlz_val_undef();
                    frame.has_ret = 0;

                    mk = utility_arena_mark(&thr->scratch_arena);
                    hrc = xsfn->fn(thr, &frame);
                    (void)utility_arena_reset_to(&thr->scratch_arena, mk);

                    for (k = 0U; k < argc; k++) {
                        perlz_val_drop(thr, &args[k]);
                    }
                    if (args != stack_args) free(args);

                    if (hrc != PERLZ_OK) {
                        const char *emsg = frame.err_msg[0] ? frame.err_msg : perlz_xs_status_name(hrc);
                        perlz_val_drop(thr, &frame.ret);
                        if (pz_vm_unwind_try(thr, emsg, &pc, &base_slot)) {
                            break;
                        }
                        (void)snprintf(thr->eval_err, sizeof(thr->eval_err), "%s", emsg);
                        thr->abi_fault_override = hrc;
                        thr->fault = (hrc == PERLZ_ERR_LIMIT)
                                         ? UTILITY_ERR_SEC_BOMB_CAP
                                         : UTILITY_ERROR_INVALID_INPUT;
                        break;
                    }
                    (void)pz_vm_push(thr, frame.has_ret ? frame.ret : perlz_val_undef());
                    break;
                }
            }

            /* --- Phase 4a: Bounded Binary-Safe Thread-Local I/O & chomp --- */
            case PERLZ_OP_FILE_OPEN: {
                perlz_val_t pv, mv, fhv;
                char tp[64], tm[64];
                utility_slice_t sp, sm;
                if (pz_vm_pop(thr, &pv) != 0 || pz_vm_pop(thr, &mv) != 0) break;
                (void)perlz_val_to_str_view(thr, &pv, tp, &sp);
                (void)perlz_val_to_str_view(thr, &mv, tm, &sm);
                if (perlz_io_open(thr, sm.data, sm.len, sp.data, sp.len, &fhv) == 0) {
                    (void)pz_vm_push(thr, fhv);
                }
                perlz_val_drop(thr, &pv);
                perlz_val_drop(thr, &mv);
                break;
            }

            case PERLZ_OP_FILE_CLOSE: {
                perlz_val_t fhv;
                int ok = 0;
                if (pz_vm_pop(thr, &fhv) != 0) break;
                if (fhv.tag != (utility_u32_t)PERLZ_VAL_FH) {
                    perlz_val_drop(thr, &fhv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_io_close(thr, fhv.u.i, &ok);
                perlz_val_drop(thr, &fhv);
                (void)pz_vm_push(thr, perlz_val_bool(ok));
                break;
            }

            case PERLZ_OP_FILE_READLINE: {
                perlz_val_t outv;
                if (arg == 1U) {
                    if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U && thr->in_fp == NULL) {
                        thr->fault = UTILITY_ERROR_INVALID_INPUT;
                        thr->abi_fault_override = PERLZ_ERR_PERM;
                        break;
                    }
                    if (perlz_io_readline_fp(thr, thr->in_fp ? thr->in_fp : stdin, &outv) == 0) {
                        (void)pz_vm_push(thr, outv);
                    }
                } else {
                    perlz_val_t fhv;
                    if (pz_vm_pop(thr, &fhv) != 0) break;
                    if (fhv.tag != (utility_u32_t)PERLZ_VAL_FH) {
                        perlz_val_drop(thr, &fhv);
                        thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                    }
                    if (perlz_io_readline_slot(thr, fhv.u.i, &outv) == 0) {
                        (void)pz_vm_push(thr, outv);
                    }
                    perlz_val_drop(thr, &fhv);
                }
                break;
            }

            case PERLZ_OP_FILE_WRITE: {
                perlz_val_t dv, fhv;
                char td[64];
                utility_slice_t sd;
                int ok = 0;
                if (pz_vm_pop(thr, &dv) != 0 || pz_vm_pop(thr, &fhv) != 0) break;
                if (fhv.tag != (utility_u32_t)PERLZ_VAL_FH) {
                    perlz_val_drop(thr, &dv);
                    perlz_val_drop(thr, &fhv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_val_to_str_view(thr, &dv, td, &sd);
                if (perlz_io_write_slot(thr, fhv.u.i, sd.data, sd.len, &ok) == 0) {
                    (void)pz_vm_push(thr, perlz_val_bool(ok));
                }
                perlz_val_drop(thr, &dv);
                perlz_val_drop(thr, &fhv);
                break;
            }

            case PERLZ_OP_CHOMP: {
                utility_u32_t slot = base_slot + arg;
                utility_i64_t trimmed = 0;
                if (slot >= thr->locals_cap) { thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break; }
                if (thr->locals[slot].tag == (utility_u32_t)PERLZ_VAL_STR &&
                    thr->locals[slot].u.s.len > 0U &&
                    thr->locals[slot].u.s.data[thr->locals[slot].u.s.len - 1U] == '\n') {
                    size_t nlen = thr->locals[slot].u.s.len - 1U;
                    perlz_val_t nv;
                    if (nlen > 0U && thr->locals[slot].u.s.data[nlen - 1U] == '\r') {
                        nlen--;
                    }
                    if (perlz_val_str_owned(thr, thr->locals[slot].u.s.data, nlen, &nv) == 0) {
                        perlz_val_drop(thr, &thr->locals[slot]);
                        thr->locals[slot] = nv;
                        trimmed = 1;
                    }
                }
                (void)pz_vm_push(thr, perlz_val_int(trimmed));
                break;
            }

            /* --- Phase 4b: Layer 0 Systems Intrinsics --- */
            case PERLZ_OP_SYS_SHA256:
            case PERLZ_OP_SYS_GZIP_ENC:
            case PERLZ_OP_SYS_GZIP_DEC:
            case PERLZ_OP_SYS_XZ_ENC:
            case PERLZ_OP_SYS_XZ_DEC:
            case PERLZ_OP_SYS_ZSTD_ENC:
            case PERLZ_OP_SYS_ZSTD_DEC:
            case PERLZ_OP_SYS_HTTP_GET: {
                perlz_val_t inv, outv;
                char tmp[64];
                utility_slice_t sl;
                int s_rc = -1;
                if (pz_vm_pop(thr, &inv) != 0) break;
                (void)perlz_val_to_str_view(thr, &inv, tmp, &sl);
                if (op == PERLZ_OP_SYS_SHA256)        s_rc = perlz_sys_sha256(thr, sl.data, sl.len, &outv);
                else if (op == PERLZ_OP_SYS_GZIP_ENC) s_rc = perlz_sys_gzip_enc(thr, sl.data, sl.len, &outv);
                else if (op == PERLZ_OP_SYS_GZIP_DEC) s_rc = perlz_sys_gzip_dec(thr, sl.data, sl.len, &outv);
                else if (op == PERLZ_OP_SYS_XZ_ENC)   s_rc = perlz_sys_xz_enc(thr, sl.data, sl.len, &outv);
                else if (op == PERLZ_OP_SYS_XZ_DEC)   s_rc = perlz_sys_xz_dec(thr, sl.data, sl.len, &outv);
                else if (op == PERLZ_OP_SYS_ZSTD_ENC) s_rc = perlz_sys_zstd_enc(thr, sl.data, sl.len, &outv);
                else if (op == PERLZ_OP_SYS_ZSTD_DEC) s_rc = perlz_sys_zstd_dec(thr, sl.data, sl.len, &outv);
                else                                  s_rc = perlz_sys_http_get(thr, sl.data, sl.len, &outv);
                perlz_val_drop(thr, &inv);
                if (s_rc == 0) (void)pz_vm_push(thr, outv);
                break;
            }

            case PERLZ_OP_SYS_DIFF: {
                perlz_val_t nv, ov, outv;
                char tn[64], to[64];
                utility_slice_t sn, so;
                if (pz_vm_pop(thr, &nv) != 0 || pz_vm_pop(thr, &ov) != 0) break;
                (void)perlz_val_to_str_view(thr, &nv, tn, &sn);
                (void)perlz_val_to_str_view(thr, &ov, to, &so);
                if (perlz_sys_diff_unified(thr, so.data, so.len, sn.data, sn.len, &outv) == 0) {
                    (void)pz_vm_push(thr, outv);
                }
                perlz_val_drop(thr, &nv);
                perlz_val_drop(thr, &ov);
                break;
            }

            /* --- Phase 4c: Thread-Local `our`, `bless`, & O(1) Method Dispatch --- */
            case PERLZ_OP_LOAD_OUR: {
                perlz_val_t v;
                if (arg >= thr->ours_cap) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                if (perlz_val_clone(thr, &thr->ours[arg], &v) == 0) {
                    (void)pz_vm_push(thr, v);
                }
                break;
            }

            case PERLZ_OP_STORE_OUR: {
                perlz_val_t v;
                if (arg >= thr->ours_cap) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                if (pz_vm_pop(thr, &v) != 0) break;
                perlz_val_drop(thr, &thr->ours[arg]);
                thr->ours[arg] = v;
                break;
            }

            case PERLZ_OP_BLESS: {
                perlz_val_t cname, hv;
                char tc[64];
                utility_slice_t sc;
                utility_u32_t cid = 0U, k;
                if (pz_vm_pop(thr, &cname) != 0 || pz_vm_pop(thr, &hv) != 0) break;
                if (hv.tag != (utility_u32_t)PERLZ_VAL_HASH || !hv.u.hash) {
                    perlz_val_drop(thr, &cname);
                    perlz_val_drop(thr, &hv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_val_to_str_view(thr, &cname, tc, &sc);
                for (k = 1U; k < prog->class_len; k++) {
                    if (prog->classes[k].name_len == sc.len &&
                        memcmp(prog->classes[k].name, sc.data, sc.len) == 0) {
                        cid = k;
                        break;
                    }
                }
                perlz_val_drop(thr, &cname);
                if (cid == 0U) {
                    perlz_val_drop(thr, &hv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                hv.u.hash->class_id = cid;
                (void)pz_vm_push(thr, hv);
                break;
            }

            case PERLZ_OP_CALL_METHOD: {
                utility_u32_t argc, k, cid, sub_idx, new_base;
                const perlz_sub_t *sub;
                perlz_val_t *objp;
                if (pc >= prog->code_len) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                argc = prog->code[pc++]; /* includes $self at stack[sp - argc] */
                if (argc == 0U || thr->sp < argc || arg >= prog->method_len || !prog->vtable) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                objp = &thr->stack[thr->sp - argc];
                if (objp->tag != (utility_u32_t)PERLZ_VAL_HASH || !objp->u.hash) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                cid = objp->u.hash->class_id;
                if (cid == 0U || cid >= prog->class_len) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                /* O(1) lock-free pre-flattened vtable lookup (zero hash lookups, zero locks) */
                sub_idx = prog->vtable[cid * prog->method_len + arg];
                if (sub_idx == PERLZ_NO_METHOD || sub_idx >= prog->sub_len) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                if (thr->fp >= thr->cfg.max_call_depth) {
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                }
                sub = &prog->subs[sub_idx];
                new_base = base_slot + ((thr->fp == 0U) ? prog->main_locals
                                                        : thr->frames[thr->fp - 1U].local_count);
                if (new_base + sub->local_count > thr->locals_cap) {
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                }
                for (k = 0U; k < sub->local_count; k++) {
                    thr->locals[new_base + k] = perlz_val_undef();
                }
                if (sub->has_args_arr && sub->args_arr_slot < sub->local_count) {
                    perlz_val_t args_v;
                    if (perlz_arr_create(thr, argc > 0U ? argc : 4U, &args_v) != 0) break;
                    for (k = 0U; k < argc; k++) {
                        perlz_val_t ev = thr->stack[thr->sp - argc + k];
                        thr->stack[thr->sp - argc + k] = perlz_val_undef();
                        if (perlz_arr_push(thr, args_v.u.arr, ev) != 0) break;
                    }
                    thr->sp -= argc;
                    thr->locals[new_base + sub->args_arr_slot] = args_v;
                } else {
                    for (k = argc; k > 0U; k--) {
                        perlz_val_t av;
                        (void)pz_vm_pop(thr, &av);
                        if (k - 1U < sub->param_count) thr->locals[new_base + (k - 1U)] = av;
                        else perlz_val_drop(thr, &av);
                    }
                }
                thr->frames[thr->fp].return_pc = pc;
                thr->frames[thr->fp].base_slot = base_slot;
                thr->frames[thr->fp].local_count = sub->local_count;
                thr->frames[thr->fp].stack_base = thr->sp;
                thr->frames[thr->fp].sub_idx = sub_idx;
                thr->fp++;
                base_slot = new_base;
                pc = sub->entry_pc;
                break;
            }

            case PERLZ_OP_HASH_GET_TOP: {
                perlz_val_t kv, hv, outv;
                char tk[64];
                utility_slice_t sk;
                if (pz_vm_pop(thr, &kv) != 0 || pz_vm_pop(thr, &hv) != 0) break;
                if (hv.tag != (utility_u32_t)PERLZ_VAL_HASH || !hv.u.hash) {
                    perlz_val_drop(thr, &kv);
                    perlz_val_drop(thr, &hv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_val_to_str_view(thr, &kv, tk, &sk);
                if (perlz_hash_get(thr, hv.u.hash, sk.data, sk.len, &outv) == 0) {
                    (void)pz_vm_push(thr, outv);
                }
                perlz_val_drop(thr, &kv);
                perlz_val_drop(thr, &hv);
                break;
            }

            /* --- Stage-1 Full miniperl Opcodes --- */
            case PERLZ_OP_BUILTIN: {
                perlz_builtin_id_t bid = (perlz_builtin_id_t)((arg >> 8) & 0xFFFFU);
                utility_u32_t argc = (arg & 0xFFU);
                utility_u32_t k;
                perlz_val_t stack_args[16];
                perlz_val_t *args = stack_args;
                perlz_val_t retv = perlz_val_undef();
                int brc;

                if (thr->sp < argc) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                if (argc > 16U) {
                    args = (perlz_val_t *)calloc(argc, sizeof(perlz_val_t));
                    if (!args) { thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION; break; }
                }
                for (k = argc; k > 0U; k--) {
                    (void)pz_vm_pop(thr, &args[k - 1U]);
                }
                brc = perlz_builtin_invoke(thr, bid, args, argc, &retv);
                for (k = 0U; k < argc; k++) {
                    perlz_val_drop(thr, &args[k]);
                }
                if (args != stack_args) free(args);
                if (brc != 0) {
                    perlz_val_drop(thr, &retv);
                    if (thr->try_sp > 0U) {
                        const char *em = thr->eval_err[0] ? thr->eval_err : "builtin error";
                        (void)pz_vm_unwind_try(thr, em, &pc, &base_slot);
                    } else if (thr->fault == UTILITY_SUCCESS) {
                        thr->fault = UTILITY_ERROR_INVALID_INPUT;
                    }
                    break;
                }
                (void)pz_vm_push(thr, retv);
                break;
            }

            case PERLZ_OP_TRY_BEGIN: {
                if (thr->try_sp >= PERLZ_MAX_TRY_DEPTH) {
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                }
                thr->try_stack[thr->try_sp].catch_pc = arg;
                thr->try_stack[thr->try_sp].saved_fp = thr->fp;
                thr->try_stack[thr->try_sp].saved_sp = thr->sp;
                thr->try_stack[thr->try_sp].saved_base_slot = base_slot;
                thr->try_stack[thr->try_sp].saved_local_sp = thr->local_sp;
                thr->try_sp++;
                thr->eval_err[0] = '\0';
                break;
            }

            case PERLZ_OP_TRY_END: {
                if (thr->try_sp > 0U) thr->try_sp--;
                thr->eval_err[0] = '\0';
                break;
            }

            case PERLZ_OP_DIE: {
                perlz_val_t mv;
                char tm[64];
                char msg[256];
                utility_slice_t sm;
                size_t clen;
                if (pz_vm_pop(thr, &mv) != 0) break;
                (void)perlz_val_to_str_view(thr, &mv, tm, &sm);
                clen = (sm.len < sizeof(msg) - 1U) ? sm.len : (sizeof(msg) - 1U);
                if (clen > 0U) memcpy(msg, sm.data, clen);
                msg[clen] = '\0';
                perlz_val_drop(thr, &mv);
                if (msg[0] == '\0') (void)snprintf(msg, sizeof(msg), "Died");
                if (pz_vm_unwind_try(thr, msg, &pc, &base_slot)) break;
                (void)snprintf(thr->eval_err, sizeof(thr->eval_err), "%s", msg);
                thr->fault = UTILITY_ERROR_INVALID_INPUT;
                break;
            }

            case PERLZ_OP_LOAD_EVAL_ERR: {
                perlz_val_t ev;
                if (perlz_val_str_owned(thr, thr->eval_err, strlen(thr->eval_err), &ev) == 0) {
                    (void)pz_vm_push(thr, ev);
                }
                break;
            }

            case PERLZ_OP_EVAL_STR: {
                perlz_val_t cv;
                char tc[64];
                utility_slice_t sc;
                perlz_prog_t *sub_prog = NULL;
                perlz_result_t sub_res;
                utility_i32_t erc;
                if (pz_vm_pop(thr, &cv) != 0) break;
                (void)perlz_val_to_str_view(thr, &cv, tc, &sc);
                memset(&sub_res, 0, sizeof(sub_res));
                erc = perlz_compile(&thr->cfg, sc.data ? sc.data : "", sc.len, &sub_prog, &sub_res);
                perlz_val_drop(thr, &cv);
                if (erc != PERLZ_OK || !sub_prog) {
                    (void)snprintf(thr->eval_err, sizeof(thr->eval_err), "%s",
                                   sub_res.err_msg[0] ? sub_res.err_msg : "eval compile error");
                    (void)pz_vm_push(thr, perlz_val_undef());
                    break;
                }
                erc = perlz_vm_run_ex(sub_prog, &thr->cfg, thr->in_fp, thr->out_fp,
                                      thr->out_mem, thr->err_fp,
                                      thr->script_argv, thr->script_argc, &sub_res);
                perlz_prog_destroy(sub_prog);
                if (erc != PERLZ_OK) {
                    (void)snprintf(thr->eval_err, sizeof(thr->eval_err), "%s",
                                   sub_res.err_msg[0] ? sub_res.err_msg : "eval runtime error");
                    (void)pz_vm_push(thr, perlz_val_undef());
                } else {
                    thr->eval_err[0] = '\0';
                    (void)pz_vm_push(thr, perlz_val_int(1));
                }
                break;
            }

            case PERLZ_OP_LOCAL_OUR_SAVE: {
                if (arg >= thr->ours_cap || thr->local_sp >= PERLZ_MAX_LOCAL_SAVES) {
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                }
                thr->local_stack[thr->local_sp].our_slot = arg;
                thr->local_stack[thr->local_sp].old_val = thr->ours[arg];
                thr->ours[arg] = perlz_val_undef();
                thr->local_sp++;
                break;
            }

            case PERLZ_OP_LOCAL_OUR_POP: {
                perlz_local_save_t ls;
                if (thr->local_sp == 0U) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                ls = thr->local_stack[--thr->local_sp];
                if (ls.our_slot < thr->ours_cap) {
                    perlz_val_drop(thr, &thr->ours[ls.our_slot]);
                    thr->ours[ls.our_slot] = ls.old_val;
                } else {
                    perlz_val_drop(thr, &ls.old_val);
                }
                break;
            }

            case PERLZ_OP_SUPER_CALL: {
                utility_u32_t argc, cur_cid, pid, sub_idx, new_base, k;
                const perlz_sub_t *sub;
                if (pc + 1U >= prog->code_len) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                argc = prog->code[pc++];
                cur_cid = prog->code[pc++];
                if (argc == 0U || thr->sp < argc || arg >= prog->method_len ||
                    !prog->vtable || cur_cid >= prog->class_len) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                pid = prog->classes[cur_cid].parent_class_id;
                if (pid == 0U || pid >= prog->class_len) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                sub_idx = prog->vtable[pid * prog->method_len + arg];
                if (sub_idx == PERLZ_NO_METHOD || sub_idx >= prog->sub_len) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                if (thr->fp >= thr->cfg.max_call_depth) {
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                }
                sub = &prog->subs[sub_idx];
                new_base = base_slot + ((thr->fp == 0U) ? prog->main_locals
                                                        : thr->frames[thr->fp - 1U].local_count);
                if (new_base + sub->local_count > thr->locals_cap) {
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                }
                for (k = 0U; k < sub->local_count; k++) {
                    thr->locals[new_base + k] = perlz_val_undef();
                }
                if (sub->has_args_arr && sub->args_arr_slot < sub->local_count) {
                    perlz_val_t args_v;
                    if (perlz_arr_create(thr, argc > 0U ? argc : 4U, &args_v) != 0) break;
                    for (k = 0U; k < argc; k++) {
                        perlz_val_t ev = thr->stack[thr->sp - argc + k];
                        thr->stack[thr->sp - argc + k] = perlz_val_undef();
                        if (perlz_arr_push(thr, args_v.u.arr, ev) != 0) break;
                    }
                    thr->sp -= argc;
                    thr->locals[new_base + sub->args_arr_slot] = args_v;
                } else {
                    for (k = argc; k > 0U; k--) {
                        perlz_val_t av;
                        (void)pz_vm_pop(thr, &av);
                        if (k - 1U < sub->param_count) thr->locals[new_base + (k - 1U)] = av;
                        else perlz_val_drop(thr, &av);
                    }
                }
                thr->frames[thr->fp].return_pc = pc;
                thr->frames[thr->fp].base_slot = base_slot;
                thr->frames[thr->fp].local_count = sub->local_count;
                thr->frames[thr->fp].stack_base = thr->sp;
                thr->frames[thr->fp].sub_idx = sub_idx;
                thr->fp++;
                base_slot = new_base;
                pc = sub->entry_pc;
                break;
            }

            case PERLZ_OP_ARR_GET_TOP: {
                perlz_val_t iv, av, outv;
                int fl = 0; utility_i64_t idx = 0; double df = 0.0;
                if (pz_vm_pop(thr, &iv) != 0 || pz_vm_pop(thr, &av) != 0) break;
                if (av.tag != (utility_u32_t)PERLZ_VAL_ARR || !av.u.arr ||
                    perlz_val_to_num(&iv, &fl, &idx, &df) != 0) {
                    perlz_val_drop(thr, &iv);
                    perlz_val_drop(thr, &av);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                if (idx < 0) idx = (utility_i64_t)av.u.arr->len + idx;
                if (perlz_arr_get(thr, av.u.arr, idx, &outv) == 0) {
                    (void)pz_vm_push(thr, outv);
                }
                perlz_val_drop(thr, &iv);
                perlz_val_drop(thr, &av);
                break;
            }

            case PERLZ_OP_ARR_SHIFT: {
                utility_u32_t slot = base_slot + arg;
                perlz_val_t out;
                if (slot >= thr->locals_cap ||
                    thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_ARR) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_arr_shift(thr, thr->locals[slot].u.arr, &out);
                (void)pz_vm_push(thr, out);
                break;
            }

            case PERLZ_OP_ARR_UNSHIFT: {
                utility_u32_t slot = base_slot + arg;
                perlz_val_t val;
                if (pz_vm_pop(thr, &val) != 0) break;
                if (slot >= thr->locals_cap ||
                    thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_ARR) {
                    perlz_val_drop(thr, &val);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)perlz_arr_unshift(thr, thr->locals[slot].u.arr, val);
                break;
            }

            case PERLZ_OP_MAKE_CLOSURE: {
                utility_u32_t cap_cnt, k;
                perlz_val_t caps[32];
                perlz_val_t clv;
                if (pc >= prog->code_len) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                cap_cnt = prog->code[pc++];
                if (cap_cnt > 32U || thr->sp < cap_cnt) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                for (k = cap_cnt; k > 0U; k--) {
                    (void)pz_vm_pop(thr, &caps[k - 1U]);
                }
                if (perlz_val_closure_new(thr, arg, caps, cap_cnt, &clv) == 0) {
                    (void)pz_vm_push(thr, clv);
                }
                for (k = 0U; k < cap_cnt; k++) {
                    perlz_val_drop(thr, &caps[k]);
                }
                break;
            }

            case PERLZ_OP_CALL_CLOSURE: {
                utility_u32_t argc = arg;
                utility_u32_t k, new_base, sub_idx, cap_cnt;
                perlz_val_t clv;
                const perlz_sub_t *sub;
                perlz_val_t stack_args[16];
                if (argc > 16U || thr->sp < argc + 1U) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                for (k = argc; k > 0U; k--) {
                    (void)pz_vm_pop(thr, &stack_args[k - 1U]);
                }
                (void)pz_vm_pop(thr, &clv);
                if (clv.tag != (utility_u32_t)PERLZ_VAL_CLOSURE || !clv.u.closure) {
                    for (k = 0U; k < argc; k++) perlz_val_drop(thr, &stack_args[k]);
                    perlz_val_drop(thr, &clv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                sub_idx = clv.u.closure->sub_idx;
                cap_cnt = clv.u.closure->cap_count;
                if (sub_idx >= prog->sub_len || thr->fp >= thr->cfg.max_call_depth) {
                    for (k = 0U; k < argc; k++) perlz_val_drop(thr, &stack_args[k]);
                    perlz_val_drop(thr, &clv);
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                }
                sub = &prog->subs[sub_idx];
                new_base = base_slot + ((thr->fp == 0U) ? prog->main_locals
                                                        : thr->frames[thr->fp - 1U].local_count);
                if (new_base + sub->local_count > thr->locals_cap) {
                    for (k = 0U; k < argc; k++) perlz_val_drop(thr, &stack_args[k]);
                    perlz_val_drop(thr, &clv);
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                }
                for (k = 0U; k < sub->local_count; k++) {
                    thr->locals[new_base + k] = perlz_val_undef();
                }
                for (k = 0U; k < cap_cnt && k < sub->local_count; k++) {
                    (void)perlz_val_clone(thr, &clv.u.closure->caps[k], &thr->locals[new_base + k]);
                }
                if (sub->has_args_arr && sub->args_arr_slot < sub->local_count) {
                    perlz_val_t args_v;
                    if (perlz_arr_create(thr, argc > 0U ? argc : 4U, &args_v) == 0) {
                        for (k = 0U; k < argc; k++) {
                            if (perlz_arr_push(thr, args_v.u.arr, stack_args[k]) != 0) break;
                        }
                        thr->locals[new_base + sub->args_arr_slot] = args_v;
                    } else {
                        for (k = 0U; k < argc; k++) perlz_val_drop(thr, &stack_args[k]);
                    }
                } else {
                    for (k = 0U; k < argc; k++) {
                        if (cap_cnt + k < sub->param_count) {
                            thr->locals[new_base + cap_cnt + k] = stack_args[k];
                        } else {
                            perlz_val_drop(thr, &stack_args[k]);
                        }
                    }
                }
                thr->frames[thr->fp].return_pc = pc;
                thr->frames[thr->fp].base_slot = base_slot;
                thr->frames[thr->fp].local_count = sub->local_count;
                thr->frames[thr->fp].stack_base = thr->sp;
                thr->frames[thr->fp].sub_idx = sub_idx;
                thr->frames[thr->fp].active_closure = clv;
                thr->fp++;
                base_slot = new_base;
                pc = sub->entry_pc;
                break;
            }

            case PERLZ_OP_HASH_SET_PATH: {
                utility_u32_t slot = base_slot + arg;
                utility_u32_t depth, k;
                perlz_val_t val;
                perlz_val_t keys[16];
                perlz_hash_t *cur_h;
                if (pc >= prog->code_len) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                depth = prog->code[pc++];
                if (depth == 0U || depth > 16U || thr->sp < depth + 1U || slot >= thr->locals_cap) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                (void)pz_vm_pop(thr, &val);
                for (k = depth; k > 0U; k--) {
                    (void)pz_vm_pop(thr, &keys[k - 1U]);
                }
                if (thr->locals[slot].tag == (utility_u32_t)PERLZ_VAL_UNDEF) {
                    perlz_val_t nh;
                    if (perlz_hash_create(thr, 8U, &nh) != 0) {
                        perlz_val_drop(thr, &val);
                        for (k = 0U; k < depth; k++) perlz_val_drop(thr, &keys[k]);
                        break;
                    }
                    thr->locals[slot] = nh;
                }
                if (thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_HASH || !thr->locals[slot].u.hash) {
                    perlz_val_drop(thr, &val);
                    for (k = 0U; k < depth; k++) perlz_val_drop(thr, &keys[k]);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                cur_h = thr->locals[slot].u.hash;
                for (k = 0U; k + 1U < depth; k++) {
                    char tk[64];
                    utility_slice_t sk;
                    perlz_val_t nextv;
                    utility_u32_t si;
                    perlz_hash_t *child_h = NULL;
                    (void)perlz_val_to_str_view(thr, &keys[k], tk, &sk);
                    if (!perlz_hash_exists(cur_h, sk.data, sk.len)) {
                        if (perlz_hash_create(thr, 8U, &nextv) != 0 ||
                            perlz_hash_set(thr, cur_h, sk.data, sk.len, nextv) != 0) {
                            cur_h = NULL;
                            break;
                        }
                    }
                    for (si = 0U; si < cur_h->cap; si++) {
                        if (cur_h->slots[si].state == (utility_u32_t)PZ_HSLOT_USED &&
                            cur_h->slots[si].key_len == sk.len &&
                            (sk.len == 0U || memcmp(cur_h->slots[si].key, sk.data, sk.len) == 0)) {
                            if (cur_h->slots[si].val.tag != (utility_u32_t)PERLZ_VAL_HASH) {
                                perlz_val_t nh2;
                                if (perlz_hash_create(thr, 8U, &nh2) == 0) {
                                    perlz_val_drop(thr, &cur_h->slots[si].val);
                                    cur_h->slots[si].val = nh2;
                                }
                            }
                            if (cur_h->slots[si].val.tag == (utility_u32_t)PERLZ_VAL_HASH) {
                                child_h = cur_h->slots[si].val.u.hash;
                            }
                            break;
                        }
                    }
                    cur_h = child_h;
                    if (!cur_h) break;
                }
                if (cur_h) {
                    char tk[64];
                    utility_slice_t sk;
                    (void)perlz_val_to_str_view(thr, &keys[depth - 1U], tk, &sk);
                    (void)perlz_hash_set(thr, cur_h, sk.data, sk.len, val);
                } else {
                    perlz_val_drop(thr, &val);
                    if (thr->fault == UTILITY_SUCCESS) thr->fault = UTILITY_ERROR_INVALID_INPUT;
                }
                for (k = 0U; k < depth; k++) perlz_val_drop(thr, &keys[k]);
                break;
            }

            case PERLZ_OP_LE_STR:
            case PERLZ_OP_GE_STR:
            case PERLZ_OP_CMP_STR: {
                perlz_val_t b, a;
                char ta[64], tb[64];
                utility_slice_t sa, sb;
                size_t mlen;
                int cmp;
                if (pz_vm_pop(thr, &b) != 0 || pz_vm_pop(thr, &a) != 0) break;
                (void)perlz_val_to_str_view(thr, &a, ta, &sa);
                (void)perlz_val_to_str_view(thr, &b, tb, &sb);
                mlen = (sa.len < sb.len) ? sa.len : sb.len;
                cmp = (mlen > 0U) ? memcmp(sa.data, sb.data, mlen) : 0;
                if (cmp == 0) {
                    if (sa.len < sb.len) cmp = -1;
                    else if (sa.len > sb.len) cmp = 1;
                }
                perlz_val_drop(thr, &a);
                perlz_val_drop(thr, &b);
                if (op == PERLZ_OP_CMP_STR) {
                    (void)pz_vm_push(thr, perlz_val_int(cmp < 0 ? -1 : (cmp > 0 ? 1 : 0)));
                } else if (op == PERLZ_OP_LE_STR) {
                    (void)pz_vm_push(thr, perlz_val_bool(cmp <= 0));
                } else {
                    (void)pz_vm_push(thr, perlz_val_bool(cmp >= 0));
                }
                break;
            }

            case PERLZ_OP_CMP_NUM: {
                perlz_val_t b, a;
                int af = 0, bf = 0, r = 0;
                utility_i64_t ai = 0, bi = 0;
                double ad = 0.0, bd = 0.0;
                if (pz_vm_pop(thr, &b) != 0 || pz_vm_pop(thr, &a) != 0) break;
                if (perlz_val_to_num(&a, &af, &ai, &ad) != 0 ||
                    perlz_val_to_num(&b, &bf, &bi, &bd) != 0) {
                    perlz_val_drop(thr, &a); perlz_val_drop(thr, &b);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                perlz_val_drop(thr, &a); perlz_val_drop(thr, &b);
                if (af || bf) r = (ad < bd) ? -1 : ((ad > bd) ? 1 : 0);
                else r = (ai < bi) ? -1 : ((ai > bi) ? 1 : 0);
                (void)pz_vm_push(thr, perlz_val_int(r));
                break;
            }

            case PERLZ_OP_STR_REP: {
                perlz_val_t nv, sv, outv;
                int fl = 0; utility_i64_t cnt = 0; double df = 0.0;
                char ts[64];
                utility_slice_t ss;
                perlz_strbuf_t rb;
                utility_i64_t k;
                if (pz_vm_pop(thr, &nv) != 0 || pz_vm_pop(thr, &sv) != 0) break;
                if (perlz_val_to_num(&nv, &fl, &cnt, &df) != 0) cnt = 0;
                (void)perlz_val_to_str_view(thr, &sv, ts, &ss);
                perlz_strbuf_init(&rb);
                if (cnt > 0 && ss.len > 0U) {
                    for (k = 0; k < cnt; k++) {
                        if (perlz_strbuf_append(&rb, ss.data, ss.len, (size_t)thr->cfg.max_thr_mem) != 0) {
                            thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                        }
                    }
                }
                perlz_val_drop(thr, &nv); perlz_val_drop(thr, &sv);
                if (thr->fault == UTILITY_SUCCESS &&
                    perlz_val_str_owned(thr, rb.data ? rb.data : "", rb.len, &outv) == 0) {
                    (void)pz_vm_push(thr, outv);
                }
                perlz_strbuf_free(&rb);
                break;
            }

            case PERLZ_OP_BIT_AND:
            case PERLZ_OP_BIT_OR:
            case PERLZ_OP_BIT_XOR:
            case PERLZ_OP_SHL:
            case PERLZ_OP_SHR: {
                perlz_val_t b, a;
                int af = 0, bf = 0;
                utility_i64_t ai = 0, bi = 0;
                double ad = 0.0, bd = 0.0;
                utility_u64_t ua, ub, ur = 0U;
                if (pz_vm_pop(thr, &b) != 0 || pz_vm_pop(thr, &a) != 0) break;
                if (perlz_val_to_num(&a, &af, &ai, &ad) != 0 ||
                    perlz_val_to_num(&b, &bf, &bi, &bd) != 0) {
                    perlz_val_drop(thr, &a); perlz_val_drop(thr, &b);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                perlz_val_drop(thr, &a); perlz_val_drop(thr, &b);
                ua = (utility_u64_t)ai;
                ub = (utility_u64_t)bi;
                if (op == PERLZ_OP_BIT_AND) ur = ua & ub;
                else if (op == PERLZ_OP_BIT_OR) ur = ua | ub;
                else if (op == PERLZ_OP_BIT_XOR) ur = ua ^ ub;
                else if (op == PERLZ_OP_SHL) ur = (ub < 64U) ? (ua << ub) : 0U;
                else ur = (ub < 64U) ? (ua >> ub) : 0U;
                (void)pz_vm_push(thr, perlz_val_int((utility_i64_t)ur));
                break;
            }

            case PERLZ_OP_BIT_NOT: {
                perlz_val_t a;
                int af = 0; utility_i64_t ai = 0; double ad = 0.0;
                if (pz_vm_pop(thr, &a) != 0) break;
                if (perlz_val_to_num(&a, &af, &ai, &ad) != 0) {
                    perlz_val_drop(thr, &a);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                perlz_val_drop(thr, &a);
                (void)pz_vm_push(thr, perlz_val_int((utility_i64_t)(~(utility_u64_t)ai)));
                break;
            }

            case PERLZ_OP_JMP_DEFINED: {
                perlz_val_t v;
                int def;
                if (pz_vm_pop(thr, &v) != 0) break;
                def = (v.tag != (utility_u32_t)PERLZ_VAL_UNDEF);
                perlz_val_drop(thr, &v);
                if (def) pc = arg;
                break;
            }

            case PERLZ_OP_LOAD_INC: {
                perlz_val_t av;
                utility_u32_t k, cnt = thr->cfg.inc_dir_count;
                if (cnt > 16U) cnt = 16U;
                if (perlz_arr_create(thr, cnt > 0U ? cnt : 4U, &av) != 0) break;
                for (k = 0U; k < cnt && thr->cfg.inc_dirs != NULL; k++) {
                    const char *d = thr->cfg.inc_dirs[k];
                    perlz_val_t sv;
                    if (!d) continue;
                    if (perlz_val_str_owned(thr, d, strlen(d), &sv) != 0 ||
                        perlz_arr_push(thr, av.u.arr, sv) != 0) break;
                }
                if (thr->fault == UTILITY_SUCCESS) (void)pz_vm_push(thr, av);
                else perlz_val_drop(thr, &av);
                break;
            }

            case PERLZ_OP_LOAD_ARGV: {
                perlz_val_t av;
                utility_u32_t k;
                if (perlz_arr_create(thr, thr->script_argc > 0U ? thr->script_argc : 4U, &av) != 0) break;
                for (k = 0U; k < thr->script_argc && thr->script_argv != NULL; k++) {
                    const char *s = thr->script_argv[k];
                    perlz_val_t sv;
                    if (!s) continue;
                    if (perlz_val_str_owned(thr, s, strlen(s), &sv) != 0 ||
                        perlz_arr_push(thr, av.u.arr, sv) != 0) break;
                }
                if (thr->fault == UTILITY_SUCCESS) (void)pz_vm_push(thr, av);
                else perlz_val_drop(thr, &av);
                break;
            }

            case PERLZ_OP_EXIT: {
                perlz_val_t ev;
                int fl = 0; utility_i64_t code = 0; double df = 0.0;
                if (pz_vm_pop(thr, &ev) != 0) break;
                if (perlz_val_to_num(&ev, &fl, &code, &df) != 0) code = 0;
                perlz_val_drop(thr, &ev);
                thr->exit_code = (int)code;
                thr->halted = 1;
                return;
            }

            case PERLZ_OP_ARR_SLICE: {
                utility_u32_t slot = base_slot + arg;
                utility_u32_t cnt, k;
                perlz_val_t av;
                if (pc >= prog->code_len) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                cnt = prog->code[pc++];
                if (thr->sp < cnt || slot >= thr->locals_cap ||
                    thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_ARR) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                if (perlz_arr_create(thr, cnt > 0U ? cnt : 4U, &av) != 0) break;
                for (k = 0U; k < cnt; k++) {
                    perlz_val_t *iv = &thr->stack[thr->sp - cnt + k];
                    int fl = 0; utility_i64_t idx = 0; double df = 0.0;
                    perlz_val_t ev;
                    if (perlz_val_to_num(iv, &fl, &idx, &df) != 0) idx = 0;
                    if (idx < 0) idx = (utility_i64_t)thr->locals[slot].u.arr->len + idx;
                    if (perlz_arr_get(thr, thr->locals[slot].u.arr, idx, &ev) == 0) {
                        (void)perlz_arr_push(thr, av.u.arr, ev);
                    }
                }
                for (k = 0U; k < cnt; k++) {
                    perlz_val_t dv;
                    (void)pz_vm_pop(thr, &dv);
                    perlz_val_drop(thr, &dv);
                }
                (void)pz_vm_push(thr, av);
                break;
            }

            case PERLZ_OP_HASH_SLICE: {
                utility_u32_t slot = base_slot + arg;
                utility_u32_t cnt, k;
                perlz_val_t av;
                if (pc >= prog->code_len) { thr->fault = UTILITY_ERROR_INVALID_INPUT; break; }
                cnt = prog->code[pc++];
                if (thr->sp < cnt || slot >= thr->locals_cap ||
                    thr->locals[slot].tag != (utility_u32_t)PERLZ_VAL_HASH) {
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                if (perlz_arr_create(thr, cnt > 0U ? cnt : 4U, &av) != 0) break;
                for (k = 0U; k < cnt; k++) {
                    char tk[64];
                    utility_slice_t sk;
                    perlz_val_t ev;
                    (void)perlz_val_to_str_view(thr, &thr->stack[thr->sp - cnt + k], tk, &sk);
                    if (perlz_hash_get(thr, thr->locals[slot].u.hash, sk.data, sk.len, &ev) == 0) {
                        (void)perlz_arr_push(thr, av.u.arr, ev);
                    }
                }
                for (k = 0U; k < cnt; k++) {
                    perlz_val_t dv;
                    (void)pz_vm_pop(thr, &dv);
                    perlz_val_drop(thr, &dv);
                }
                (void)pz_vm_push(thr, av);
                break;
            }

            case PERLZ_OP_REQUIRE_RT: {
                perlz_val_t pv;
                char tp[64];
                char path_buf[512];
                utility_slice_t sp;
                utility_u32_t k;
                int already = 0;
                FILE *fp = NULL;
                long fsz;
                char *fbuf = NULL;
                size_t got;
                perlz_prog_t *sub_prog = NULL;
                perlz_result_t sub_res;
                utility_i32_t erc;

                if (pz_vm_pop(thr, &pv) != 0) break;
                (void)perlz_val_to_str_view(thr, &pv, tp, &sp);
                if (sp.len == 0U || sp.len >= 250U) {
                    perlz_val_drop(thr, &pv);
                    if (pz_vm_unwind_try(thr, "invalid require path", &pc, &base_slot)) break;
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                for (k = 0U; k < thr->rt_inc_count; k++) {
                    if (strlen(thr->rt_inc_keys[k]) == sp.len &&
                        memcmp(thr->rt_inc_keys[k], sp.data, sp.len) == 0) {
                        already = 1;
                        break;
                    }
                }
                if (already) {
                    perlz_val_drop(thr, &pv);
                    (void)pz_vm_push(thr, perlz_val_int(1));
                    break;
                }
                if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
                    perlz_val_drop(thr, &pv);
                    thr->abi_fault_override = PERLZ_ERR_PERM;
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                /* Reject '..' traversal in relative require paths */
                if (strstr(sp.data, "..") != NULL) {
                    perlz_val_drop(thr, &pv);
                    if (pz_vm_unwind_try(thr, "require path traversal rejected", &pc, &base_slot)) break;
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                if (sp.data[0] == '/') {
                    (void)snprintf(path_buf, sizeof(path_buf), "%.*s", (int)sp.len, sp.data);
                    fp = fopen(path_buf, "rb");
                } else if (thr->cfg.inc_dirs && thr->cfg.inc_dir_count > 0U) {
                    utility_u32_t dcnt = (thr->cfg.inc_dir_count > 16U) ? 16U : thr->cfg.inc_dir_count;
                    for (k = 0U; k < dcnt; k++) {
                        if (!thr->cfg.inc_dirs[k] || thr->cfg.inc_dirs[k][0] == '\0') continue;
                        (void)snprintf(path_buf, sizeof(path_buf), "%s/%.*s",
                                       thr->cfg.inc_dirs[k], (int)sp.len, sp.data);
                        fp = fopen(path_buf, "rb");
                        if (fp) break;
                    }
                }
                if (!fp) {
                    perlz_val_drop(thr, &pv);
                    if (pz_vm_unwind_try(thr, "cannot locate required file in @INC", &pc, &base_slot)) break;
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                if (fseek(fp, 0L, SEEK_END) != 0) {
                    fclose(fp); perlz_val_drop(thr, &pv);
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                fsz = ftell(fp);
                if (fsz < 0L || (size_t)fsz > (size_t)(1024U * 1024U)) {
                    fclose(fp); perlz_val_drop(thr, &pv);
                    thr->fault = UTILITY_ERR_SEC_BOMB_CAP; break;
                }
                rewind(fp);
                fbuf = (char *)malloc((size_t)fsz + 1U);
                if (!fbuf) {
                    fclose(fp); perlz_val_drop(thr, &pv);
                    thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION; break;
                }
                got = (fsz > 0L) ? fread(fbuf, 1U, (size_t)fsz, fp) : 0U;
                fbuf[got] = '\0';
                fclose(fp);

                memset(&sub_res, 0, sizeof(sub_res));
                erc = perlz_compile(&thr->cfg, fbuf, got, &sub_prog, &sub_res);
                free(fbuf);
                if (erc != PERLZ_OK || !sub_prog) {
                    perlz_val_drop(thr, &pv);
                    if (pz_vm_unwind_try(thr, sub_res.err_msg[0] ? sub_res.err_msg : "require compile error",
                                         &pc, &base_slot)) break;
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                erc = perlz_vm_run_ex(sub_prog, &thr->cfg, thr->in_fp, thr->out_fp,
                                      thr->out_mem, thr->err_fp,
                                      thr->script_argv, thr->script_argc, &sub_res);
                perlz_prog_destroy(sub_prog);
                if (erc != PERLZ_OK) {
                    perlz_val_drop(thr, &pv);
                    if (pz_vm_unwind_try(thr, sub_res.err_msg[0] ? sub_res.err_msg : "require runtime error",
                                         &pc, &base_slot)) break;
                    thr->fault = UTILITY_ERROR_INVALID_INPUT; break;
                }
                if (thr->rt_inc_count < 32U) {
                    (void)snprintf(thr->rt_inc_keys[thr->rt_inc_count++], 128U, "%.*s", (int)sp.len, sp.data);
                }
                perlz_val_drop(thr, &pv);
                (void)pz_vm_push(thr, perlz_val_int(1));
                break;
            }

            default:
                thr->fault = UTILITY_ERROR_INVALID_INPUT;
                break;
        }
    }
}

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
) {
    perlz_thr_t *thr;
    perlz_run_ctx_t run_ctx;
    perlz_cfg_t cfg_copy;
    utility_u32_t i;
    utility_error_t rc;
    utility_i32_t abi_rc;

    if (out_res) memset(out_res, 0, sizeof(*out_res));
    if (!prog) {
        if (out_res) out_res->status_code = PERLZ_ERR_INVALID;
        return PERLZ_ERR_INVALID;
    }
    if (perlz_cfg_validate(cfg, &cfg_copy) != 0) {
        if (out_res) {
            out_res->status_code = PERLZ_ERR_ABI;
            (void)snprintf(out_res->err_msg, sizeof(out_res->err_msg), "perlz_cfg_t ABI version/size mismatch");
        }
        return PERLZ_ERR_ABI;
    }
    if (perlz_run_ctx_init(&run_ctx) != 0) {
        if (out_res) out_res->status_code = PERLZ_ERR_OOM;
        return PERLZ_ERR_OOM;
    }

    thr = (perlz_thr_t *)calloc(1U, sizeof(perlz_thr_t));
    if (!thr) {
        perlz_run_ctx_destroy(&run_ctx);
        if (out_res) out_res->status_code = PERLZ_ERR_OOM;
        return PERLZ_ERR_OOM;
    }

    thr->prog = prog;
    thr->cfg = cfg_copy;
    thr->in_fp = in_fp;
    thr->out_fp = out_fp;
    thr->out_mem = out_mem;
    thr->err_fp = err_fp;
    thr->script_argv = script_argv;
    thr->script_argc = script_argc;
    thr->run_ctx = &run_ctx;
    thr->fault = UTILITY_SUCCESS;

    thr->stack_cap = PERLZ_STACK_MAX;
    thr->locals_cap = PERLZ_LOCALS_MAX;
    thr->ours_cap = (prog->our_count > 0U) ? prog->our_count : 1U;
    thr->frames_cap = thr->cfg.max_call_depth + 4U;

    thr->stack = (perlz_val_t *)calloc(thr->stack_cap, sizeof(perlz_val_t));
    thr->locals = (perlz_val_t *)calloc(thr->locals_cap, sizeof(perlz_val_t));
    thr->ours = (perlz_val_t *)calloc(thr->ours_cap, sizeof(perlz_val_t));
    thr->frames = (perlz_vm_frame_t *)calloc(thr->frames_cap, sizeof(perlz_vm_frame_t));
    if (!thr->stack || !thr->locals || !thr->ours || !thr->frames ||
        perlz_arena_init_heap_safe(&thr->scratch_arena, 8192U, 4U * 1024U * 1024U) != UTILITY_SUCCESS) {
        free(thr->stack);
        free(thr->locals);
        free(thr->ours);
        free(thr->frames);
        free(thr);
        perlz_run_ctx_destroy(&run_ctx);
        if (out_res) out_res->status_code = PERLZ_ERR_OOM;
        return PERLZ_ERR_OOM;
    }

    /* Run per-module init thunks into main thread's isolated `our` slots */
    for (i = 0U; i < prog->mod_init_count && thr->fault == UTILITY_SUCCESS && !thr->halted; i++) {
        utility_u32_t msub = prog->mod_init_subs[i];
        if (msub < prog->sub_len) {
            pz_vm_exec(thr, prog, prog->subs[msub].entry_pc);
        }
    }
    if (thr->fault == UTILITY_SUCCESS && !thr->halted) {
        pz_vm_exec(thr, prog, 0U);
    }

    if (thr->fault != UTILITY_SUCCESS) {
        perlz_run_signal_abort(&run_ctx, thr->fault);
    }
    perlz_run_join_all(&run_ctx, (thr->fault != UTILITY_SUCCESS) ? 1 : 0);

    for (i = 0U; i < thr->local_sp; i++) {
        perlz_val_drop(thr, &thr->local_stack[i].old_val);
    }
    for (i = 0U; i < thr->sp; i++) {
        perlz_val_drop(thr, &thr->stack[i]);
    }
    for (i = 0U; i < thr->locals_cap; i++) {
        perlz_val_drop(thr, &thr->locals[i]);
    }
    for (i = 0U; i < thr->ours_cap; i++) {
        perlz_val_drop(thr, &thr->ours[i]);
    }
    perlz_io_close_all(thr);
    perlz_dir_close_all(thr);
    perlz_re_clear_captures(thr);
    if (thr->dyn_xs_reg != NULL) {
        perlz_xs_reg_destroy(thr->dyn_xs_reg);
        free(thr->dyn_xs_reg);
        thr->dyn_xs_reg = NULL;
    }

    rc = thr->fault;
    if (rc == UTILITY_SUCCESS && run_ctx.worker_fault != UTILITY_SUCCESS) {
        rc = run_ctx.worker_fault;
    }
    abi_rc = (thr->abi_fault_override != PERLZ_OK) ? thr->abi_fault_override : perlz_err_to_abi(rc);
    if (out_res) {
        out_res->status_code = abi_rc;
        out_res->exit_code = (abi_rc == PERLZ_OK) ? thr->exit_code : 1;
        out_res->steps_executed = thr->steps;
        out_res->peak_mem_bytes = thr->mem_peak;
        if (abi_rc != PERLZ_OK) {
            if (thr->eval_err[0] != '\0') {
                (void)snprintf(out_res->err_msg, sizeof(out_res->err_msg), "%s", thr->eval_err);
            } else {
                (void)snprintf(out_res->err_msg, sizeof(out_res->err_msg),
                               (abi_rc == PERLZ_ERR_PERM)  ? "permission denied (ALLOW_IO/ALLOW_NET disabled)" :
                               (abi_rc == PERLZ_ERR_LIMIT) ? "runtime safety limit exceeded" : "runtime error");
            }
        }
    }
    if (abi_rc != PERLZ_OK && thr->cfg.error_fn) {
        const char *emsg = thr->eval_err[0] ? thr->eval_err :
                           ((abi_rc == PERLZ_ERR_PERM)  ? "permission denied (ALLOW_IO/ALLOW_NET disabled)" :
                            (abi_rc == PERLZ_ERR_LIMIT) ? "runtime safety limit exceeded" : "runtime error");
        thr->cfg.error_fn(thr->cfg.userdata, emsg, strlen(emsg));
    }

    {
        utility_u32_t fk;
        for (fk = 0U; fk < thr->fp; fk++) {
            perlz_val_drop(thr, &thr->frames[fk].active_closure);
        }
    }
    perlz_run_ctx_destroy(&run_ctx);
    utility_arena_destroy(&thr->scratch_arena);
    free(thr->stack);
    free(thr->locals);
    free(thr->ours);
    free(thr->frames);
    free(thr);
    return abi_rc;
}

utility_i32_t perlz_vm_run(
    const perlz_prog_t *prog,
    const perlz_cfg_t *cfg,
    FILE *in_fp,
    FILE *out_fp,
    perlz_strbuf_t *out_mem,
    FILE *err_fp,
    perlz_result_t *out_res
) {
    return perlz_vm_run_ex(prog, cfg, in_fp, out_fp, out_mem, err_fp, NULL, 0U, out_res);
}

/* --- Tier 1 & Tier 2 Public ABI Entry Points --- */
PERLZ_API utility_i32_t perlz_run(
    const perlz_prog_t *prog,
    const perlz_cfg_t *run_cfg,
    perlz_result_t *out_res
) {
    FILE *fp = (run_cfg && run_cfg->write_fn) ? NULL : stdout;
    return perlz_vm_run(prog, run_cfg, NULL, fp, NULL, NULL, out_res);
}

PERLZ_API utility_i32_t perlz_eval_buf(
    const perlz_cfg_t *cfg,
    const char *src,
    size_t src_len,
    perlz_result_t *out_res
) {
    perlz_prog_t *prog = NULL;
    utility_i32_t rc = perlz_compile(cfg, src, src_len, &prog, out_res);
    if (rc != PERLZ_OK) return rc;
    rc = perlz_run(prog, cfg, out_res);
    perlz_prog_destroy(prog);
    return rc;
}

PERLZ_API utility_i32_t perlz_eval_cstr(
    const perlz_cfg_t *cfg,
    const char *src,
    perlz_result_t *out_res
) {
    if (!src) {
        if (out_res) { memset(out_res, 0, sizeof(*out_res)); out_res->status_code = PERLZ_ERR_INVALID; }
        return PERLZ_ERR_INVALID;
    }
    return perlz_eval_buf(cfg, src, strlen(src), out_res);
}

PERLZ_API utility_i32_t perlz_run_to_buffer(
    const perlz_prog_t *prog,
    const perlz_cfg_t *cfg,
    char **out_buf,
    size_t *out_len,
    FILE *err_fp,
    perlz_result_t *out_res
) {
    perlz_strbuf_t sb;
    utility_i32_t rc;
    if (!out_buf) return PERLZ_ERR_INVALID;
    *out_buf = NULL;
    if (out_len) *out_len = 0U;

    perlz_strbuf_init(&sb);
    rc = perlz_vm_run(prog, cfg, NULL, NULL, &sb, err_fp, out_res);
    if (!sb.data) {
        sb.data = (char *)malloc(1U);
        if (sb.data) sb.data[0] = '\0';
        sb.len = 0U;
    }
    *out_buf = sb.data;
    if (out_len) *out_len = sb.len;
    return rc;
}

PERLZ_API utility_i32_t perlz_run_to_file(
    const perlz_prog_t *prog,
    const perlz_cfg_t *cfg,
    FILE *out_fp,
    FILE *err_fp,
    perlz_result_t *out_res
) {
    return perlz_vm_run(prog, cfg, NULL, out_fp, NULL, err_fp, out_res);
}

PERLZ_API utility_i32_t perlz_run_with_stdin(
    const perlz_prog_t *prog,
    const perlz_cfg_t *cfg,
    FILE *in_fp,
    FILE *out_fp,
    FILE *err_fp,
    perlz_result_t *out_res
) {
    return perlz_vm_run(prog, cfg, in_fp, out_fp, NULL, err_fp, out_res);
}

/* --- Tier 3 Public ABI: Typed Host Callback Slot Accessors --- */
PERLZ_API utility_u32_t perlz_call_argc(const perlz_call_t *call) {
    return call ? call->argc : 0U;
}

PERLZ_API utility_i32_t perlz_call_arg_i64(const perlz_call_t *call, utility_u32_t idx, utility_i64_t *out) {
    int is_fl = 0;
    utility_i64_t iv = 0;
    double fv = 0.0;
    if (!call || !out) return PERLZ_ERR_INVALID;
    if (idx >= call->argc) return PERLZ_ERR_RANGE;
    if (perlz_val_to_num(&call->args[idx], &is_fl, &iv, &fv) != 0) return PERLZ_ERR_TYPE;
    *out = is_fl ? (utility_i64_t)fv : iv;
    return PERLZ_OK;
}

PERLZ_API utility_i32_t perlz_call_arg_f64(const perlz_call_t *call, utility_u32_t idx, double *out) {
    int is_fl = 0;
    utility_i64_t iv = 0;
    double fv = 0.0;
    if (!call || !out) return PERLZ_ERR_INVALID;
    if (idx >= call->argc) return PERLZ_ERR_RANGE;
    if (perlz_val_to_num(&call->args[idx], &is_fl, &iv, &fv) != 0) return PERLZ_ERR_TYPE;
    *out = is_fl ? fv : (double)iv;
    return PERLZ_OK;
}

PERLZ_API utility_i32_t perlz_call_arg_str(const perlz_call_t *call, utility_u32_t idx,
                                           const char **out_ptr, size_t *out_len) {
    if (!call || !out_ptr || !out_len) return PERLZ_ERR_INVALID;
    if (idx >= call->argc) return PERLZ_ERR_RANGE;
    if (call->args[idx].tag != (utility_u32_t)PERLZ_VAL_STR) return PERLZ_ERR_TYPE;
    *out_ptr = call->args[idx].u.s.data ? call->args[idx].u.s.data : "";
    *out_len = call->args[idx].u.s.len;
    return PERLZ_OK;
}

PERLZ_API utility_i32_t perlz_call_ret_undef(perlz_call_t *call) {
    if (!call) return PERLZ_ERR_INVALID;
    perlz_val_drop(call->thr, &call->ret);
    call->ret = perlz_val_undef();
    call->has_ret = 1;
    return PERLZ_OK;
}

PERLZ_API utility_i32_t perlz_call_ret_bool(perlz_call_t *call, int v) {
    if (!call) return PERLZ_ERR_INVALID;
    perlz_val_drop(call->thr, &call->ret);
    call->ret = perlz_val_bool(v != 0);
    call->has_ret = 1;
    return PERLZ_OK;
}

PERLZ_API utility_i32_t perlz_call_ret_i64(perlz_call_t *call, utility_i64_t v) {
    if (!call) return PERLZ_ERR_INVALID;
    perlz_val_drop(call->thr, &call->ret);
    call->ret = perlz_val_int(v);
    call->has_ret = 1;
    return PERLZ_OK;
}

PERLZ_API utility_i32_t perlz_call_ret_f64(perlz_call_t *call, double v) {
    if (!call) return PERLZ_ERR_INVALID;
    perlz_val_drop(call->thr, &call->ret);
    call->ret = perlz_val_float(v);
    call->has_ret = 1;
    return PERLZ_OK;
}

PERLZ_API utility_i32_t perlz_call_ret_str(perlz_call_t *call, const char *s, size_t len) {
    perlz_val_t sv;
    if (!call || (!s && len > 0U)) return PERLZ_ERR_INVALID;
    if (perlz_val_str_owned(call->thr, s ? s : "", len, &sv) != 0) {
        return perlz_err_to_abi(call->thr->fault);
    }
    perlz_val_drop(call->thr, &call->ret);
    call->ret = sv;
    call->has_ret = 1;
    return PERLZ_OK;
}

PERLZ_API utility_i32_t perlz_call_ret_cstr(perlz_call_t *call, const char *s) {
    if (!s) return PERLZ_ERR_INVALID;
    return perlz_call_ret_str(call, s, strlen(s));
}
