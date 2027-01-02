/******************************************************************************
- Filename:    perlz_value.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Flat 24-byte perlz_val_t, metered thread-local OWNED memory,
               value-owned @arr (sparse-bomb protected) and %hash (TOMBSTONE
               open-addressing with >70% compaction), and $0..$15 regex
               subject pinning. Pure ANSI C89, zero <ctype.h>, zero //.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_internal.h"

static int pz_is_space(unsigned char c) {
    return (c == (unsigned char)' '  || c == (unsigned char)'\t' ||
            c == (unsigned char)'\n' || c == (unsigned char)'\r') ? 1 : 0;
}

static utility_u32_t pz_fnv1a_32(const char *s, size_t n) {
    utility_u32_t h = (utility_u32_t)2166136261UL;
    size_t i;
    for (i = 0U; i < n; i++) {
        h ^= (utility_u32_t)(unsigned char)s[i];
        h *= (utility_u32_t)16777619UL;
    }
    return h;
}

PERLZ_API void perlz_cfg_init(perlz_cfg_t *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->abi_version = PERLZ_ABI_VERSION;
    cfg->struct_size = (utility_u32_t)sizeof(perlz_cfg_t);
    cfg->max_steps = PERLZ_DEFAULT_MAX_STEPS;
    cfg->max_thr_mem = PERLZ_DEFAULT_MAX_THR_MEM;
    cfg->max_call_depth = PERLZ_DEFAULT_MAX_CALL_DEPTH;
    cfg->flags = 0U;
    cfg->write_fn = NULL;
    cfg->error_fn = NULL;
    cfg->userdata = NULL;
}

PERLZ_API void perlz_free(void *ptr) {
    if (ptr) free(ptr);
}

int perlz_cfg_validate(const perlz_cfg_t *cfg, perlz_cfg_t *out_copy) {
    if (!out_copy) return -1;
    if (!cfg) {
        perlz_cfg_init(out_copy);
        return 0;
    }
    if (cfg->abi_version != PERLZ_ABI_VERSION ||
        cfg->struct_size != (utility_u32_t)sizeof(perlz_cfg_t)) {
        return -1;
    }
    *out_copy = *cfg;
    if (out_copy->max_steps == 0U) out_copy->max_steps = PERLZ_DEFAULT_MAX_STEPS;
    if (out_copy->max_thr_mem == 0U) out_copy->max_thr_mem = PERLZ_DEFAULT_MAX_THR_MEM;
    if (out_copy->max_call_depth == 0U) out_copy->max_call_depth = PERLZ_DEFAULT_MAX_CALL_DEPTH;
    return 0;
}

utility_i32_t perlz_err_to_abi(utility_error_t err) {
    switch (err) {
        case UTILITY_SUCCESS:                 return PERLZ_OK;
        case UTILITY_ERROR_MEMORY_ALLOCATION: return PERLZ_ERR_OOM;
        case UTILITY_ERR_SEC_BOMB_CAP:
        case UTILITY_ERR_SEC_OVERFLOW:        return PERLZ_ERR_LIMIT;
        case UTILITY_ERROR_NULL_POINTER:      return PERLZ_ERR_INVALID;
        default:                              return PERLZ_ERR_RUNTIME;
    }
}

/* --- Metered Thread-Local Allocator --- */
void *perlz_thr_alloc(perlz_thr_t *thr, size_t nbytes) {
    void *p;
    size_t charge = (nbytes == 0U) ? 1U : nbytes;

    if (!thr) return NULL;
    if ((utility_u64_t)charge > thr->cfg.max_thr_mem ||
        thr->mem_used > thr->cfg.max_thr_mem - (utility_u64_t)charge) {
        thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
        return NULL;
    }
    p = malloc(charge);
    if (!p) {
        thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION;
        return NULL;
    }
    thr->mem_used += (utility_u64_t)charge;
    if (thr->mem_used > thr->mem_peak) {
        thr->mem_peak = thr->mem_used;
    }
    return p;
}

void perlz_thr_free(perlz_thr_t *thr, void *ptr, size_t nbytes) {
    size_t charge = (nbytes == 0U) ? 1U : nbytes;
    if (!ptr) return;
    free(ptr);
    if (thr) {
        if (thr->mem_used >= (utility_u64_t)charge) {
            thr->mem_used -= (utility_u64_t)charge;
        } else {
            thr->mem_used = 0U;
        }
    }
}

/* --- Flat Value Constructors --- */
perlz_val_t perlz_val_undef(void) {
    perlz_val_t v;
    v.tag = (utility_u32_t)PERLZ_VAL_UNDEF;
    v.flags = PERLZ_VFLAG_NONE;
    v.u.i = 0;
    return v;
}

perlz_val_t perlz_val_bool(int b) {
    perlz_val_t v;
    v.tag = (utility_u32_t)PERLZ_VAL_BOOL;
    v.flags = PERLZ_VFLAG_NONE;
    v.u.i = b ? 1 : 0;
    return v;
}

