/******************************************************************************
- Filename:    perlz_channel.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Pure ANSI C89 Mutex-Refcounted Bounded Channels & Per-Run
               Concurrency Context for perlz (Phase 3).
               - Zero <stdatomic.h>, zero bare volatile flags, zero globals.
               - Mutex-guarded refcnt with unlock-before-destroy discipline.
               - while-loop cond waits, drain-before-EOF on closed recv,
                 fail-closed on closed send, broadcast on close & abort.
               - Deep-copy message serialization with bounded nesting cap so
                 zero pointers ever cross thread allocators.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_internal.h"

/* Private cross-run mutex serializing Layer 0 utility_arena_init_heap() */
static pthread_mutex_t s_arena_init_mtx = PTHREAD_MUTEX_INITIALIZER;

utility_error_t perlz_arena_init_heap_safe(utility_arena_t *arena, size_t init_cap, size_t max_cap) {
    utility_error_t rc;
    (void)pthread_mutex_lock(&s_arena_init_mtx);
    rc = utility_arena_init_heap(arena, init_cap, max_cap);
    (void)pthread_mutex_unlock(&s_arena_init_mtx);
    return rc;
}

struct perlz_chan {
    pthread_mutex_t   mtx;
    pthread_cond_t    not_full;
    pthread_cond_t    not_empty;
    perlz_chan_msg_t *ring;
    utility_u32_t     cap;
    utility_u32_t     head;
    utility_u32_t     tail;
    utility_u32_t     count;
    int               closed;
    utility_u32_t     refcnt;
};

/* --- Per-Run Shared Context (Zero Mutable Process Globals) --- */
int perlz_run_ctx_init(perlz_run_ctx_t *ctx) {
    if (!ctx) return -1;
    memset(ctx, 0, sizeof(*ctx));
    if (pthread_mutex_init(&ctx->mtx, NULL) != 0) return -1;
    if (pthread_mutex_init(&ctx->out_mtx, NULL) != 0) {
        (void)pthread_mutex_destroy(&ctx->mtx);
        return -1;
    }
    return 0;
}

void perlz_run_ctx_destroy(perlz_run_ctx_t *ctx) {
    utility_u32_t i;
    if (!ctx) return;
    /* All workers MUST already be joined before destroy */
    for (i = 0U; i < ctx->chan_count; i++) {
        if (ctx->chans[i]) perlz_chan_release(ctx->chans[i]);
    }
    free(ctx->chans);
    ctx->chans = NULL;
    ctx->chan_count = 0U;
    ctx->chan_cap = 0U;
    (void)pthread_mutex_destroy(&ctx->out_mtx);
    (void)pthread_mutex_destroy(&ctx->mtx);
}

int perlz_run_is_aborted(perlz_run_ctx_t *ctx) {
    int ab = 0;
    if (!ctx) return 0;
    (void)pthread_mutex_lock(&ctx->mtx);
    ab = ctx->aborted;
    (void)pthread_mutex_unlock(&ctx->mtx);
    return ab;
}

static void pz_run_close_all_chans(perlz_run_ctx_t *ctx) {
    perlz_chan_t **snapshot = NULL;
    utility_u32_t cnt = 0U;
    utility_u32_t i;

    /* Copy channel pointers under ctx->mtx (ctx already holds a ref until destroy).
       NEVER acquire ch->mtx while holding ctx->mtx! */
    (void)pthread_mutex_lock(&ctx->mtx);
    cnt = ctx->chan_count;
    if (cnt > 0U) {
        snapshot = (perlz_chan_t **)malloc((size_t)cnt * sizeof(perlz_chan_t *));
        if (snapshot) {
            for (i = 0U; i < cnt; i++) {
                snapshot[i] = ctx->chans[i];
            }
        }
    }
    (void)pthread_mutex_unlock(&ctx->mtx);

    if (snapshot) {
        for (i = 0U; i < cnt; i++) {
            if (snapshot[i]) {
                perlz_chan_close(snapshot[i]);
            }
        }
        free(snapshot);
    }
}

