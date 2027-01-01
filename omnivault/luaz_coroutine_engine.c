/******************************************************************************
- Filename:    luaz_coroutine_engine.c
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Clean-Room Zero-setjmp/longjmp Cooperative Coroutine Engine for
               `luaz` (`coroutine.create`, `resume`, `yield`, `status`).
               - Every `luaz_coro_t` is owned by parent `luaz_state_t->obj_head`
                 (LUAZ_OBJ_CORO) for deterministic zero-leak teardown even when
                 a suspended coroutine is abandoned holding tables/upvalues.
               - Zero setjmp/longjmp, zero globals, pure ANSI C89.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "luaz_coroutine_engine.h"
#include "luaz_value_core.h"
#include "luaz_table_store.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    luaz_val_t    stack[LUAZ_STACK_MAX];
    utility_u32_t top;
    luaz_frame_t  frames[LUAZ_MAX_CALL_DEPTH];
    utility_u32_t frame_count;
    luaz_upval_t *open_upvals;
    luaz_coro_t  *active_coro;
} lz_coro_savepoint_t;

static luaz_status_t lz_coro_create(luaz_state_t *L) {
    utility_u32_t base;
    luaz_val_t fn;
    luaz_coro_t *co;

    if (luaz_gettop(L) < 1) {
        luaz_state_set_error(L, "coroutine.create: expected function");
        return LUAZ_ERR_ARITY;
    }
    base = (L->frame_count > 0U) ? L->frames[L->frame_count - 1U].base : 0U;
    fn = L->stack[base];
    if (fn.type != LUAZ_TFUNC || !fn.u.cl) {
        luaz_state_set_error(L, "coroutine.create: argument must be a Lua function");
        return LUAZ_ERR_TYPE;
    }

    co = (luaz_coro_t *)calloc(1U, sizeof(luaz_coro_t));
    if (!co) return LUAZ_ERR_OOM;
    co->saved_stack = (luaz_val_t *)calloc(LUAZ_CORO_STACK_MAX, sizeof(luaz_val_t));
    co->saved_frames = calloc(LUAZ_CORO_FRAMES_MAX, sizeof(luaz_frame_t));
    if (!co->saved_stack || !co->saved_frames) {
        free(co->saved_stack);
        free(co->saved_frames);
        free(co);
        return LUAZ_ERR_OOM;
    }
    luaz_obj_link(L, &co->hdr, LUAZ_OBJ_CORO);
    co->status = LUAZ_CORO_SUSPENDED;
    co->started = 0;
    co->entry_cl = fn.u.cl;

    return luaz_push_opaque(L, LUAZ_CORO_TAG, co);
}

static luaz_status_t lz_coro_status(luaz_state_t *L) {
    void *ptr = NULL;
    luaz_coro_t *co;
    const char *s = "dead";

    if (luaz_to_opaque(L, 1, LUAZ_CORO_TAG, &ptr) != LUAZ_OK || !ptr) {
        luaz_state_set_error(L, "coroutine.status: expected coroutine");
        return LUAZ_ERR_TYPE;
    }
    co = (luaz_coro_t *)ptr;
    switch (co->status) {
        case LUAZ_CORO_SUSPENDED: s = "suspended"; break;
        case LUAZ_CORO_RUNNING:   s = "running";   break;
        case LUAZ_CORO_NORMAL:    s = "normal";    break;
        case LUAZ_CORO_DEAD:
        default:                  s = "dead";      break;
    }
    return luaz_push_cstr(L, s);
}

static luaz_status_t lz_coro_yield(luaz_state_t *L) {
    luaz_coro_t *co = L->active_coro;
    utility_u32_t base;
    int argc;
    int i;

    if (!co) {
        luaz_state_set_error(L, "attempt to yield from outside a coroutine");
        return LUAZ_ERR_RUNTIME;
    }
    base = (L->frame_count > 0U) ? L->frames[L->frame_count - 1U].base : 0U;
    argc = luaz_gettop(L);
    co->yield_count = 0U;
    for (i = 0; i < argc && co->yield_count < LUAZ_CORO_YIELD_MAX; i++) {
        co->yield_vals[co->yield_count++] = L->stack[base + (utility_u32_t)i];
    }
    if (L->frame_count > 0U) {
        co->yield_ret_base = L->frames[L->frame_count - 1U].ret_base;
        co->yield_nresults = L->frames[L->frame_count - 1U].nresults;
    }
    return LUAZ_YIELD;
}

static luaz_status_t lz_coro_resume(luaz_state_t *L) {
    void *ptr = NULL;
    luaz_coro_t *co;
    int argc = luaz_gettop(L);
    int nargs = (argc > 1) ? (argc - 1) : 0;
    utility_u32_t base;
    luaz_val_t args[LUAZ_CORO_YIELD_MAX];
    luaz_val_t rets[LUAZ_CORO_YIELD_MAX];
    utility_u32_t nret = 0U;
    lz_coro_savepoint_t *sp;
    luaz_coro_t *prev_coro;
    luaz_status_t st;
    int i;
    char err_copy[256];

    if (luaz_to_opaque(L, 1, LUAZ_CORO_TAG, &ptr) != LUAZ_OK || !ptr) {
        luaz_state_set_error(L, "coroutine.resume: expected coroutine");
        return LUAZ_ERR_TYPE;
    }
    co = (luaz_coro_t *)ptr;
    if (co->status != LUAZ_CORO_SUSPENDED) {
        (void)luaz_push_bool(L, 0);
        (void)luaz_push_cstr(L, (co->status == LUAZ_CORO_DEAD)
            ? "cannot resume dead coroutine"
            : "cannot resume non-suspended coroutine");
        return LUAZ_OK;
    }

    if (nargs > (int)LUAZ_CORO_YIELD_MAX) nargs = (int)LUAZ_CORO_YIELD_MAX;
    base = (L->frame_count > 0U) ? L->frames[L->frame_count - 1U].base : 0U;
    for (i = 0; i < nargs; i++) {
        args[i] = L->stack[base + 1U + (utility_u32_t)i];
    }

    sp = (lz_coro_savepoint_t *)malloc(sizeof(lz_coro_savepoint_t));
    if (!sp) return LUAZ_ERR_OOM;

    /* Save caller execution state */
    sp->top = L->top;
    if (sp->top > 0U) {
        memcpy(sp->stack, L->stack, (size_t)sp->top * sizeof(luaz_val_t));
    }
    sp->frame_count = L->frame_count;
    if (sp->frame_count > 0U) {
        memcpy(sp->frames, L->frames, (size_t)sp->frame_count * sizeof(luaz_frame_t));
    }
    sp->open_upvals = L->open_upvals;
    sp->active_coro = L->active_coro;
    prev_coro = L->active_coro;
    if (prev_coro) prev_coro->status = LUAZ_CORO_NORMAL;

    /* Switch active VM state to coroutine */
    L->active_coro = co;
    co->status = LUAZ_CORO_RUNNING;
    L->has_err = 0;
    L->err_msg[0] = '\0';

    if (!co->started) {
        co->started = 1;
        L->frame_count = 0U;
        L->open_upvals = NULL;
        L->stack[0] = luaz_val_closure(co->entry_cl);
        for (i = 0; i < nargs; i++) {
            L->stack[1U + (utility_u32_t)i] = args[i];
        }
        L->top = 1U + (utility_u32_t)nargs;
        st = luaz_vm_call_value(L, 0U, (utility_u32_t)nargs, -1);
    } else {
        /* Restore suspended coroutine stack & frames */
        L->top = co->saved_top;
        if (co->saved_top > 0U) {
            memcpy(L->stack, co->saved_stack, (size_t)co->saved_top * sizeof(luaz_val_t));
        }
        L->frame_count = co->saved_frame_count;
        if (co->saved_frame_count > 0U) {
            memcpy(L->frames, co->saved_frames, (size_t)co->saved_frame_count * sizeof(luaz_frame_t));
        }
        L->open_upvals = co->saved_open_upvals;

        /* Deliver resume arguments as return values of coroutine.yield() */
        if (co->yield_nresults < 0) {
            for (i = 0; i < nargs; i++) {
                L->stack[co->yield_ret_base + (utility_u32_t)i] = args[i];
            }
            L->top = co->yield_ret_base + (utility_u32_t)nargs;
        } else {
            for (i = 0; i < co->yield_nresults; i++) {
                L->stack[co->yield_ret_base + (utility_u32_t)i] =
                    (i < nargs) ? args[i] : luaz_val_nil();
            }
            L->top = co->yield_ret_base + (utility_u32_t)co->yield_nresults;
        }
        st = luaz_vm_run_to_depth(L, 0U);
    }

    err_copy[0] = '\0';
    if (st == LUAZ_YIELD) {
        /* Save coroutine's suspended stack & frames back to co */
        co->status = LUAZ_CORO_SUSPENDED;
        co->saved_top = (L->top <= LUAZ_CORO_STACK_MAX) ? L->top : LUAZ_CORO_STACK_MAX;
        if (co->saved_top > 0U) {
            memcpy(co->saved_stack, L->stack, (size_t)co->saved_top * sizeof(luaz_val_t));
        }
        co->saved_frame_count = (L->frame_count <= LUAZ_CORO_FRAMES_MAX)
            ? L->frame_count : LUAZ_CORO_FRAMES_MAX;
        if (co->saved_frame_count > 0U) {
            memcpy(co->saved_frames, L->frames, (size_t)co->saved_frame_count * sizeof(luaz_frame_t));
        }
        co->saved_open_upvals = L->open_upvals;
        nret = co->yield_count;
        for (i = 0; i < (int)nret; i++) {
            rets[i] = co->yield_vals[i];
        }
    } else if (st == LUAZ_OK) {
        co->status = LUAZ_CORO_DEAD;
        nret = (L->top <= LUAZ_CORO_YIELD_MAX) ? L->top : LUAZ_CORO_YIELD_MAX;
        for (i = 0; i < (int)nret; i++) {
            rets[i] = L->stack[i];
        }
    } else {
        co->status = LUAZ_CORO_DEAD;
        if (L->has_err) {
            memcpy(err_copy, L->err_msg, sizeof(err_copy));
        } else {
            strcpy(err_copy, "coroutine runtime error");
        }
    }

    /* Restore caller execution state */
    L->top = sp->top;
    if (sp->top > 0U) {
        memcpy(L->stack, sp->stack, (size_t)sp->top * sizeof(luaz_val_t));
    }
    L->frame_count = sp->frame_count;
    if (sp->frame_count > 0U) {
        memcpy(L->frames, sp->frames, (size_t)sp->frame_count * sizeof(luaz_frame_t));
    }
    L->open_upvals = sp->open_upvals;
    L->active_coro = sp->active_coro;
    if (prev_coro) prev_coro->status = LUAZ_CORO_RUNNING;
    L->has_err = 0;
    L->err_msg[0] = '\0';
    free(sp);

    if (st == LUAZ_YIELD || st == LUAZ_OK) {
        (void)luaz_push_bool(L, 1);
        for (i = 0; i < (int)nret; i++) {
            if (L->top >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
            L->stack[L->top++] = rets[i];
        }
        return LUAZ_OK;
    }
    (void)luaz_push_bool(L, 0);
    (void)luaz_push_cstr(L, err_copy);
    return LUAZ_OK;
}

luaz_status_t luaz_register_coroutine_lib(luaz_state_t *L) {
    luaz_table_t *ct;
    luaz_val_t v;

    if (!L || !L->globals) return LUAZ_ERR_INVALID;
    ct = luaz_tbl_new(L);
    if (!ct) return LUAZ_ERR_OOM;

    v = luaz_val_cfunc(lz_coro_create);
    (void)luaz_tbl_rawset_cstr(L, ct, "create", &v);
    v = luaz_val_cfunc(lz_coro_resume);
    (void)luaz_tbl_rawset_cstr(L, ct, "resume", &v);
    v = luaz_val_cfunc(lz_coro_yield);
    (void)luaz_tbl_rawset_cstr(L, ct, "yield", &v);
    v = luaz_val_cfunc(lz_coro_status);
    (void)luaz_tbl_rawset_cstr(L, ct, "status", &v);

    v = luaz_val_tbl(ct);
    return luaz_tbl_rawset_cstr(L, L->globals, "coroutine", &v);
}