perlz_val_t perlz_val_int(utility_i64_t i) {
    perlz_val_t v;
    v.tag = (utility_u32_t)PERLZ_VAL_INT;
    v.flags = PERLZ_VFLAG_NONE;
    v.u.i = i;
    return v;
}

perlz_val_t perlz_val_uint(utility_u64_t u) {
    perlz_val_t v;
    v.tag = (utility_u32_t)PERLZ_VAL_UINT;
    v.flags = PERLZ_VFLAG_NONE;
    v.u.u64 = u;
    return v;
}

perlz_val_t perlz_val_float(double f) {
    perlz_val_t v;
    v.tag = (utility_u32_t)PERLZ_VAL_FLOAT;
    v.flags = PERLZ_VFLAG_NONE;
    v.u.f = f;
    return v;
}

perlz_val_t perlz_val_opaque(utility_u64_t tag, void *ptr) {
    perlz_val_t v;
    v.tag = (utility_u32_t)PERLZ_VAL_OPAQUE;
    v.flags = PERLZ_VFLAG_NONE;
    v.u.opaque.type_tag = tag;
    v.u.opaque.ptr = ptr;
    return v;
}

perlz_val_t perlz_val_str_borrowed(const char *s, size_t len) {
    perlz_val_t v;
    v.tag = (utility_u32_t)PERLZ_VAL_STR;
    v.flags = PERLZ_VFLAG_BORROWED;
    v.u.s.data = s ? s : "";
    v.u.s.len = len;
    return v;
}

int perlz_val_str_owned(perlz_thr_t *thr, const char *s, size_t len, perlz_val_t *out) {
    char *buf;
    if (!thr || !out) return -1;
    buf = (char *)perlz_thr_alloc(thr, len + 1U);
    if (!buf) return -1;
    if (len > 0U && s) memcpy(buf, s, len);
    buf[len] = '\0';
    out->tag = (utility_u32_t)PERLZ_VAL_STR;
    out->flags = PERLZ_VFLAG_OWNED;
    out->u.s.data = buf;
    out->u.s.len = len;
    return 0;
}

int perlz_val_closure_new(perlz_thr_t *thr, utility_u32_t sub_idx,
                          const perlz_val_t *caps, utility_u32_t cap_count,
                          perlz_val_t *out) {
    perlz_closure_t *cl;
    utility_u32_t i;
    if (!thr || !out) return -1;
    cl = (perlz_closure_t *)perlz_thr_alloc(thr, sizeof(perlz_closure_t));
    if (!cl) return -1;
    cl->sub_idx = sub_idx;
    cl->cap_count = cap_count;
    cl->refcount = 1U;
    cl->caps = NULL;
    if (cap_count > 0U) {
        cl->caps = (perlz_val_t *)perlz_thr_alloc(thr, (size_t)cap_count * sizeof(perlz_val_t));
        if (!cl->caps) {
            perlz_thr_free(thr, cl, sizeof(perlz_closure_t));
            return -1;
        }
        for (i = 0U; i < cap_count; i++) {
            cl->caps[i] = perlz_val_undef();
        }
        for (i = 0U; i < cap_count; i++) {
            if (caps && perlz_val_clone(thr, &caps[i], &cl->caps[i]) != 0) {
                utility_u32_t j;
                for (j = 0U; j < i; j++) perlz_val_drop(thr, &cl->caps[j]);
                perlz_thr_free(thr, cl->caps, (size_t)cap_count * sizeof(perlz_val_t));
                perlz_thr_free(thr, cl, sizeof(perlz_closure_t));
                return -1;
            }
        }
    }
    out->tag = (utility_u32_t)PERLZ_VAL_CLOSURE;
    out->flags = PERLZ_VFLAG_OWNED;
    out->u.closure = cl;
    return 0;
}

static void pz_closure_destroy(perlz_thr_t *thr, perlz_closure_t *cl) {
    utility_u32_t i;
    if (!cl) return;
    if (cl->refcount > 1U) {
        cl->refcount--;
        return;
    }
    if (cl->caps) {
        for (i = 0U; i < cl->cap_count; i++) {
            perlz_val_drop(thr, &cl->caps[i]);
        }
        perlz_thr_free(thr, cl->caps, (size_t)cl->cap_count * sizeof(perlz_val_t));
    }
    perlz_thr_free(thr, cl, sizeof(perlz_closure_t));
}

static void pz_arr_destroy(perlz_thr_t *thr, perlz_arr_t *arr) {
    utility_u32_t i;
    if (!arr) return;
    if (arr->items) {
        for (i = 0U; i < arr->len; i++) {
            perlz_val_drop(thr, &arr->items[i]);
        }
        perlz_thr_free(thr, arr->items, (size_t)arr->cap * sizeof(perlz_val_t));
    }
    perlz_thr_free(thr, arr, sizeof(perlz_arr_t));
}