void perlz_run_signal_abort(perlz_run_ctx_t *ctx, utility_error_t fault) {
    if (!ctx) return;
    (void)pthread_mutex_lock(&ctx->mtx);
    ctx->aborted = 1;
    if (ctx->worker_fault == UTILITY_SUCCESS && fault != UTILITY_SUCCESS) {
        ctx->worker_fault = fault;
    }
    (void)pthread_mutex_unlock(&ctx->mtx);
    pz_run_close_all_chans(ctx);
}

static int pz_run_track_chan(perlz_run_ctx_t *ctx, perlz_chan_t *ch) {
    if (!ctx || !ch) return 0;
    /* Retain BEFORE acquiring ctx->mtx so we never nest ch->mtx inside ctx->mtx */
    perlz_chan_retain(ch);
    (void)pthread_mutex_lock(&ctx->mtx);
    if (ctx->chan_count >= ctx->chan_cap) {
        utility_u32_t ncap = (ctx->chan_cap == 0U) ? 16U : (ctx->chan_cap * 2U);
        perlz_chan_t **nc = (perlz_chan_t **)realloc(
            ctx->chans, (size_t)ncap * sizeof(perlz_chan_t *));
        if (!nc) {
            (void)pthread_mutex_unlock(&ctx->mtx);
            perlz_chan_release(ch);
            return -1;
        }
        ctx->chans = nc;
        ctx->chan_cap = ncap;
    }
    ctx->chans[ctx->chan_count++] = ch;
    (void)pthread_mutex_unlock(&ctx->mtx);
    return 0;
}

int perlz_run_register_worker(perlz_run_ctx_t *ctx, pthread_t tid) {
    int rc = 0;
    if (!ctx) return -1;
    (void)pthread_mutex_lock(&ctx->mtx);
    if (ctx->worker_count >= PERLZ_MAX_THREADS) {
        rc = -1;
    } else {
        ctx->workers[ctx->worker_count++] = tid;
    }
    (void)pthread_mutex_unlock(&ctx->mtx);
    return rc;
}

void perlz_run_join_all(perlz_run_ctx_t *ctx, int force_abort) {
    if (!ctx) return;
    if (force_abort) {
        perlz_run_signal_abort(ctx, UTILITY_SUCCESS);
    }
    for (;;) {
        pthread_t tid;
        int have_one = 0;
        (void)pthread_mutex_lock(&ctx->mtx);
        if (ctx->joined_count < ctx->worker_count) {
            tid = ctx->workers[ctx->joined_count++];
            have_one = 1;
        }
        (void)pthread_mutex_unlock(&ctx->mtx);
        if (!have_one) break;
        (void)pthread_join(tid, NULL);
    }
}

/* --- Deep-Copy Message Serialization (Zero Cross-Thread Allocator Pointers) --- */
void perlz_msg_free(perlz_chan_msg_t *msg) {
    utility_u32_t i;
    if (!msg) return;
    if (msg->tag == (utility_u32_t)PERLZ_VAL_STR) {
        free(msg->u.s.data);
        msg->u.s.data = NULL;
        msg->u.s.len = 0U;
    } else if (msg->tag == (utility_u32_t)PERLZ_VAL_ARR) {
        if (msg->u.arr.items) {
            for (i = 0U; i < msg->u.arr.len; i++) {
                perlz_msg_free(&msg->u.arr.items[i]);
            }
            free(msg->u.arr.items);
        }
        msg->u.arr.items = NULL;
        msg->u.arr.len = 0U;
    } else if (msg->tag == (utility_u32_t)PERLZ_VAL_HASH) {
        if (msg->u.hash.pairs) {
            for (i = 0U; i < msg->u.hash.len; i++) {
                free(msg->u.hash.pairs[i].key);
                if (msg->u.hash.pairs[i].val) {
                    perlz_msg_free(msg->u.hash.pairs[i].val);
                    free(msg->u.hash.pairs[i].val);
                }
            }
            free(msg->u.hash.pairs);
        }
        msg->u.hash.pairs = NULL;
        msg->u.hash.len = 0U;
    } else if (msg->tag == (utility_u32_t)PERLZ_VAL_CHAN) {
        if (msg->u.chan) perlz_chan_release(msg->u.chan);
        msg->u.chan = NULL;
    }
    msg->tag = (utility_u32_t)PERLZ_VAL_UNDEF;
}

