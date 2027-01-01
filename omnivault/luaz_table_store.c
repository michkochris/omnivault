/******************************************************************************
- Filename:    luaz_table_store.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: State-Owned Array + Open-Addressed Hash Table & Metatable Store
               for Clean-Room `luaz` Micro-Lua VM.
               Pure ANSI C89, zero <ctype.h>, zero external libs, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "luaz_table_store.h"
#include "luaz_value_core.h"
#include <stdlib.h>
#include <string.h>

static utility_u32_t lz_val_hash(const luaz_val_t *v) {
    switch (v->type) {
        case LUAZ_TBOOL:   return v->u.b ? 1315423911UL : 2654435761UL;
        case LUAZ_TINT: {
            utility_u64_t x = (utility_u64_t)v->u.i;
            return (utility_u32_t)(x ^ (x >> 32)) * 2654435761UL;
        }
        case LUAZ_TFLOAT: {
            double f = v->u.f;
            utility_i64_t iv = (utility_i64_t)f;
            if ((double)iv == f) {
                utility_u64_t x = (utility_u64_t)iv;
                return (utility_u32_t)(x ^ (x >> 32)) * 2654435761UL;
            }
            {
                unsigned char b[sizeof(double)];
                memcpy(b, &f, sizeof(double));
                return luaz_hash_bytes((const char *)b, sizeof(double));
            }
        }
        case LUAZ_TSTRING: return v->u.str ? v->u.str->hash : 0UL;
        case LUAZ_TTABLE:  return (utility_u32_t)(((size_t)v->u.tbl) >> 3) * 2654435761UL;
        case LUAZ_TFUNC:   return (utility_u32_t)(((size_t)v->u.cl) >> 3) * 2654435761UL;
        case LUAZ_TCFUNC:  return 0x5A5A5A5AUL;
        case LUAZ_TOPAQUE: return (utility_u32_t)(v->u.opq.tag ^ ((size_t)v->u.opq.ptr));
        default:           return 0UL;
    }
}

luaz_table_t *luaz_tbl_new(luaz_state_t *L) {
    luaz_table_t *t;
    if (!L) return NULL;
    t = (luaz_table_t *)calloc(1U, sizeof(luaz_table_t));
    if (!t) return NULL;
    luaz_obj_link(L, &t->hdr, LUAZ_OBJ_TABLE);
    return t;
}

static int lz_key_to_arr_idx(const luaz_val_t *key, size_t *out_idx) {
    utility_i64_t iv = 0;
    if (key->type == LUAZ_TINT) {
        iv = key->u.i;
    } else if (key->type == LUAZ_TFLOAT) {
        iv = (utility_i64_t)key->u.f;
        if ((double)iv != key->u.f) return 0;
    } else {
        return 0;
    }
    if (iv >= 1 && iv <= 65536) {
        *out_idx = (size_t)(iv - 1);
        return 1;
    }
    return 0;
}

static luaz_status_t lz_tbl_rehash(luaz_table_t *t, size_t new_cap) {
    luaz_kv_t *ne;
    size_t i;
    ne = (luaz_kv_t *)calloc(new_cap, sizeof(luaz_kv_t));
    if (!ne) return LUAZ_ERR_OOM;
    if (t->entries) {
        for (i = 0U; i < t->hash_cap; i++) {
            if (t->entries[i].used == 1 && t->entries[i].val.type != LUAZ_TNIL) {
                size_t mask = new_cap - 1U;
                size_t pos = (size_t)lz_val_hash(&t->entries[i].key) & mask;
                while (ne[pos].used == 1) {
                    pos = (pos + 1U) & mask;
                }
                ne[pos] = t->entries[i];
                ne[pos].used = 1;
            }
        }
        free(t->entries);
    }
    t->entries = ne;
    t->hash_cap = new_cap;
    return LUAZ_OK;
}

luaz_val_t luaz_tbl_rawget(const luaz_table_t *t, const luaz_val_t *key) {
    size_t aidx;
    if (!t || !key || key->type == LUAZ_TNIL) return luaz_val_nil();
    if (lz_key_to_arr_idx(key, &aidx)) {
        if (aidx < t->arr_cap) {
            return t->arr[aidx];
        }
    }
    if (t->hash_cap > 0U && t->entries) {
        size_t mask = t->hash_cap - 1U;
        size_t pos = (size_t)lz_val_hash(key) & mask;
        size_t probes = 0U;
        while (probes < t->hash_cap) {
            const luaz_kv_t *e = &t->entries[pos];
            if (e->used == 0) break;
            if (e->used == 1 && luaz_val_rawequal(&e->key, key)) {
                return e->val;
            }
            pos = (pos + 1U) & mask;
            probes++;
        }
    }
    return luaz_val_nil();
}

luaz_status_t luaz_tbl_rawset(luaz_table_t *t, const luaz_val_t *key, const luaz_val_t *val) {
    size_t aidx;
    luaz_val_t v;
    if (!t || !key) return LUAZ_ERR_INVALID;
    if (key->type == LUAZ_TNIL) return LUAZ_ERR_RUNTIME;
    v = val ? *val : luaz_val_nil();

    if (lz_key_to_arr_idx(key, &aidx)) {
        if (aidx < t->arr_cap) {
            t->arr[aidx] = v;
            return LUAZ_OK;
        }
        if (v.type != LUAZ_TNIL && (aidx < 16U || aidx <= t->arr_cap * 2U)) {
            size_t ncap = t->arr_cap ? t->arr_cap : 8U;
            luaz_val_t *narr;
            size_t i;
            while (ncap <= aidx) ncap *= 2U;
            narr = (luaz_val_t *)realloc(t->arr, ncap * sizeof(luaz_val_t));
            if (!narr) return LUAZ_ERR_OOM;
            for (i = t->arr_cap; i < ncap; i++) narr[i] = luaz_val_nil();
            t->arr = narr;
            t->arr_cap = ncap;
            t->arr[aidx] = v;
            return LUAZ_OK;
        }
    }

    if (t->hash_cap == 0U || (t->hash_count + 1U) * 10U >= t->hash_cap * 7U) {
        size_t ncap = t->hash_cap ? (t->hash_cap * 2U) : 8U;
        luaz_status_t st = lz_tbl_rehash(t, ncap);
        if (st != LUAZ_OK) return st;
    }

    {
        size_t mask = t->hash_cap - 1U;
        size_t pos = (size_t)lz_val_hash(key) & mask;
        size_t first_tomb = t->hash_cap;
        size_t probes = 0U;
        while (probes < t->hash_cap) {
            luaz_kv_t *e = &t->entries[pos];
            if (e->used == 0) {
                size_t dst = (first_tomb < t->hash_cap) ? first_tomb : pos;
                if (v.type != LUAZ_TNIL) {
                    t->entries[dst].key = *key;
                    t->entries[dst].val = v;
                    t->entries[dst].used = 1;
                    t->hash_count++;
                }
                return LUAZ_OK;
            }
            if (e->used == 2 && first_tomb == t->hash_cap) {
                first_tomb = pos;
            } else if (e->used == 1 && luaz_val_rawequal(&e->key, key)) {
                if (v.type == LUAZ_TNIL) {
                    e->used = 2;
                    e->val = luaz_val_nil();
                    if (t->hash_count > 0U) t->hash_count--;
                } else {
                    e->val = v;
                }
                return LUAZ_OK;
            }
            pos = (pos + 1U) & mask;
            probes++;
        }
        /* Rehash and retry if table full of tombstones */
        {
            luaz_status_t st = lz_tbl_rehash(t, t->hash_cap * 2U);
            if (st != LUAZ_OK) return st;
            return luaz_tbl_rawset(t, key, &v);
        }
    }
}