static void pz_hash_destroy(perlz_thr_t *thr, perlz_hash_t *h) {
    utility_u32_t i;
    if (!h) return;
    if (h->slots) {
        for (i = 0U; i < h->cap; i++) {
            if (h->slots[i].state == (utility_u32_t)PZ_HSLOT_USED) {
                perlz_thr_free(thr, h->slots[i].key, h->slots[i].key_len + 1U);
                perlz_val_drop(thr, &h->slots[i].val);
            }
        }
        perlz_thr_free(thr, h->slots, (size_t)h->cap * sizeof(perlz_hslot_t));
    }
    perlz_thr_free(thr, h, sizeof(perlz_hash_t));
}

void perlz_val_drop(perlz_thr_t *thr, perlz_val_t *v) {
    if (!v) return;
    if (v->tag == (utility_u32_t)PERLZ_VAL_STR &&
        (v->flags & PERLZ_VFLAG_OWNED) != 0U &&
        v->u.s.data != NULL) {
        perlz_thr_free(thr, (void *)v->u.s.data, v->u.s.len + 1U);
    } else if (v->tag == (utility_u32_t)PERLZ_VAL_ARR && v->u.arr != NULL) {
        pz_arr_destroy(thr, v->u.arr);
    } else if (v->tag == (utility_u32_t)PERLZ_VAL_HASH && v->u.hash != NULL) {
        pz_hash_destroy(thr, v->u.hash);
    } else if (v->tag == (utility_u32_t)PERLZ_VAL_CHAN && v->u.chan != NULL) {
        perlz_chan_release(v->u.chan);
    } else if (v->tag == (utility_u32_t)PERLZ_VAL_CLOSURE && v->u.closure != NULL) {
        pz_closure_destroy(thr, v->u.closure);
    }
    v->tag = (utility_u32_t)PERLZ_VAL_UNDEF;
    v->flags = PERLZ_VFLAG_NONE;
    v->u.i = 0;
}

int perlz_val_clone(perlz_thr_t *thr, const perlz_val_t *src, perlz_val_t *dst) {
    if (!src || !dst) return -1;
    if (src->tag == (utility_u32_t)PERLZ_VAL_STR &&
        (src->flags & PERLZ_VFLAG_OWNED) != 0U) {
        return perlz_val_str_owned(thr, src->u.s.data, src->u.s.len, dst);
    }
    if (src->tag == (utility_u32_t)PERLZ_VAL_ARR && src->u.arr != NULL) {
        const perlz_arr_t *sa = src->u.arr;
        perlz_val_t na;
        utility_u32_t i;
        if (perlz_arr_create(thr, sa->len > 0U ? sa->len : 4U, &na) != 0) return -1;
        for (i = 0U; i < sa->len; i++) {
            perlz_val_t ev;
            if (perlz_val_clone(thr, &sa->items[i], &ev) != 0 ||
                perlz_arr_push(thr, na.u.arr, ev) != 0) {
                perlz_val_drop(thr, &na);
                return -1;
            }
        }
        *dst = na;
        return 0;
    }
    if (src->tag == (utility_u32_t)PERLZ_VAL_HASH && src->u.hash != NULL) {
        const perlz_hash_t *sh = src->u.hash;
        perlz_val_t nh;
        utility_u32_t i;
        if (perlz_hash_create(thr, sh->cap > 0U ? sh->cap : 8U, &nh) != 0) return -1;
        for (i = 0U; i < sh->cap; i++) {
            if (sh->slots[i].state == (utility_u32_t)PZ_HSLOT_USED) {
                perlz_val_t cv;
                if (perlz_val_clone(thr, &sh->slots[i].val, &cv) != 0 ||
                    perlz_hash_set(thr, nh.u.hash, sh->slots[i].key, sh->slots[i].key_len, cv) != 0) {
                    perlz_val_drop(thr, &nh);
                    return -1;
                }
            }
        }
        nh.u.hash->class_id = sh->class_id;
        *dst = nh;
        return 0;
    }
    if (src->tag == (utility_u32_t)PERLZ_VAL_CHAN && src->u.chan != NULL) {
        perlz_chan_retain(src->u.chan);
        *dst = *src;
        return 0;
    }
    if (src->tag == (utility_u32_t)PERLZ_VAL_CLOSURE && src->u.closure != NULL) {
        src->u.closure->refcount++;
        *dst = *src;
        return 0;
    }
    *dst = *src;
    return 0;
}