int perlz_msg_from_val(const perlz_val_t *src, perlz_chan_msg_t *dst, utility_u32_t depth) {
    utility_u32_t i;
    if (!src || !dst) return -1;
    if (depth > PERLZ_CHAN_MAX_DEPTH) return -1;
    memset(dst, 0, sizeof(*dst));
    dst->tag = src->tag;

    switch ((perlz_val_tag_t)src->tag) {
        case PERLZ_VAL_UNDEF:
            return 0;
        case PERLZ_VAL_BOOL:
        case PERLZ_VAL_INT:
            dst->u.i = src->u.i;
            return 0;
        case PERLZ_VAL_FLOAT:
            dst->u.f = src->u.f;
            return 0;
        case PERLZ_VAL_STR: {
            char *cp = (char *)malloc(src->u.s.len + 1U);
            if (!cp) { dst->tag = (utility_u32_t)PERLZ_VAL_UNDEF; return -1; }
            if (src->u.s.len > 0U && src->u.s.data) {
                memcpy(cp, src->u.s.data, src->u.s.len);
            }
            cp[src->u.s.len] = '\0';
            dst->u.s.data = cp;
            dst->u.s.len = src->u.s.len;
            return 0;
        }
        case PERLZ_VAL_ARR: {
            const perlz_arr_t *a = src->u.arr;
            if (!a || a->len == 0U) {
                dst->u.arr.items = NULL;
                dst->u.arr.len = 0U;
                return 0;
            }
            dst->u.arr.items = (perlz_chan_msg_t *)calloc(a->len, sizeof(perlz_chan_msg_t));
            if (!dst->u.arr.items) { dst->tag = (utility_u32_t)PERLZ_VAL_UNDEF; return -1; }
            dst->u.arr.len = a->len;
            for (i = 0U; i < a->len; i++) {
                if (perlz_msg_from_val(&a->items[i], &dst->u.arr.items[i], depth + 1U) != 0) {
                    perlz_msg_free(dst);
                    return -1;
                }
            }
            return 0;
        }
        case PERLZ_VAL_HASH: {
            const perlz_hash_t *h = src->u.hash;
            utility_u32_t out_i = 0U;
            if (!h || h->used == 0U) {
                dst->u.hash.pairs = NULL;
                dst->u.hash.len = 0U;
                dst->u.hash.class_id = h ? h->class_id : 0U;
                return 0;
            }
            dst->u.hash.pairs = (perlz_chan_kv_t *)calloc(h->used, sizeof(perlz_chan_kv_t));
            if (!dst->u.hash.pairs) { dst->tag = (utility_u32_t)PERLZ_VAL_UNDEF; return -1; }
            dst->u.hash.len = h->used;
            dst->u.hash.class_id = h->class_id;
            for (i = 0U; i < h->cap && out_i < h->used; i++) {
                if (h->slots[i].state == (utility_u32_t)PZ_HSLOT_USED) {
                    char *kcp = (char *)malloc(h->slots[i].key_len + 1U);
                    perlz_chan_msg_t *vm = (perlz_chan_msg_t *)calloc(1U, sizeof(perlz_chan_msg_t));
                    if (!kcp || !vm) {
                        free(kcp);
                        free(vm);
                        perlz_msg_free(dst);
                        return -1;
                    }
                    if (h->slots[i].key_len > 0U) {
                        memcpy(kcp, h->slots[i].key, h->slots[i].key_len);
                    }
                    kcp[h->slots[i].key_len] = '\0';
                    if (perlz_msg_from_val(&h->slots[i].val, vm, depth + 1U) != 0) {
                        free(kcp);
                        free(vm);
                        perlz_msg_free(dst);
                        return -1;
                    }
                    dst->u.hash.pairs[out_i].key = kcp;
                    dst->u.hash.pairs[out_i].key_len = h->slots[i].key_len;
                    dst->u.hash.pairs[out_i].val = vm;
                    out_i++;
                }
            }
            dst->u.hash.len = out_i;
            return 0;
        }
        case PERLZ_VAL_CHAN:
            if (src->u.chan) perlz_chan_retain(src->u.chan);
            dst->u.chan = src->u.chan;
            return 0;
        default:
            dst->tag = (utility_u32_t)PERLZ_VAL_UNDEF;
            return -1;
    }
}