luaz_val_t luaz_tbl_rawget_cstr(const luaz_table_t *t, const char *key) {
    size_t klen;
    utility_u32_t kh;
    if (!t || !key || t->hash_cap == 0U || !t->entries) return luaz_val_nil();
    klen = strlen(key);
    kh = luaz_hash_bytes(key, klen);
    {
        size_t mask = t->hash_cap - 1U;
        size_t pos = (size_t)kh & mask;
        size_t probes = 0U;
        while (probes < t->hash_cap) {
            const luaz_kv_t *e = &t->entries[pos];
            if (e->used == 0) break;
            if (e->used == 1 && e->key.type == LUAZ_TSTRING && e->key.u.str &&
                e->key.u.str->hash == kh && e->key.u.str->len == klen &&
                (klen == 0U || memcmp(e->key.u.str->data, key, klen) == 0)) {
                return e->val;
            }
            pos = (pos + 1U) & mask;
            probes++;
        }
    }
    return luaz_val_nil();
}

luaz_status_t luaz_tbl_rawset_cstr(luaz_state_t *L, luaz_table_t *t, const char *key, const luaz_val_t *val) {
    luaz_str_t *s;
    luaz_val_t kv;
    if (!L || !t || !key) return LUAZ_ERR_INVALID;
    s = luaz_str_from_cstr(L, key);
    if (!s) return LUAZ_ERR_OOM;
    kv = luaz_val_str(s);
    return luaz_tbl_rawset(t, &kv, val);
}