int perlz_val_is_truthy(const perlz_val_t *v) {
    if (!v) return 0;
    switch ((perlz_val_tag_t)v->tag) {
        case PERLZ_VAL_UNDEF:   return 0;
        case PERLZ_VAL_BOOL:    return (v->u.i != 0) ? 1 : 0;
        case PERLZ_VAL_INT:     return (v->u.i != 0) ? 1 : 0;
        case PERLZ_VAL_UINT:    return (v->u.u64 != 0U) ? 1 : 0;
        case PERLZ_VAL_FLOAT:   return (v->u.f != 0.0) ? 1 : 0;
        case PERLZ_VAL_STR:
            if (v->u.s.len == 0U) return 0;
            if (v->u.s.len == 1U && v->u.s.data[0] == '0') return 0;
            return 1;
        case PERLZ_VAL_ARR:
            return (v->u.arr && v->u.arr->len > 0U) ? 1 : 0;
        case PERLZ_VAL_HASH:
            return (v->u.hash && v->u.hash->used > 0U) ? 1 : 0;
        case PERLZ_VAL_CHAN:
            return (v->u.chan != NULL) ? 1 : 0;
        case PERLZ_VAL_OPAQUE:
            return (v->u.opaque.ptr != NULL) ? 1 : 0;
        case PERLZ_VAL_CLOSURE:
            return (v->u.closure != NULL) ? 1 : 0;
        case PERLZ_VAL_FH:
        case PERLZ_VAL_DIR:
            return 1;
        default: return 0;
    }
}

int perlz_val_to_num(const perlz_val_t *v, int *out_is_float, utility_i64_t *out_i, double *out_f) {
    if (!v || !out_is_float || !out_i || !out_f) return -1;
    switch ((perlz_val_tag_t)v->tag) {
        case PERLZ_VAL_INT:
            *out_is_float = 0; *out_i = v->u.i; *out_f = (double)v->u.i; return 0;
        case PERLZ_VAL_UINT:
            *out_is_float = 0; *out_i = (utility_i64_t)v->u.u64; *out_f = (double)v->u.u64; return 0;
        case PERLZ_VAL_BOOL:
            *out_is_float = 0; *out_i = v->u.i ? 1 : 0; *out_f = (double)(*out_i); return 0;
        case PERLZ_VAL_FLOAT:
            *out_is_float = 1; *out_i = (utility_i64_t)v->u.f; *out_f = v->u.f; return 0;
        case PERLZ_VAL_ARR:
            *out_is_float = 0;
            *out_i = (utility_i64_t)(v->u.arr ? v->u.arr->len : 0U);
            *out_f = (double)(*out_i);
            return 0;
        case PERLZ_VAL_STR: {
            const char *s = v->u.s.data;
            size_t len = v->u.s.len;
            char tmp[64];
            char *endp = NULL;
            size_t i;
            int has_dot = 0;
            if (!s || len == 0U || len >= sizeof(tmp)) return -1;
            memcpy(tmp, s, len);
            tmp[len] = '\0';
            for (i = 0U; i < len; i++) {
                if (tmp[i] == '.' || tmp[i] == 'e' || tmp[i] == 'E') has_dot = 1;
            }
            if (has_dot) {
                double dv = strtod(tmp, &endp);
                if (endp == tmp) return -1;
                while (pz_is_space((unsigned char)*endp)) endp++;
                if (*endp != '\0') return -1;
                *out_is_float = 1; *out_f = dv; *out_i = (utility_i64_t)dv;
                return 0;
            } else {
                long lv = strtol(tmp, &endp, 10);
                if (endp == tmp) return -1;
                while (pz_is_space((unsigned char)*endp)) endp++;
                if (*endp != '\0') return -1;
                *out_is_float = 0; *out_i = (utility_i64_t)lv; *out_f = (double)lv;
                return 0;
            }
        }
        case PERLZ_VAL_HASH:
        case PERLZ_VAL_UNDEF:
        default:
            return -1;
    }
}

int perlz_val_to_str_view(perlz_thr_t *thr, const perlz_val_t *v, char tmp_buf[64], utility_slice_t *out_view) {
    (void)thr;
    if (!v || !tmp_buf || !out_view) return -1;
    switch ((perlz_val_tag_t)v->tag) {
        case PERLZ_VAL_STR:
            *out_view = v->u.s; return 0;
        case PERLZ_VAL_INT:
            sprintf(tmp_buf, "%ld", (long)v->u.i);
            out_view->data = tmp_buf; out_view->len = strlen(tmp_buf); return 0;
        case PERLZ_VAL_UINT:
            sprintf(tmp_buf, "%lu", (unsigned long)v->u.u64);
            out_view->data = tmp_buf; out_view->len = strlen(tmp_buf); return 0;
        case PERLZ_VAL_FLOAT:
            sprintf(tmp_buf, "%.15g", v->u.f);
            out_view->data = tmp_buf; out_view->len = strlen(tmp_buf); return 0;
        case PERLZ_VAL_BOOL:
            out_view->data = v->u.i ? "1" : "";
            out_view->len = v->u.i ? 1U : 0U; return 0;
        case PERLZ_VAL_ARR:
            sprintf(tmp_buf, "%lu", (unsigned long)(v->u.arr ? v->u.arr->len : 0U));
            out_view->data = tmp_buf; out_view->len = strlen(tmp_buf); return 0;
        case PERLZ_VAL_HASH:
            sprintf(tmp_buf, "%lu", (unsigned long)(v->u.hash ? v->u.hash->used : 0U));
            out_view->data = tmp_buf; out_view->len = strlen(tmp_buf); return 0;
        case PERLZ_VAL_OPAQUE:
            sprintf(tmp_buf, "OPAQUE(0x%lx)", (unsigned long)v->u.opaque.type_tag);
            out_view->data = tmp_buf; out_view->len = strlen(tmp_buf); return 0;
        case PERLZ_VAL_CLOSURE:
            out_view->data = "CODE"; out_view->len = 4U; return 0;
        case PERLZ_VAL_UNDEF:
        default:
            out_view->data = ""; out_view->len = 0U; return 0;
    }
}