int perlz_msg_to_val(perlz_thr_t *thr, const perlz_chan_msg_t *src, perlz_val_t *dst, utility_u32_t depth) {
    utility_u32_t i;
    if (!thr || !src || !dst) return -1;
    if (depth > PERLZ_CHAN_MAX_DEPTH) {
        thr->fault = UTILITY_ERR_SEC_OVERFLOW;
        return -1;
    }
    switch ((perlz_val_tag_t)src->tag) {
        case PERLZ_VAL_UNDEF:
            *dst = perlz_val_undef();
            return 0;
        case PERLZ_VAL_BOOL:
            *dst = perlz_val_bool(src->u.i != 0);
            return 0;
        case PERLZ_VAL_INT:
            *dst = perlz_val_int(src->u.i);
            return 0;
        case PERLZ_VAL_FLOAT:
            *dst = perlz_val_float(src->u.f);
            return 0;
        case PERLZ_VAL_STR:
            return perlz_val_str_owned(thr, src->u.s.data ? src->u.s.data : "", src->u.s.len, dst);
        case PERLZ_VAL_ARR: {
            perlz_val_t av;
            if (perlz_arr_create(thr, src->u.arr.len > 0U ? src->u.arr.len : 4U, &av) != 0) return -1;
            for (i = 0U; i < src->u.arr.len; i++) {
                perlz_val_t ev;
                if (perlz_msg_to_val(thr, &src->u.arr.items[i], &ev, depth + 1U) != 0 ||
                    perlz_arr_push(thr, av.u.arr, ev) != 0) {
                    perlz_val_drop(thr, &av);
                    return -1;
                }
            }
            *dst = av;
            return 0;
        }
        case PERLZ_VAL_HASH: {
            perlz_val_t hv;
            if (perlz_hash_create(thr, src->u.hash.len > 0U ? src->u.hash.len * 2U : 8U, &hv) != 0) return -1;
            for (i = 0U; i < src->u.hash.len; i++) {
                perlz_val_t ev;
                if (!src->u.hash.pairs[i].val ||
                    perlz_msg_to_val(thr, src->u.hash.pairs[i].val, &ev, depth + 1U) != 0 ||
                    perlz_hash_set(thr, hv.u.hash,
                                   src->u.hash.pairs[i].key,
                                   src->u.hash.pairs[i].key_len, ev) != 0) {
                    perlz_val_drop(thr, &hv);
                    return -1;
                }
            }
            hv.u.hash->class_id = src->u.hash.class_id;
            *dst = hv;
            return 0;
        }
        case PERLZ_VAL_CHAN:
            if (src->u.chan) perlz_chan_retain(src->u.chan);
            dst->tag = (utility_u32_t)PERLZ_VAL_CHAN;
            dst->flags = PERLZ_VFLAG_NONE;
            dst->u.chan = src->u.chan;
            return 0;
        default:
            *dst = perlz_val_undef();
            return -1;
    }
}

/* --- Mutex-Refcounted Bounded Channel --- */
perlz_chan_t *perlz_chan_create(utility_u32_t cap, perlz_run_ctx_t *run_ctx) {
    perlz_chan_t *ch;
    if (cap == 0U) cap = 1U;
    if (cap > PERLZ_CHAN_MAX_CAP) return NULL;

    ch = (perlz_chan_t *)calloc(1U, sizeof(perlz_chan_t));
    if (!ch) return NULL;
    ch->ring = (perlz_chan_msg_t *)calloc(cap, sizeof(perlz_chan_msg_t));
    if (!ch->ring) { free(ch); return NULL; }

    if (pthread_mutex_init(&ch->mtx, NULL) != 0) {
        free(ch->ring); free(ch); return NULL;
    }
    if (pthread_cond_init(&ch->not_full, NULL) != 0) {
        (void)pthread_mutex_destroy(&ch->mtx);
        free(ch->ring); free(ch); return NULL;
    }
    if (pthread_cond_init(&ch->not_empty, NULL) != 0) {
        (void)pthread_cond_destroy(&ch->not_full);
        (void)pthread_mutex_destroy(&ch->mtx);
        free(ch->ring); free(ch); return NULL;
    }
    ch->cap = cap;
    ch->refcnt = 1U;

    if (run_ctx && pz_run_track_chan(run_ctx, ch) != 0) {
        perlz_chan_release(ch);
        return NULL;
    }
    return ch;
}