luaz_val_t luaz_tbl_rawget_i(const luaz_table_t *t, utility_i64_t idx) {
    luaz_val_t kv = luaz_val_int(idx);
    return luaz_tbl_rawget(t, &kv);
}

luaz_status_t luaz_tbl_rawset_i(luaz_table_t *t, utility_i64_t idx, const luaz_val_t *val) {
    luaz_val_t kv = luaz_val_int(idx);
    return luaz_tbl_rawset(t, &kv, val);
}

size_t luaz_tbl_len(const luaz_table_t *t) {
    size_t n = 0U;
    if (!t) return 0U;
    while (n < t->arr_cap && t->arr[n].type != LUAZ_TNIL) {
        n++;
    }
    while (1) {
        luaz_val_t kv = luaz_val_int((utility_i64_t)(n + 1U));
        luaz_val_t v = luaz_tbl_rawget(t, &kv);
        if (v.type == LUAZ_TNIL) break;
        n++;
    }
    return n;
}

int luaz_tbl_next(const luaz_table_t *t, const luaz_val_t *prev_key,
                  luaz_val_t *out_key, luaz_val_t *out_val) {
    size_t i;
    int found_prev = (!prev_key || prev_key->type == LUAZ_TNIL) ? 1 : 0;
    if (!t || !out_key || !out_val) return 0;

    for (i = 0U; i < t->arr_cap; i++) {
        if (t->arr[i].type != LUAZ_TNIL) {
            luaz_val_t k = luaz_val_int((utility_i64_t)(i + 1U));
            if (found_prev) {
                *out_key = k;
                *out_val = t->arr[i];
                return 1;
            }
            if (luaz_val_rawequal(&k, prev_key)) {
                found_prev = 1;
            }
        }
    }
    for (i = 0U; i < t->hash_cap; i++) {
        if (t->entries[i].used == 1 && t->entries[i].val.type != LUAZ_TNIL) {
            if (found_prev) {
                *out_key = t->entries[i].key;
                *out_val = t->entries[i].val;
                return 1;
            }
            if (luaz_val_rawequal(&t->entries[i].key, prev_key)) {
                found_prev = 1;
            }
        }
    }
    return 0;
}

luaz_val_t luaz_tbl_get_mm(const luaz_table_t *t, const char *mm_name) {
    if (!t || !t->metatable || !mm_name) return luaz_val_nil();
    return luaz_tbl_rawget_cstr(t->metatable, mm_name);
}