int perlz_val_str_cat(perlz_thr_t *thr, const perlz_val_t *a, const perlz_val_t *b, perlz_val_t *out) {
    char ta[64], tb[64];
    utility_slice_t sa, sb;
    size_t total;
    char *buf;

    if (perlz_val_to_str_view(thr, a, ta, &sa) != 0 ||
        perlz_val_to_str_view(thr, b, tb, &sb) != 0) return -1;
    if (sa.len > (size_t)thr->cfg.max_thr_mem || sb.len > (size_t)thr->cfg.max_thr_mem - sa.len) {
        thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
        return -1;
    }
    total = sa.len + sb.len;
    buf = (char *)perlz_thr_alloc(thr, total + 1U);
    if (!buf) return -1;
    if (sa.len > 0U) memcpy(buf, sa.data, sa.len);
    if (sb.len > 0U) memcpy(buf + sa.len, sb.data, sb.len);
    buf[total] = '\0';

    out->tag = (utility_u32_t)PERLZ_VAL_STR;
    out->flags = PERLZ_VFLAG_OWNED;
    out->u.s.data = buf;
    out->u.s.len = total;
    return 0;
}

/* ============================================================================
 * Value-Owned Dynamic Array (@arr) — Sparse-Index Bomb Protected
 * ========================================================================== */

static int pz_arr_ensure_cap(perlz_thr_t *thr, perlz_arr_t *arr, utility_u32_t need) {
    utility_u32_t ncap;
    size_t new_bytes;
    perlz_val_t *ni;

    if (need <= arr->cap) return 0;
    ncap = (arr->cap == 0U) ? 8U : arr->cap;
    while (ncap < need) {
        if (ncap > 0x3FFFFFFFU) {
            thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
            return -1;
        }
        ncap *= 2U;
    }
    if ((size_t)ncap > ((size_t)thr->cfg.max_thr_mem) / sizeof(perlz_val_t)) {
        thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
        return -1;
    }
    new_bytes = (size_t)ncap * sizeof(perlz_val_t);
    ni = (perlz_val_t *)perlz_thr_alloc(thr, new_bytes);
    if (!ni) return -1;
    if (arr->items) {
        if (arr->len > 0U) {
            memcpy(ni, arr->items, (size_t)arr->len * sizeof(perlz_val_t));
        }
        perlz_thr_free(thr, arr->items, (size_t)arr->cap * sizeof(perlz_val_t));
    }
    arr->items = ni;
    arr->cap = ncap;
    return 0;
}

int perlz_arr_create(perlz_thr_t *thr, utility_u32_t init_cap, perlz_val_t *out) {
    perlz_arr_t *a = (perlz_arr_t *)perlz_thr_alloc(thr, sizeof(perlz_arr_t));
    if (!a) return -1;
    a->items = NULL;
    a->len = 0U;
    a->cap = 0U;
    if (init_cap > 0U && pz_arr_ensure_cap(thr, a, init_cap) != 0) {
        perlz_thr_free(thr, a, sizeof(perlz_arr_t));
        return -1;
    }
    out->tag = (utility_u32_t)PERLZ_VAL_ARR;
    out->flags = PERLZ_VFLAG_OWNED;
    out->u.arr = a;
    return 0;
}

int perlz_arr_push(perlz_thr_t *thr, perlz_arr_t *arr, perlz_val_t val) {
    if (!arr) { perlz_val_drop(thr, &val); return -1; }
    if (pz_arr_ensure_cap(thr, arr, arr->len + 1U) != 0) {
        perlz_val_drop(thr, &val);
        return -1;
    }
    arr->items[arr->len++] = val;
    return 0;
}

int perlz_arr_pop(perlz_thr_t *thr, perlz_arr_t *arr, perlz_val_t *out) {
    (void)thr;
    if (!arr || arr->len == 0U) {
        *out = perlz_val_undef();
        return 0;
    }
    *out = arr->items[--arr->len];
    return 0;
}

int perlz_arr_shift(perlz_thr_t *thr, perlz_arr_t *arr, perlz_val_t *out) {
    (void)thr;
    if (!arr || arr->len == 0U) {
        *out = perlz_val_undef();
        return 0;
    }
    *out = arr->items[0];
    if (arr->len > 1U) {
        memmove(&arr->items[0], &arr->items[1], (size_t)(arr->len - 1U) * sizeof(perlz_val_t));
    }
    arr->len--;
    return 0;
}