void perlz_chan_retain(perlz_chan_t *ch) {
    if (!ch) return;
    (void)pthread_mutex_lock(&ch->mtx);
    ch->refcnt++;
    (void)pthread_mutex_unlock(&ch->mtx);
}

void perlz_chan_release(perlz_chan_t *ch) {
    int destroy = 0;
    if (!ch) return;
    (void)pthread_mutex_lock(&ch->mtx);
    if (ch->refcnt > 0U) ch->refcnt--;
    destroy = (ch->refcnt == 0U);
    /* CRITICAL TSan/POSIX RULE: Unlock ch->mtx BEFORE destroying cond/mutex/free! */
    (void)pthread_mutex_unlock(&ch->mtx);

    if (destroy) {
        while (ch->count > 0U) {
            perlz_msg_free(&ch->ring[ch->head]);
            ch->head = (ch->head + 1U) % ch->cap;
            ch->count--;
        }
        (void)pthread_cond_destroy(&ch->not_empty);
        (void)pthread_cond_destroy(&ch->not_full);
        (void)pthread_mutex_destroy(&ch->mtx);
        free(ch->ring);
        free(ch);
    }
}

void perlz_chan_close(perlz_chan_t *ch) {
    if (!ch) return;
    (void)pthread_mutex_lock(&ch->mtx);
    ch->closed = 1;
    /* Broadcast BOTH condvars so all blocked senders & receivers wake cleanly */
    (void)pthread_cond_broadcast(&ch->not_full);
    (void)pthread_cond_broadcast(&ch->not_empty);
    (void)pthread_mutex_unlock(&ch->mtx);
}

/*
 * Returns 0 on success (ownership of *msg moved into ring),
 *        -1 if channel is closed or run is aborted (*msg is freed).
 * Note: perlz_run_signal_abort() closes all channels via perlz_chan_close(),
 * so checking ch->closed under ch->mtx avoids any nested lock with ctx->mtx.
 */
int perlz_chan_send(perlz_chan_t *ch, perlz_chan_msg_t *msg, perlz_run_ctx_t *run_ctx) {
    if (!ch || !msg) return -1;
    if (perlz_run_is_aborted(run_ctx)) {
        perlz_msg_free(msg);
        return -1;
    }
    (void)pthread_mutex_lock(&ch->mtx);
    while (!ch->closed && ch->count == ch->cap) {
        (void)pthread_cond_wait(&ch->not_full, &ch->mtx);
    }
    if (ch->closed) {
        (void)pthread_mutex_unlock(&ch->mtx);
        perlz_msg_free(msg);
        return -1;
    }
    ch->ring[ch->tail] = *msg;
    memset(msg, 0, sizeof(*msg));
    ch->tail = (ch->tail + 1U) % ch->cap;
    ch->count++;
    (void)pthread_cond_signal(&ch->not_empty);
    (void)pthread_mutex_unlock(&ch->mtx);
    return 0;
}

/*
 * Returns 1 if an item was received into *out_msg (drains remaining buffered
 *           items even after ch->closed == 1!),
 *         0 if count == 0 && closed.
 */
int perlz_chan_recv(perlz_chan_t *ch, perlz_chan_msg_t *out_msg, perlz_run_ctx_t *run_ctx) {
    (void)run_ctx;
    if (!ch || !out_msg) return 0;
    memset(out_msg, 0, sizeof(*out_msg));
    (void)pthread_mutex_lock(&ch->mtx);
    while (ch->count == 0U && !ch->closed) {
        (void)pthread_cond_wait(&ch->not_empty, &ch->mtx);
    }
    if (ch->count > 0U) {
        *out_msg = ch->ring[ch->head];
        memset(&ch->ring[ch->head], 0, sizeof(perlz_chan_msg_t));
        ch->head = (ch->head + 1U) % ch->cap;
        ch->count--;
        (void)pthread_cond_signal(&ch->not_full);
        (void)pthread_mutex_unlock(&ch->mtx);
        return 1;
    }
    (void)pthread_mutex_unlock(&ch->mtx);
    return 0;
}