int perlz_arr_unshift(perlz_thr_t *thr, perlz_arr_t *arr, perlz_val_t val) {
    if (!arr) { perlz_val_drop(thr, &val); return -1; }
    if (pz_arr_ensure_cap(thr, arr, arr->len + 1U) != 0) {
        perlz_val_drop(thr, &val);
        return -1;
    }
    if (arr->len > 0U) {
        memmove(&arr->items[1], &arr->items[0], (size_t)arr->len * sizeof(perlz_val_t));
    }
    arr->items[0] = val;
    arr->len++;
    return 0;
}

int perlz_arr_set(perlz_thr_t *thr, perlz_arr_t *arr, utility_i64_t idx, perlz_val_t val) {
    utility_u32_t uidx;
    if (!arr || idx < 0) {
        perlz_val_drop(thr, &val);
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        return -1;
    }
    if ((utility_u64_t)idx >= (utility_u64_t)0x3FFFFFFFU) {
        perlz_val_drop(thr, &val);
        thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
        return -1;
    }
    uidx = (utility_u32_t)idx;
    if (uidx >= arr->len) {
        utility_u32_t k;
        if (pz_arr_ensure_cap(thr, arr, uidx + 1U) != 0) {
            perlz_val_drop(thr, &val);
            return -1;
        }
        for (k = arr->len; k < uidx; k++) {
            arr->items[k] = perlz_val_undef();
        }
        arr->items[uidx] = val;
        arr->len = uidx + 1U;
    } else {
        perlz_val_drop(thr, &arr->items[uidx]);
        arr->items[uidx] = val;
    }
    return 0;
}

int perlz_arr_get(perlz_thr_t *thr, const perlz_arr_t *arr, utility_i64_t idx, perlz_val_t *out) {
    if (arr && idx < 0) {
        idx += (utility_i64_t)arr->len;
    }
    if (!arr || idx < 0 || (utility_u64_t)idx >= (utility_u64_t)arr->len) {
        *out = perlz_val_undef();
        return 0;
    }
    return perlz_val_clone(thr, &arr->items[(utility_u32_t)idx], out);
}

static int pz_val_cmp_lex(const void *pa, const void *pb) {
    const perlz_val_t *a = (const perlz_val_t *)pa;
    const perlz_val_t *b = (const perlz_val_t *)pb;
    char ta[64], tb[64];
    utility_slice_t sa, sb;
    size_t mlen;
    int c;
    sa.data = "";
    sa.len = 0U;
    sb.data = "";
    sb.len = 0U;
    (void)perlz_val_to_str_view(NULL, a, ta, &sa);
    (void)perlz_val_to_str_view(NULL, b, tb, &sb);
    mlen = (sa.len < sb.len) ? sa.len : sb.len;
    c = (mlen > 0U) ? memcmp(sa.data, sb.data, mlen) : 0;
    if (c != 0) return c;
    if (sa.len < sb.len) return -1;
    if (sa.len > sb.len) return 1;
    return 0;
}

int perlz_arr_sort_lex(perlz_thr_t *thr, perlz_arr_t *arr) {
    (void)thr;
    if (!arr || arr->len <= 1U) return 0;
    qsort(arr->items, (size_t)arr->len, sizeof(perlz_val_t), pz_val_cmp_lex);
    return 0;
}

/* ============================================================================
 * Open-Addressed Hash (%hash) — TOMBSTONE Slots & >70% Compaction/Rehash
 * ========================================================================== */

static int pz_hash_rehash(perlz_thr_t *thr, perlz_hash_t *h, utility_u32_t new_cap) {
    size_t nbytes;
    perlz_hslot_t *ns;
    utility_u32_t i;

    if (new_cap < 8U) new_cap = 8U;
    if ((size_t)new_cap > ((size_t)thr->cfg.max_thr_mem) / sizeof(perlz_hslot_t)) {
        thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
        return -1;
    }
    nbytes = (size_t)new_cap * sizeof(perlz_hslot_t);
    ns = (perlz_hslot_t *)perlz_thr_alloc(thr, nbytes);
    if (!ns) return -1;
    memset(ns, 0, nbytes);

    if (h->slots) {
        for (i = 0U; i < h->cap; i++) {
            if (h->slots[i].state == (utility_u32_t)PZ_HSLOT_USED) {
                utility_u32_t mask = new_cap - 1U;
                utility_u32_t pos = h->slots[i].hash & mask;
                while (ns[pos].state == (utility_u32_t)PZ_HSLOT_USED) {
                    pos = (pos + 1U) & mask;
                }
                ns[pos] = h->slots[i];
            }
        }
        perlz_thr_free(thr, h->slots, (size_t)h->cap * sizeof(perlz_hslot_t));
    }
    h->slots = ns;
    h->cap = new_cap;
    h->tombstones = 0U;
    return 0;
}

int perlz_hash_create(perlz_thr_t *thr, utility_u32_t init_cap, perlz_val_t *out) {
    perlz_hash_t *h = (perlz_hash_t *)perlz_thr_alloc(thr, sizeof(perlz_hash_t));
    utility_u32_t cap = 8U;
    if (!h) return -1;
    memset(h, 0, sizeof(*h));
    while (cap < init_cap && cap < 0x10000000U) cap *= 2U;
    if (pz_hash_rehash(thr, h, cap) != 0) {
        perlz_thr_free(thr, h, sizeof(perlz_hash_t));
        return -1;
    }
    out->tag = (utility_u32_t)PERLZ_VAL_HASH;
    out->flags = PERLZ_VFLAG_OWNED;
    out->u.hash = h;
    return 0;
}

int perlz_hash_set(perlz_thr_t *thr, perlz_hash_t *h, const char *k, size_t klen, perlz_val_t val) {
    utility_u32_t hv, mask, pos, first_tomb;
    int has_tomb = 0;

    if (!h || !k) { perlz_val_drop(thr, &val); return -1; }
    /* Rehash / compact whenever (used + tombstones) > 70% of capacity */
    if ((h->used + h->tombstones + 1U) * 10U >= h->cap * 7U) {
        utility_u32_t ncap = (h->used * 10U >= h->cap * 5U) ? (h->cap * 2U) : h->cap;
        if (pz_hash_rehash(thr, h, ncap) != 0) {
            perlz_val_drop(thr, &val);
            return -1;
        }
    }

    hv = pz_fnv1a_32(k, klen);
    mask = h->cap - 1U;
    pos = hv & mask;
    first_tomb = 0U;

    for (;;) {
        perlz_hslot_t *sl = &h->slots[pos];
        if (sl->state == (utility_u32_t)PZ_HSLOT_EMPTY) {
            perlz_hslot_t *dst = has_tomb ? &h->slots[first_tomb] : sl;
            char *kcopy = (char *)perlz_thr_alloc(thr, klen + 1U);
            if (!kcopy) { perlz_val_drop(thr, &val); return -1; }
            if (klen > 0U) memcpy(kcopy, k, klen);
            kcopy[klen] = '\0';
            if (has_tomb && h->tombstones > 0U) h->tombstones--;
            dst->state = (utility_u32_t)PZ_HSLOT_USED;
            dst->hash = hv;
            dst->key = kcopy;
            dst->key_len = klen;
            dst->val = val;
            h->used++;
            return 0;
        }
        if (sl->state == (utility_u32_t)PZ_HSLOT_TOMBSTONE) {
            if (!has_tomb) { has_tomb = 1; first_tomb = pos; }
        } else if (sl->hash == hv && sl->key_len == klen &&
                   (klen == 0U || memcmp(sl->key, k, klen) == 0)) {
            perlz_val_drop(thr, &sl->val);
            sl->val = val;
            return 0;
        }
        pos = (pos + 1U) & mask;
    }
}

static perlz_hslot_t *pz_hash_find_slot(const perlz_hash_t *h, const char *k, size_t klen) {
    utility_u32_t hv, mask, pos, probes = 0U;
    if (!h || !h->slots || h->cap == 0U || !k) return NULL;
    hv = pz_fnv1a_32(k, klen);
    mask = h->cap - 1U;
    pos = hv & mask;
    while (probes < h->cap) {
        perlz_hslot_t *sl = &h->slots[pos];
        if (sl->state == (utility_u32_t)PZ_HSLOT_EMPTY) return NULL;
        if (sl->state == (utility_u32_t)PZ_HSLOT_USED &&
            sl->hash == hv && sl->key_len == klen &&
            (klen == 0U || memcmp(sl->key, k, klen) == 0)) {
            return sl;
        }
        pos = (pos + 1U) & mask;
        probes++;
    }
    return NULL;
}

int perlz_hash_get(perlz_thr_t *thr, const perlz_hash_t *h, const char *k, size_t klen, perlz_val_t *out) {
    perlz_hslot_t *sl = pz_hash_find_slot(h, k, klen);
    if (!sl) {
        *out = perlz_val_undef();
        return 0;
    }
    return perlz_val_clone(thr, &sl->val, out);
}

int perlz_hash_exists(const perlz_hash_t *h, const char *k, size_t klen) {
    return (pz_hash_find_slot(h, k, klen) != NULL) ? 1 : 0;
}

int perlz_hash_delete(perlz_thr_t *thr, perlz_hash_t *h, const char *k, size_t klen, perlz_val_t *out_old) {
    perlz_hslot_t *sl = pz_hash_find_slot(h, k, klen);
    if (!sl) {
        if (out_old) *out_old = perlz_val_undef();
        return 0;
    }
    perlz_thr_free(thr, sl->key, sl->key_len + 1U);
    sl->key = NULL;
    sl->key_len = 0U;
    if (out_old) {
        *out_old = sl->val;
    } else {
        perlz_val_drop(thr, &sl->val);
    }
    sl->val = perlz_val_undef();
    sl->state = (utility_u32_t)PZ_HSLOT_TOMBSTONE;
    h->used--;
    h->tombstones++;
    return 0;
}

int perlz_hash_keys(perlz_thr_t *thr, const perlz_hash_t *h, perlz_val_t *out_arr) {
    utility_u32_t i;
    if (perlz_arr_create(thr, h ? (h->used > 0U ? h->used : 4U) : 4U, out_arr) != 0) return -1;
    if (!h || !h->slots) return 0;
    for (i = 0U; i < h->cap; i++) {
        if (h->slots[i].state == (utility_u32_t)PZ_HSLOT_USED) {
            perlz_val_t kv;
            if (perlz_val_str_owned(thr, h->slots[i].key, h->slots[i].key_len, &kv) != 0 ||
                perlz_arr_push(thr, out_arr->u.arr, kv) != 0) {
                perlz_val_drop(thr, out_arr);
                return -1;
            }
        }
    }
    return 0;
}

int perlz_hash_values(perlz_thr_t *thr, const perlz_hash_t *h, perlz_val_t *out_arr) {
    utility_u32_t i;
    if (perlz_arr_create(thr, h ? (h->used > 0U ? h->used : 4U) : 4U, out_arr) != 0) return -1;
    if (!h || !h->slots) return 0;
    for (i = 0U; i < h->cap; i++) {
        if (h->slots[i].state == (utility_u32_t)PZ_HSLOT_USED) {
            perlz_val_t vv;
            if (perlz_val_clone(thr, &h->slots[i].val, &vv) != 0 ||
                perlz_arr_push(thr, out_arr->u.arr, vv) != 0) {
                perlz_val_drop(thr, out_arr);
                return -1;
            }
        }
    }
    return 0;
}

/* ============================================================================
 * $0..$15 Regex Subject Pinning (ASan-Safe After Variable Overwrite!)
 * ========================================================================== */

void perlz_re_clear_captures(perlz_thr_t *thr) {
    if (!thr) return;
    if (thr->re_subject) {
        perlz_thr_free(thr, thr->re_subject, thr->re_subject_len + 1U);
        thr->re_subject = NULL;
        thr->re_subject_len = 0U;
    }
    thr->re_cap_count = 0U;
    memset(thr->re_cap_present, 0, sizeof(thr->re_cap_present));
}

int perlz_re_pin_match(perlz_thr_t *thr, const char *subj, size_t subj_len, const utility_regex_match_t *m) {
    char *pin;
    size_t i;

    if (!thr || !m) return -1;
    perlz_re_clear_captures(thr);

    pin = (char *)perlz_thr_alloc(thr, subj_len + 1U);
    if (!pin) return -1;
    if (subj_len > 0U && subj) memcpy(pin, subj, subj_len);
    pin[subj_len] = '\0';

    thr->re_subject = pin;
    thr->re_subject_len = subj_len;
    thr->re_cap_count = m->group_count;

    for (i = 0U; i < m->group_count && i < UTILITY_REGEX_MAX_GROUPS; i++) {
        thr->re_cap_present[i] = m->present[i];
        if (m->present[i] && m->groups[i].data >= subj &&
            (size_t)(m->groups[i].data - subj) <= subj_len) {
            thr->re_cap_off[i] = (size_t)(m->groups[i].data - subj);
            thr->re_cap_len[i] = m->groups[i].len;
        } else {
            thr->re_cap_off[i] = 0U;
            thr->re_cap_len[i] = 0U;
        }
    }
    return 0;
}

/* --- Output String Buffer --- */
void perlz_strbuf_init(perlz_strbuf_t *b) {
    b->data = NULL; b->len = 0U; b->cap = 0U;
}

void perlz_strbuf_free(perlz_strbuf_t *b) {
    if (b && b->data) free(b->data);
    if (b) { b->data = NULL; b->len = 0U; b->cap = 0U; }
}

int perlz_strbuf_append(perlz_strbuf_t *b, const char *s, size_t len, size_t hard_cap) {
    size_t need, ncap;
    char *nb;
    if (!b || (!s && len > 0U)) return -1;
    if (len > hard_cap || b->len > hard_cap - len) return -1;
    need = b->len + len + 1U;
    if (need > b->cap) {
        ncap = (b->cap == 0U) ? 128U : b->cap;
        while (ncap < need) {
            if (ncap > (hard_cap + 1U) / 2U) { ncap = hard_cap + 1U; break; }
            ncap *= 2U;
        }
        if (ncap < need) return -1;
        nb = (char *)realloc(b->data, ncap);
        if (!nb) return -1;
        b->data = nb;
        b->cap = ncap;
    }
    if (len > 0U) { memcpy(b->data + b->len, s, len); b->len += len; }
    b->data[b->len] = '\0';
    return 0;
}
