/******************************************************************************
- Filename:    luaz_core_libraries.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Clean-Room Standard Libraries for `luaz`:
               - base: print, tostring, tonumber, type, pairs, ipairs, next,
                 pcall, xpcall, error, assert, setmetatable, getmetatable,
                 select, rawget, rawset, rawequal
               - string: len, sub, byte, char, find, rep, reverse, upper, lower,
                 format
               - table: insert, remove, concat, sort
               - math: abs, floor, ceil, sqrt, min, max, sin, cos, fmod, pi, huge
               - bit32: band, bor, bxor, bnot, lshift, rshift, arshift
               Pure ANSI C89, zero <ctype.h>, zero external libs, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "luaz_core_libraries.h"
#include "luaz_value_core.h"
#include "luaz_table_store.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static luaz_val_t lz_arg_val(const luaz_state_t *L, int idx) {
    utility_u32_t base = (L->frame_count > 0U) ? L->frames[L->frame_count - 1U].base : 0U;
    utility_u32_t top = L->top;
    if (idx <= 0 || base + (utility_u32_t)(idx - 1) >= top) return luaz_val_nil();
    return L->stack[base + (utility_u32_t)(idx - 1)];
}

static luaz_str_t *lz_val_tostring_mm(luaz_state_t *L, const luaz_val_t *v) {
    if (v->type == LUAZ_TTABLE && v->u.tbl) {
        luaz_val_t mm = luaz_tbl_get_mm(v->u.tbl, "__tostring");
        if (mm.type == LUAZ_TFUNC || mm.type == LUAZ_TCFUNC) {
            utility_u32_t fn_idx = L->top;
            if (fn_idx + 3U < LUAZ_STACK_MAX) {
                L->stack[fn_idx] = mm;
                L->stack[fn_idx + 1U] = *v;
                L->top = fn_idx + 2U;
                if (luaz_vm_call_value(L, fn_idx, 1U, 1) == LUAZ_OK &&
                    L->stack[fn_idx].type == LUAZ_TSTRING && L->stack[fn_idx].u.str) {
                    luaz_str_t *res = L->stack[fn_idx].u.str;
                    L->top = fn_idx;
                    return res;
                }
                L->top = fn_idx;
            }
        }
    }
    return luaz_val_to_string(L, v);
}

/* ============================================================================
 * Base Library
 * ============================================================================ */
static luaz_status_t lz_bi_print(luaz_state_t *L) {
    int argc = luaz_gettop(L);
    int i;
    for (i = 1; i <= argc; i++) {
        luaz_val_t v = lz_arg_val(L, i);
        luaz_str_t *s = lz_val_tostring_mm(L, &v);
        if (i > 1) luaz_state_write_out(L, "\t", 1U);
        if (s) luaz_state_write_out(L, s->data, s->len);
    }
    luaz_state_write_out(L, "\n", 1U);
    return LUAZ_OK;
}

static luaz_status_t lz_bi_tostring(luaz_state_t *L) {
    luaz_val_t v = lz_arg_val(L, 1);
    luaz_str_t *s = lz_val_tostring_mm(L, &v);
    if (!s) return LUAZ_ERR_OOM;
    return luaz_push_slice(L, utility_slice_from_cstr(s->data));
}

static luaz_status_t lz_bi_tonumber(luaz_state_t *L) {
    luaz_val_t v = lz_arg_val(L, 1);
    double f = 0.0;
    utility_i64_t iv = 0;
    int isi = 0;
    if (luaz_gettop(L) >= 2) {
        utility_i64_t base = 10;
        const char *cs = NULL;
        if (luaz_to_i64(L, 2, &base) != LUAZ_OK || base < 2 || base > 36) {
            return luaz_push_nil(L);
        }
        if (luaz_to_cstr(L, 1, &cs) == LUAZ_OK) {
            char *ep = NULL;
            long val = strtol(cs, &ep, (int)base);
            if (ep > cs) return luaz_push_i64(L, (utility_i64_t)val);
        }
        return luaz_push_nil(L);
    }
    if (!luaz_val_to_number(&v, &f, &iv, &isi)) return luaz_push_nil(L);
    return isi ? luaz_push_i64(L, iv) : luaz_push_f64(L, f);
}

static luaz_status_t lz_bi_type(luaz_state_t *L) {
    luaz_type_t t = luaz_type(L, 1);
    return luaz_push_cstr(L, luaz_type_name(t));
}

static luaz_status_t lz_bi_next(luaz_state_t *L) {
    luaz_val_t tv = lz_arg_val(L, 1);
    luaz_val_t kv = lz_arg_val(L, 2);
    luaz_val_t ok, ov;
    if (tv.type != LUAZ_TTABLE || !tv.u.tbl) {
        luaz_state_set_error(L, "next() expects a table");
        return LUAZ_ERR_TYPE;
    }
    if (!luaz_tbl_next(tv.u.tbl, &kv, &ok, &ov)) {
        return luaz_push_nil(L);
    }
    if (L->top + 2U >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
    L->stack[L->top++] = ok;
    L->stack[L->top++] = ov;
    return LUAZ_OK;
}

static luaz_status_t lz_bi_pairs(luaz_state_t *L) {
    luaz_val_t tv = lz_arg_val(L, 1);
    if (tv.type != LUAZ_TTABLE || !tv.u.tbl) {
        luaz_state_set_error(L, "pairs() expects a table");
        return LUAZ_ERR_TYPE;
    }
    if (L->top + 3U >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
    L->stack[L->top++] = luaz_val_cfunc(lz_bi_next);
    L->stack[L->top++] = tv;
    L->stack[L->top++] = luaz_val_nil();
    return LUAZ_OK;
}

static luaz_status_t lz_bi_ipairs_iter(luaz_state_t *L) {
    luaz_val_t tv = lz_arg_val(L, 1);
    utility_i64_t idx = 0;
    luaz_val_t v;
    if (tv.type != LUAZ_TTABLE || !tv.u.tbl) return LUAZ_ERR_TYPE;
    if (luaz_to_i64(L, 2, &idx) != LUAZ_OK) return LUAZ_ERR_TYPE;
    idx++;
    v = luaz_tbl_rawget_i(tv.u.tbl, idx);
    if (v.type == LUAZ_TNIL) return luaz_push_nil(L);
    if (L->top + 2U >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
    L->stack[L->top++] = luaz_val_int(idx);
    L->stack[L->top++] = v;
    return LUAZ_OK;
}

static luaz_status_t lz_bi_ipairs(luaz_state_t *L) {
    luaz_val_t tv = lz_arg_val(L, 1);
    if (tv.type != LUAZ_TTABLE || !tv.u.tbl) {
        luaz_state_set_error(L, "ipairs() expects a table");
        return LUAZ_ERR_TYPE;
    }
    if (L->top + 3U >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
    L->stack[L->top++] = luaz_val_cfunc(lz_bi_ipairs_iter);
    L->stack[L->top++] = tv;
    L->stack[L->top++] = luaz_val_int(0);
    return LUAZ_OK;
}

static luaz_status_t lz_bi_error(luaz_state_t *L) {
    luaz_val_t v = lz_arg_val(L, 1);
    luaz_str_t *s = luaz_val_to_string(L, &v);
    luaz_state_set_error(L, s ? s->data : "error");
    return LUAZ_ERR_RUNTIME;
}

static luaz_status_t lz_bi_assert(luaz_state_t *L) {
    int argc = luaz_gettop(L);
    luaz_val_t v = lz_arg_val(L, 1);
    if (!luaz_val_truthy(&v)) {
        if (argc >= 2) {
            luaz_val_t mv = lz_arg_val(L, 2);
            luaz_str_t *s = luaz_val_to_string(L, &mv);
            luaz_state_set_error(L, s ? s->data : "assertion failed!");
        } else {
            luaz_state_set_error(L, "assertion failed!");
        }
        return LUAZ_ERR_RUNTIME;
    }
    {
        int i;
        for (i = 1; i <= argc; i++) {
            if (L->top >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
            L->stack[L->top++] = lz_arg_val(L, i);
        }
    }
    return LUAZ_OK;
}

static luaz_status_t lz_bi_pcall(luaz_state_t *L) {
    int argc = luaz_gettop(L);
    utility_u32_t fn_idx;
    utility_u32_t saved_frames;
    luaz_status_t st;
    int i;

    if (argc < 1) {
        luaz_state_set_error(L, "pcall() requires a function argument");
        return LUAZ_ERR_ARITY;
    }
    fn_idx = L->top;
    if (fn_idx + (utility_u32_t)argc + 4U >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
    for (i = 1; i <= argc; i++) {
        L->stack[fn_idx + (utility_u32_t)(i - 1)] = lz_arg_val(L, i);
    }
    L->top = fn_idx + (utility_u32_t)argc;
    saved_frames = L->frame_count;
    L->has_err = 0;
    L->err_msg[0] = '\0';

    st = luaz_vm_call_value(L, fn_idx, (utility_u32_t)(argc - 1), -1);
    if (st != LUAZ_OK) {
        char msg[256];
        strcpy(msg, L->has_err ? L->err_msg : "runtime error");
        L->frame_count = saved_frames;
        L->top = fn_idx;
        L->has_err = 0;
        L->err_msg[0] = '\0';
        (void)luaz_push_bool(L, 0);
        (void)luaz_push_cstr(L, msg);
        return LUAZ_OK;
    }
    {
        utility_u32_t nret = (L->top > fn_idx) ? (L->top - fn_idx) : 0U;
        int k;
        if (fn_idx + nret + 1U >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
        for (k = (int)nret - 1; k >= 0; k--) {
            L->stack[fn_idx + (utility_u32_t)k + 1U] = L->stack[fn_idx + (utility_u32_t)k];
        }
        L->stack[fn_idx] = luaz_val_bool(1);
        L->top = fn_idx + nret + 1U;
    }
    return LUAZ_OK;
}

static luaz_status_t lz_bi_xpcall(luaz_state_t *L) {
    int argc = luaz_gettop(L);
    utility_u32_t fn_idx;
    utility_u32_t saved_frames;
    luaz_val_t msgh;
    luaz_status_t st;
    int i;

    if (argc < 2) {
        luaz_state_set_error(L, "xpcall() requires function and message handler");
        return LUAZ_ERR_ARITY;
    }
    msgh = lz_arg_val(L, 2);
    fn_idx = L->top;
    if (fn_idx + (utility_u32_t)argc + 4U >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
    L->stack[fn_idx] = lz_arg_val(L, 1);
    for (i = 3; i <= argc; i++) {
        L->stack[fn_idx + (utility_u32_t)(i - 2)] = lz_arg_val(L, i);
    }
    L->top = fn_idx + (utility_u32_t)(argc - 1);
    saved_frames = L->frame_count;
    L->has_err = 0;
    L->err_msg[0] = '\0';

    st = luaz_vm_call_value(L, fn_idx, (utility_u32_t)(argc - 2), -1);
    if (st != LUAZ_OK) {
        char msg[256];
        luaz_val_t err_res;
        strcpy(msg, L->has_err ? L->err_msg : "runtime error");
        L->frame_count = saved_frames;
        L->top = fn_idx;
        L->has_err = 0;
        L->err_msg[0] = '\0';
        err_res = luaz_val_str(luaz_str_from_cstr(L, msg));
        if (msgh.type == LUAZ_TFUNC || msgh.type == LUAZ_TCFUNC) {
            L->stack[fn_idx] = msgh;
            L->stack[fn_idx + 1U] = err_res;
            L->top = fn_idx + 2U;
            if (luaz_vm_call_value(L, fn_idx, 1U, 1) == LUAZ_OK) {
                err_res = L->stack[fn_idx];
            }
            L->frame_count = saved_frames;
            L->top = fn_idx;
            L->has_err = 0;
        }
        L->stack[L->top++] = luaz_val_bool(0);
        L->stack[L->top++] = err_res;
        return LUAZ_OK;
    }
    {
        utility_u32_t nret = (L->top > fn_idx) ? (L->top - fn_idx) : 0U;
        int k;
        for (k = (int)nret - 1; k >= 0; k--) {
            L->stack[fn_idx + (utility_u32_t)k + 1U] = L->stack[fn_idx + (utility_u32_t)k];
        }
        L->stack[fn_idx] = luaz_val_bool(1);
        L->top = fn_idx + nret + 1U;
    }
    return LUAZ_OK;
}

static luaz_status_t lz_bi_setmetatable(luaz_state_t *L) {
    luaz_val_t tv = lz_arg_val(L, 1);
    luaz_val_t mt = lz_arg_val(L, 2);
    if (tv.type != LUAZ_TTABLE || !tv.u.tbl) return LUAZ_ERR_TYPE;
    if (mt.type == LUAZ_TNIL) {
        tv.u.tbl->metatable = NULL;
    } else if (mt.type == LUAZ_TTABLE) {
        tv.u.tbl->metatable = mt.u.tbl;
    } else {
        return LUAZ_ERR_TYPE;
    }
    L->stack[L->top++] = tv;
    return LUAZ_OK;
}

static luaz_status_t lz_bi_getmetatable(luaz_state_t *L) {
    luaz_val_t tv = lz_arg_val(L, 1);
    if (tv.type == LUAZ_TTABLE && tv.u.tbl && tv.u.tbl->metatable) {
        L->stack[L->top++] = luaz_val_tbl(tv.u.tbl->metatable);
    } else {
        (void)luaz_push_nil(L);
    }
    return LUAZ_OK;
}

static luaz_status_t lz_bi_select(luaz_state_t *L) {
    int argc = luaz_gettop(L);
    luaz_val_t v1 = lz_arg_val(L, 1);
    if (v1.type == LUAZ_TSTRING && v1.u.str && v1.u.str->len == 1U && v1.u.str->data[0] == '#') {
        return luaz_push_i64(L, (utility_i64_t)(argc > 0 ? argc - 1 : 0));
    }
    {
        utility_i64_t idx = 0;
        int start, i;
        if (luaz_to_i64(L, 1, &idx) != LUAZ_OK) return LUAZ_ERR_TYPE;
        if (idx < 0) idx = (utility_i64_t)(argc) + idx;
        if (idx < 1) idx = 1;
        start = (int)idx + 1;
        for (i = start; i <= argc; i++) {
            if (L->top >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
            L->stack[L->top++] = lz_arg_val(L, i);
        }
    }
    return LUAZ_OK;
}

static luaz_status_t lz_bi_rawget(luaz_state_t *L) {
    luaz_val_t tv = lz_arg_val(L, 1);
    luaz_val_t kv = lz_arg_val(L, 2);
    if (tv.type != LUAZ_TTABLE || !tv.u.tbl) return LUAZ_ERR_TYPE;
    L->stack[L->top++] = luaz_tbl_rawget(tv.u.tbl, &kv);
    return LUAZ_OK;
}

static luaz_status_t lz_bi_rawset(luaz_state_t *L) {
    luaz_val_t tv = lz_arg_val(L, 1);
    luaz_val_t kv = lz_arg_val(L, 2);
    luaz_val_t vv = lz_arg_val(L, 3);
    luaz_status_t st;
    if (tv.type != LUAZ_TTABLE || !tv.u.tbl) return LUAZ_ERR_TYPE;
    st = luaz_tbl_rawset(tv.u.tbl, &kv, &vv);
    if (st != LUAZ_OK) return st;
    L->stack[L->top++] = tv;
    return LUAZ_OK;
}

static luaz_status_t lz_bi_rawequal(luaz_state_t *L) {
    luaz_val_t a = lz_arg_val(L, 1);
    luaz_val_t b = lz_arg_val(L, 2);
    return luaz_push_bool(L, luaz_val_rawequal(&a, &b));
}

/* ============================================================================
 * String Library
 * ============================================================================ */
static luaz_status_t lz_str_len(luaz_state_t *L) {
    utility_slice_t sl;
    if (luaz_to_slice(L, 1, &sl) != LUAZ_OK) return LUAZ_ERR_TYPE;
    return luaz_push_i64(L, (utility_i64_t)sl.len);
}

static luaz_status_t lz_str_sub(luaz_state_t *L) {
    utility_slice_t sl;
    utility_i64_t i = 1, j;
    utility_slice_t out;
    if (luaz_to_slice(L, 1, &sl) != LUAZ_OK) return LUAZ_ERR_TYPE;
    if (luaz_to_i64(L, 2, &i) != LUAZ_OK) return LUAZ_ERR_TYPE;
    j = (utility_i64_t)sl.len;
    if (luaz_gettop(L) >= 3 && luaz_type(L, 3) != LUAZ_TNIL) {
        if (luaz_to_i64(L, 3, &j) != LUAZ_OK) return LUAZ_ERR_TYPE;
    }
    if (i < 0) i = (utility_i64_t)sl.len + i + 1;
    if (j < 0) j = (utility_i64_t)sl.len + j + 1;
    if (i < 1) i = 1;
    if (j > (utility_i64_t)sl.len) j = (utility_i64_t)sl.len;
    if (i > j) {
        out.data = "";
        out.len = 0U;
    } else {
        out.data = sl.data + (size_t)(i - 1);
        out.len = (size_t)(j - i + 1);
    }
    return luaz_push_slice(L, out);
}

static luaz_status_t lz_str_byte(luaz_state_t *L) {
    utility_slice_t sl;
    utility_i64_t i = 1, j;
    utility_i64_t k;
    if (luaz_to_slice(L, 1, &sl) != LUAZ_OK) return LUAZ_ERR_TYPE;
    if (luaz_gettop(L) >= 2 && luaz_type(L, 2) != LUAZ_TNIL) {
        if (luaz_to_i64(L, 2, &i) != LUAZ_OK) return LUAZ_ERR_TYPE;
    }
    j = i;
    if (luaz_gettop(L) >= 3 && luaz_type(L, 3) != LUAZ_TNIL) {
        if (luaz_to_i64(L, 3, &j) != LUAZ_OK) return LUAZ_ERR_TYPE;
    }
    if (i < 0) i = (utility_i64_t)sl.len + i + 1;
    if (j < 0) j = (utility_i64_t)sl.len + j + 1;
    if (i < 1) i = 1;
    if (j > (utility_i64_t)sl.len) j = (utility_i64_t)sl.len;
    for (k = i; k <= j; k++) {
        luaz_status_t st = luaz_push_i64(L, (utility_i64_t)(unsigned char)sl.data[k - 1]);
        if (st != LUAZ_OK) return st;
    }
    return LUAZ_OK;
}

static luaz_status_t lz_str_char(luaz_state_t *L) {
    int argc = luaz_gettop(L);
    char *buf;
    int i;
    utility_slice_t sl;
    luaz_status_t st;
    buf = (char *)malloc((size_t)(argc > 0 ? argc : 1));
    if (!buf) return LUAZ_ERR_OOM;
    for (i = 1; i <= argc; i++) {
        utility_i64_t v = 0;
        if (luaz_to_i64(L, i, &v) != LUAZ_OK) { free(buf); return LUAZ_ERR_TYPE; }
        buf[i - 1] = (char)(unsigned char)(v & 0xFF);
    }
    sl.data = buf;
    sl.len = (size_t)argc;
    st = luaz_push_slice(L, sl);
    free(buf);
    return st;
}

static luaz_status_t lz_str_find(luaz_state_t *L) {
    utility_slice_t hay, needle;
    utility_i64_t init = 1;
    size_t start, pos;
    if (luaz_to_slice(L, 1, &hay) != LUAZ_OK) return LUAZ_ERR_TYPE;
    if (luaz_to_slice(L, 2, &needle) != LUAZ_OK) return LUAZ_ERR_TYPE;
    if (luaz_gettop(L) >= 3 && luaz_type(L, 3) != LUAZ_TNIL) {
        if (luaz_to_i64(L, 3, &init) != LUAZ_OK) return LUAZ_ERR_TYPE;
    }
    if (init < 0) init = (utility_i64_t)hay.len + init + 1;
    if (init < 1) init = 1;
    start = (size_t)(init - 1);
    if (needle.len == 0U && start <= hay.len) {
        (void)luaz_push_i64(L, (utility_i64_t)(start + 1U));
        (void)luaz_push_i64(L, (utility_i64_t)start);
        return LUAZ_OK;
    }
    for (pos = start; pos + needle.len <= hay.len; pos++) {
        if (memcmp(hay.data + pos, needle.data, needle.len) == 0) {
            (void)luaz_push_i64(L, (utility_i64_t)(pos + 1U));
            (void)luaz_push_i64(L, (utility_i64_t)(pos + needle.len));
            return LUAZ_OK;
        }
    }
    return luaz_push_nil(L);
}

static luaz_status_t lz_str_rep(luaz_state_t *L) {
    utility_slice_t sl;
    utility_i64_t n = 0;
    size_t total, i;
    char *buf;
    utility_slice_t out;
    luaz_status_t st;
    if (luaz_to_slice(L, 1, &sl) != LUAZ_OK) return LUAZ_ERR_TYPE;
    if (luaz_to_i64(L, 2, &n) != LUAZ_OK) return LUAZ_ERR_TYPE;
    if (n <= 0 || sl.len == 0U) {
        out.data = "";
        out.len = 0U;
        return luaz_push_slice(L, out);
    }
    if ((size_t)n > (1024U * 1024U) / sl.len) return LUAZ_ERR_OOM;
    total = (size_t)n * sl.len;
    buf = (char *)malloc(total);
    if (!buf) return LUAZ_ERR_OOM;
    for (i = 0U; i < (size_t)n; i++) {
        memcpy(buf + i * sl.len, sl.data, sl.len);
    }
    out.data = buf;
    out.len = total;
    st = luaz_push_slice(L, out);
    free(buf);
    return st;
}

static luaz_status_t lz_str_upper_lower(luaz_state_t *L, int to_upper) {
    utility_slice_t sl;
    char *buf;
    size_t i;
    utility_slice_t out;
    luaz_status_t st;
    if (luaz_to_slice(L, 1, &sl) != LUAZ_OK) return LUAZ_ERR_TYPE;
    buf = (char *)malloc(sl.len > 0U ? sl.len : 1U);
    if (!buf) return LUAZ_ERR_OOM;
    for (i = 0U; i < sl.len; i++) {
        unsigned char c = (unsigned char)sl.data[i];
        if (to_upper && c >= 'a' && c <= 'z') c = (unsigned char)(c - 'a' + 'A');
        else if (!to_upper && c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
        buf[i] = (char)c;
    }
    out.data = buf;
    out.len = sl.len;
    st = luaz_push_slice(L, out);
    free(buf);
    return st;
}

static luaz_status_t lz_str_upper(luaz_state_t *L) { return lz_str_upper_lower(L, 1); }
static luaz_status_t lz_str_lower(luaz_state_t *L) { return lz_str_upper_lower(L, 0); }

static luaz_status_t lz_str_reverse(luaz_state_t *L) {
    utility_slice_t sl;
    char *buf;
    size_t i;
    utility_slice_t out;
    luaz_status_t st;
    if (luaz_to_slice(L, 1, &sl) != LUAZ_OK) return LUAZ_ERR_TYPE;
    buf = (char *)malloc(sl.len > 0U ? sl.len : 1U);
    if (!buf) return LUAZ_ERR_OOM;
    for (i = 0U; i < sl.len; i++) buf[i] = sl.data[sl.len - 1U - i];
    out.data = buf;
    out.len = sl.len;
    st = luaz_push_slice(L, out);
    free(buf);
    return st;
}

static luaz_status_t lz_str_format(luaz_state_t *L) {
    utility_slice_t fmt;
    char out[2048];
    size_t olen = 0U;
    size_t i = 0U;
    int arg_i = 2;
    utility_slice_t res;

    if (luaz_to_slice(L, 1, &fmt) != LUAZ_OK) return LUAZ_ERR_TYPE;
    while (i < fmt.len && olen + 1U < sizeof(out)) {
        if (fmt.data[i] != '%') {
            out[olen++] = fmt.data[i++];
            continue;
        }
        i++;
        if (i >= fmt.len) break;
        if (fmt.data[i] == '%') {
            out[olen++] = '%';
            i++;
            continue;
        }
        {
            char spec[32];
            size_t slen = 0U;
            char conv;
            char tmp[256];
            spec[slen++] = '%';
            while (i < fmt.len && slen + 4U < sizeof(spec)) {
                char c = fmt.data[i];
                if (c == '-' || c == '+' || c == ' ' || c == '#' || c == '0' || c == '.' ||
                    (c >= '0' && c <= '9')) {
                    spec[slen++] = c;
                    i++;
                } else {
                    break;
                }
            }
            if (i >= fmt.len) break;
            conv = fmt.data[i++];
            tmp[0] = '\0';
            if (conv == 'd' || conv == 'i') {
                utility_i64_t iv = 0;
                (void)luaz_to_i64(L, arg_i++, &iv);
                spec[slen++] = 'l'; spec[slen++] = 'd'; spec[slen] = '\0';
                sprintf(tmp, spec, (long)iv);
            } else if (conv == 'u' || conv == 'x' || conv == 'X' || conv == 'o') {
                utility_i64_t iv = 0;
                (void)luaz_to_i64(L, arg_i++, &iv);
                spec[slen++] = 'l'; spec[slen++] = conv; spec[slen] = '\0';
                sprintf(tmp, spec, (unsigned long)iv);
            } else if (conv == 'f' || conv == 'g' || conv == 'e') {
                double fv = 0.0;
                (void)luaz_to_f64(L, arg_i++, &fv);
                spec[slen++] = conv; spec[slen] = '\0';
                sprintf(tmp, spec, fv);
            } else if (conv == 's') {
                luaz_val_t v = lz_arg_val(L, arg_i++);
                luaz_str_t *s = luaz_val_to_string(L, &v);
                size_t l = s ? s->len : 0U;
                size_t avail = sizeof(out) - 1U - olen;
                if (l > avail) l = avail;
                if (l > 0U) memcpy(out + olen, s->data, l);
                olen += l;
                continue;
            } else if (conv == 'c') {
                utility_i64_t iv = 0;
                (void)luaz_to_i64(L, arg_i++, &iv);
                out[olen++] = (char)(unsigned char)(iv & 0xFF);
                continue;
            }
            {
                size_t tl = strlen(tmp);
                size_t avail = sizeof(out) - 1U - olen;
                if (tl > avail) tl = avail;
                if (tl > 0U) memcpy(out + olen, tmp, tl);
                olen += tl;
            }
        }
    }
    res.data = out;
    res.len = olen;
    return luaz_push_slice(L, res);
}

/* ============================================================================
 * Table Library
 * ============================================================================ */
static luaz_status_t lz_tbl_insert(luaz_state_t *L) {
    int argc = luaz_gettop(L);
    luaz_val_t tv = lz_arg_val(L, 1);
    size_t n;
    if (tv.type != LUAZ_TTABLE || !tv.u.tbl) return LUAZ_ERR_TYPE;
    n = luaz_tbl_len(tv.u.tbl);
    if (argc == 2) {
        luaz_val_t val = lz_arg_val(L, 2);
        return luaz_tbl_rawset_i(tv.u.tbl, (utility_i64_t)(n + 1U), &val);
    }
    if (argc >= 3) {
        utility_i64_t pos = 0;
        luaz_val_t val = lz_arg_val(L, 3);
        utility_i64_t k;
        if (luaz_to_i64(L, 2, &pos) != LUAZ_OK) return LUAZ_ERR_TYPE;
        for (k = (utility_i64_t)n; k >= pos; k--) {
            luaz_val_t prev = luaz_tbl_rawget_i(tv.u.tbl, k);
            (void)luaz_tbl_rawset_i(tv.u.tbl, k + 1, &prev);
        }
        return luaz_tbl_rawset_i(tv.u.tbl, pos, &val);
    }
    return LUAZ_ERR_ARITY;
}

static luaz_status_t lz_tbl_remove(luaz_state_t *L) {
    int argc = luaz_gettop(L);
    luaz_val_t tv = lz_arg_val(L, 1);
    size_t n;
    utility_i64_t pos, k;
    luaz_val_t removed, nilv;
    if (tv.type != LUAZ_TTABLE || !tv.u.tbl) return LUAZ_ERR_TYPE;
    n = luaz_tbl_len(tv.u.tbl);
    if (n == 0U) return luaz_push_nil(L);
    pos = (utility_i64_t)n;
    if (argc >= 2 && luaz_type(L, 2) != LUAZ_TNIL) {
        if (luaz_to_i64(L, 2, &pos) != LUAZ_OK) return LUAZ_ERR_TYPE;
    }
    removed = luaz_tbl_rawget_i(tv.u.tbl, pos);
    for (k = pos; k < (utility_i64_t)n; k++) {
        luaz_val_t nxt = luaz_tbl_rawget_i(tv.u.tbl, k + 1);
        (void)luaz_tbl_rawset_i(tv.u.tbl, k, &nxt);
    }
    nilv = luaz_val_nil();
    (void)luaz_tbl_rawset_i(tv.u.tbl, (utility_i64_t)n, &nilv);
    L->stack[L->top++] = removed;
    return LUAZ_OK;
}

static luaz_status_t lz_tbl_concat(luaz_state_t *L) {
    luaz_val_t tv = lz_arg_val(L, 1);
    utility_slice_t sep;
    size_t n, i;
    char *buf = NULL;
    size_t blen = 0U, bcap = 64U;
    utility_slice_t out;
    luaz_status_t st;

    if (tv.type != LUAZ_TTABLE || !tv.u.tbl) return LUAZ_ERR_TYPE;
    sep.data = "";
    sep.len = 0U;
    if (luaz_gettop(L) >= 2 && luaz_type(L, 2) != LUAZ_TNIL) {
        if (luaz_to_slice(L, 2, &sep) != LUAZ_OK) return LUAZ_ERR_TYPE;
    }
    n = luaz_tbl_len(tv.u.tbl);
    buf = (char *)malloc(bcap);
    if (!buf) return LUAZ_ERR_OOM;
    for (i = 1U; i <= n; i++) {
        luaz_val_t v = luaz_tbl_rawget_i(tv.u.tbl, (utility_i64_t)i);
        luaz_str_t *s = luaz_val_to_string(L, &v);
        size_t need = (i > 1U ? sep.len : 0U) + (s ? s->len : 0U);
        if (blen + need + 1U > bcap) {
            size_t ncap = bcap * 2U;
            char *nb;
            while (ncap < blen + need + 1U) ncap *= 2U;
            nb = (char *)realloc(buf, ncap);
            if (!nb) { free(buf); return LUAZ_ERR_OOM; }
            buf = nb;
            bcap = ncap;
        }
        if (i > 1U && sep.len > 0U) { memcpy(buf + blen, sep.data, sep.len); blen += sep.len; }
        if (s && s->len > 0U) { memcpy(buf + blen, s->data, s->len); blen += s->len; }
    }
    out.data = buf;
    out.len = blen;
    st = luaz_push_slice(L, out);
    free(buf);
    return st;
}

static int lz_sort_less(luaz_state_t *L, const luaz_val_t *cmp, const luaz_val_t *a, const luaz_val_t *b) {
    if (cmp && (cmp->type == LUAZ_TFUNC || cmp->type == LUAZ_TCFUNC)) {
        utility_u32_t fn_idx = L->top;
        if (fn_idx + 4U < LUAZ_STACK_MAX) {
            L->stack[fn_idx] = *cmp;
            L->stack[fn_idx + 1U] = *a;
            L->stack[fn_idx + 2U] = *b;
            L->top = fn_idx + 3U;
            if (luaz_vm_call_value(L, fn_idx, 2U, 1) == LUAZ_OK) {
                int r = luaz_val_truthy(&L->stack[fn_idx]);
                L->top = fn_idx;
                return r;
            }
            L->top = fn_idx;
        }
        return 0;
    }
    if ((a->type == LUAZ_TINT || a->type == LUAZ_TFLOAT) &&
        (b->type == LUAZ_TINT || b->type == LUAZ_TFLOAT)) {
        double da = (a->type == LUAZ_TINT) ? (double)a->u.i : a->u.f;
        double db = (b->type == LUAZ_TINT) ? (double)b->u.i : b->u.f;
        return da < db;
    }
    if (a->type == LUAZ_TSTRING && b->type == LUAZ_TSTRING && a->u.str && b->u.str) {
        size_t m = (a->u.str->len < b->u.str->len) ? a->u.str->len : b->u.str->len;
        int r = (m > 0U) ? memcmp(a->u.str->data, b->u.str->data, m) : 0;
        if (r == 0) return a->u.str->len < b->u.str->len;
        return r < 0;
    }
    return 0;
}

static luaz_status_t lz_tbl_sort(luaz_state_t *L) {
    luaz_val_t tv = lz_arg_val(L, 1);
    luaz_val_t cmp = (luaz_gettop(L) >= 2) ? lz_arg_val(L, 2) : luaz_val_nil();
    size_t n, i, j;
    if (tv.type != LUAZ_TTABLE || !tv.u.tbl) return LUAZ_ERR_TYPE;
    n = luaz_tbl_len(tv.u.tbl);
    for (i = 2U; i <= n; i++) {
        luaz_val_t key = luaz_tbl_rawget_i(tv.u.tbl, (utility_i64_t)i);
        j = i;
        while (j > 1U) {
            luaz_val_t prev = luaz_tbl_rawget_i(tv.u.tbl, (utility_i64_t)(j - 1U));
            if (!lz_sort_less(L, &cmp, &key, &prev)) break;
            (void)luaz_tbl_rawset_i(tv.u.tbl, (utility_i64_t)j, &prev);
            j--;
        }
        (void)luaz_tbl_rawset_i(tv.u.tbl, (utility_i64_t)j, &key);
    }
    return LUAZ_OK;
}

/* ============================================================================
 * Math & Bit32 Libraries
 * ============================================================================ */
static luaz_status_t lz_math_abs(luaz_state_t *L) {
    luaz_val_t v = lz_arg_val(L, 1);
    if (v.type == LUAZ_TINT) return luaz_push_i64(L, v.u.i < 0 ? -v.u.i : v.u.i);
    { double f = 0.0; if (luaz_to_f64(L, 1, &f) != LUAZ_OK) return LUAZ_ERR_TYPE; return luaz_push_f64(L, fabs(f)); }
}
static luaz_status_t lz_math_floor(luaz_state_t *L) {
    double f = 0.0; if (luaz_to_f64(L, 1, &f) != LUAZ_OK) return LUAZ_ERR_TYPE;
    return luaz_push_i64(L, (utility_i64_t)floor(f));
}
static luaz_status_t lz_math_ceil(luaz_state_t *L) {
    double f = 0.0; if (luaz_to_f64(L, 1, &f) != LUAZ_OK) return LUAZ_ERR_TYPE;
    return luaz_push_i64(L, (utility_i64_t)ceil(f));
}
static luaz_status_t lz_math_sqrt(luaz_state_t *L) {
    double f = 0.0; if (luaz_to_f64(L, 1, &f) != LUAZ_OK) return LUAZ_ERR_TYPE;
    return luaz_push_f64(L, sqrt(f));
}
static luaz_status_t lz_math_sin(luaz_state_t *L) {
    double f = 0.0; if (luaz_to_f64(L, 1, &f) != LUAZ_OK) return LUAZ_ERR_TYPE;
    return luaz_push_f64(L, sin(f));
}
static luaz_status_t lz_math_cos(luaz_state_t *L) {
    double f = 0.0; if (luaz_to_f64(L, 1, &f) != LUAZ_OK) return LUAZ_ERR_TYPE;
    return luaz_push_f64(L, cos(f));
}
static luaz_status_t lz_math_fmod(luaz_state_t *L) {
    double a = 0.0, b = 0.0;
    if (luaz_to_f64(L, 1, &a) != LUAZ_OK || luaz_to_f64(L, 2, &b) != LUAZ_OK) return LUAZ_ERR_TYPE;
    return luaz_push_f64(L, fmod(a, b));
}
static luaz_status_t lz_math_minmax(luaz_state_t *L, int is_max) {
    int argc = luaz_gettop(L);
    double best = 0.0;
    int i;
    if (argc < 1) return LUAZ_ERR_ARITY;
    if (luaz_to_f64(L, 1, &best) != LUAZ_OK) return LUAZ_ERR_TYPE;
    for (i = 2; i <= argc; i++) {
        double v = 0.0;
        if (luaz_to_f64(L, i, &v) != LUAZ_OK) return LUAZ_ERR_TYPE;
        if (is_max ? (v > best) : (v < best)) best = v;
    }
    return luaz_push_f64(L, best);
}
static luaz_status_t lz_math_min(luaz_state_t *L) { return lz_math_minmax(L, 0); }
static luaz_status_t lz_math_max(luaz_state_t *L) { return lz_math_minmax(L, 1); }

static luaz_status_t lz_bit_band(luaz_state_t *L) {
    int argc = luaz_gettop(L);
    utility_u32_t acc = 0xFFFFFFFFUL;
    int i;
    for (i = 1; i <= argc; i++) {
        utility_i64_t v = 0;
        if (luaz_to_i64(L, i, &v) != LUAZ_OK) return LUAZ_ERR_TYPE;
        acc &= (utility_u32_t)v;
    }
    return luaz_push_i64(L, (utility_i64_t)acc);
}
static luaz_status_t lz_bit_bor(luaz_state_t *L) {
    int argc = luaz_gettop(L);
    utility_u32_t acc = 0UL;
    int i;
    for (i = 1; i <= argc; i++) {
        utility_i64_t v = 0;
        if (luaz_to_i64(L, i, &v) != LUAZ_OK) return LUAZ_ERR_TYPE;
        acc |= (utility_u32_t)v;
    }
    return luaz_push_i64(L, (utility_i64_t)acc);
}
static luaz_status_t lz_bit_bxor(luaz_state_t *L) {
    int argc = luaz_gettop(L);
    utility_u32_t acc = 0UL;
    int i;
    for (i = 1; i <= argc; i++) {
        utility_i64_t v = 0;
        if (luaz_to_i64(L, i, &v) != LUAZ_OK) return LUAZ_ERR_TYPE;
        acc ^= (utility_u32_t)v;
    }
    return luaz_push_i64(L, (utility_i64_t)acc);
}
static luaz_status_t lz_bit_bnot(luaz_state_t *L) {
    utility_i64_t v = 0;
    if (luaz_to_i64(L, 1, &v) != LUAZ_OK) return LUAZ_ERR_TYPE;
    return luaz_push_i64(L, (utility_i64_t)(utility_u32_t)(~(utility_u32_t)v));
}
static luaz_status_t lz_bit_lshift(luaz_state_t *L) {
    utility_i64_t v = 0, d = 0;
    if (luaz_to_i64(L, 1, &v) != LUAZ_OK || luaz_to_i64(L, 2, &d) != LUAZ_OK) return LUAZ_ERR_TYPE;
    if (d >= 32 || d <= -32) return luaz_push_i64(L, 0);
    if (d >= 0) return luaz_push_i64(L, (utility_i64_t)((utility_u32_t)v << (unsigned)d));
    return luaz_push_i64(L, (utility_i64_t)((utility_u32_t)v >> (unsigned)(-d)));
}
static luaz_status_t lz_bit_rshift(luaz_state_t *L) {
    utility_i64_t v = 0, d = 0;
    if (luaz_to_i64(L, 1, &v) != LUAZ_OK || luaz_to_i64(L, 2, &d) != LUAZ_OK) return LUAZ_ERR_TYPE;
    if (d >= 32 || d <= -32) return luaz_push_i64(L, 0);
    if (d >= 0) return luaz_push_i64(L, (utility_i64_t)((utility_u32_t)v >> (unsigned)d));
    return luaz_push_i64(L, (utility_i64_t)((utility_u32_t)v << (unsigned)(-d)));
}

static luaz_status_t lz_set_fn(luaz_state_t *L, luaz_table_t *t, const char *name, luaz_cfunc_t fn) {
    luaz_val_t v = luaz_val_cfunc(fn);
    return luaz_tbl_rawset_cstr(L, t, name, &v);
}

/* ============================================================================
 * Sandboxed os & io Libraries (Zero getenv() inside libluaz; --no-io gated)
 * ============================================================================ */
static luaz_status_t lz_os_clock(luaz_state_t *L) {
    double c = (double)clock() / (double)CLOCKS_PER_SEC;
    return luaz_push_f64(L, c);
}

static luaz_status_t lz_os_time(luaz_state_t *L) {
    return luaz_push_i64(L, (utility_i64_t)time(NULL));
}

static luaz_status_t lz_os_difftime(luaz_state_t *L) {
    double t2 = 0.0, t1 = 0.0;
    if (luaz_to_f64(L, 1, &t2) != LUAZ_OK || luaz_to_f64(L, 2, &t1) != LUAZ_OK) {
        return LUAZ_ERR_TYPE;
    }
    return luaz_push_f64(L, t2 - t1);
}

static luaz_status_t lz_os_getenv(luaz_state_t *L) {
    const char *k = NULL;
    const char *v = NULL;
    if (luaz_to_cstr(L, 1, &k) != LUAZ_OK || !k) return LUAZ_ERR_TYPE;
    if (!L->env_getter) return luaz_push_nil(L);
    v = L->env_getter(k);
    if (!v) return luaz_push_nil(L);
    return luaz_push_cstr(L, v);
}

static luaz_file_box_t *lz_file_from_self(luaz_state_t *L) {
    utility_u32_t base;
    luaz_val_t self, fv;
    if (luaz_gettop(L) < 1) return NULL;
    base = (L->frame_count > 0U) ? L->frames[L->frame_count - 1U].base : 0U;
    self = L->stack[base];
    if (self.type != LUAZ_TTABLE || !self.u.tbl) return NULL;
    fv = luaz_tbl_rawget_cstr(self.u.tbl, "__fp");
    if (fv.type != LUAZ_TOPAQUE || fv.u.opq.tag != LUAZ_FILE_TAG) return NULL;
    return (luaz_file_box_t *)fv.u.opq.ptr;
}

static luaz_status_t lz_file_write(luaz_state_t *L) {
    luaz_file_box_t *fb = lz_file_from_self(L);
    int argc = luaz_gettop(L);
    int i;
    if (!fb || fb->closed || !fb->fp) {
        (void)luaz_push_nil(L);
        (void)luaz_push_cstr(L, "attempt to use a closed file");
        return LUAZ_OK;
    }
    for (i = 2; i <= argc; i++) {
        utility_slice_t sl;
        if (luaz_to_slice(L, i, &sl) != LUAZ_OK) return LUAZ_ERR_TYPE;
        if (sl.len > 0U) {
            if (fwrite(sl.data, 1U, sl.len, (FILE *)fb->fp) != sl.len) {
                (void)luaz_push_nil(L);
                (void)luaz_push_cstr(L, "write failed");
                return LUAZ_OK;
            }
        }
    }
    return luaz_push_bool(L, 1);
}

static luaz_status_t lz_file_read(luaz_state_t *L) {
    luaz_file_box_t *fb = lz_file_from_self(L);
    FILE *fp;
    const char *mode = "*l";
    utility_i64_t nbytes = -1;

    if (!fb || fb->closed || !fb->fp) {
        (void)luaz_push_nil(L);
        (void)luaz_push_cstr(L, "attempt to use a closed file");
        return LUAZ_OK;
    }
    fp = (FILE *)fb->fp;
    if (luaz_gettop(L) >= 2) {
        if (luaz_type(L, 2) == LUAZ_TINT || luaz_type(L, 2) == LUAZ_TFLOAT) {
            (void)luaz_to_i64(L, 2, &nbytes);
        } else {
            (void)luaz_to_cstr(L, 2, &mode);
        }
    }
    if (nbytes >= 0) {
        size_t cap = (size_t)nbytes;
        char *buf = (char *)malloc(cap > 0U ? cap : 1U);
        size_t nr;
        utility_slice_t sl;
        luaz_status_t st;
        if (!buf) return LUAZ_ERR_OOM;
        nr = (cap > 0U) ? fread(buf, 1U, cap, fp) : 0U;
        if (nr == 0U && cap > 0U) { free(buf); return luaz_push_nil(L); }
        sl.data = buf;
        sl.len = nr;
        st = luaz_push_slice(L, sl);
        free(buf);
        return st;
    }
    if (mode && (strcmp(mode, "*a") == 0 || strcmp(mode, "a") == 0)) {
        size_t cap = 256U;
        size_t len = 0U;
        char *buf = (char *)malloc(cap);
        size_t nr;
        utility_slice_t sl;
        luaz_status_t st;
        if (!buf) return LUAZ_ERR_OOM;
        for (;;) {
            if (len + 256U > cap) {
                char *nb;
                if (cap >= (8U * 1024U * 1024U)) break;
                cap *= 2U;
                nb = (char *)realloc(buf, cap);
                if (!nb) { free(buf); return LUAZ_ERR_OOM; }
                buf = nb;
            }
            nr = fread(buf + len, 1U, cap - len, fp);
            len += nr;
            if (nr == 0U) break;
        }
        sl.data = buf;
        sl.len = len;
        st = luaz_push_slice(L, sl);
        free(buf);
        return st;
    }
    {
        char line[1024];
        size_t n;
        if (!fgets(line, (int)sizeof(line), fp)) return luaz_push_nil(L);
        n = strlen(line);
        while (n > 0U && (line[n - 1U] == '\n' || line[n - 1U] == '\r')) n--;
        {
            utility_slice_t sl;
            sl.data = line;
            sl.len = n;
            return luaz_push_slice(L, sl);
        }
    }
}

static luaz_status_t lz_file_close(luaz_state_t *L) {
    luaz_file_box_t *fb = lz_file_from_self(L);
    if (!fb) return luaz_push_nil(L);
    if (!fb->closed && fb->fp) {
        fclose((FILE *)fb->fp);
        fb->fp = NULL;
        fb->closed = 1;
    }
    return luaz_push_bool(L, 1);
}

static luaz_status_t lz_io_open(luaz_state_t *L) {
    const char *path = NULL;
    const char *mode = "r";
    FILE *fp;
    luaz_file_box_t *fb;
    luaz_table_t *ft;
    luaz_val_t v;

    if (!L->allow_io) {
        (void)luaz_push_nil(L);
        (void)luaz_push_cstr(L, "io disabled (--no-io)");
        return LUAZ_OK;
    }
    if (luaz_to_cstr(L, 1, &path) != LUAZ_OK || !path) return LUAZ_ERR_TYPE;
    if (luaz_gettop(L) >= 2 && luaz_type(L, 2) != LUAZ_TNIL) {
        if (luaz_to_cstr(L, 2, &mode) != LUAZ_OK || !mode) return LUAZ_ERR_TYPE;
    }
    fp = fopen(path, mode);
    if (!fp) {
        (void)luaz_push_nil(L);
        (void)luaz_push_cstr(L, "cannot open file");
        return LUAZ_OK;
    }
    fb = (luaz_file_box_t *)calloc(1U, sizeof(luaz_file_box_t));
    if (!fb) { fclose(fp); return LUAZ_ERR_OOM; }
    fb->fp = fp;
    fb->closed = 0;
    luaz_obj_link(L, &fb->hdr, LUAZ_OBJ_FILE);

    ft = luaz_tbl_new(L);
    if (!ft) return LUAZ_ERR_OOM;
    v = luaz_val_opaque(LUAZ_FILE_TAG, fb);
    (void)luaz_tbl_rawset_cstr(L, ft, "__fp", &v);
    (void)lz_set_fn(L, ft, "read",  lz_file_read);
    (void)lz_set_fn(L, ft, "write", lz_file_write);
    (void)lz_set_fn(L, ft, "close", lz_file_close);

    if (L->top >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
    L->stack[L->top++] = luaz_val_tbl(ft);
    return LUAZ_OK;
}

luaz_status_t luaz_register_core_libs(luaz_state_t *L) {
    luaz_table_t *st, *tt, *mt, *bt;
    luaz_val_t tv;

    /* Base globals */
    (void)lz_set_fn(L, L->globals, "print",        lz_bi_print);
    (void)lz_set_fn(L, L->globals, "tostring",     lz_bi_tostring);
    (void)lz_set_fn(L, L->globals, "tonumber",     lz_bi_tonumber);
    (void)lz_set_fn(L, L->globals, "type",         lz_bi_type);
    (void)lz_set_fn(L, L->globals, "next",         lz_bi_next);
    (void)lz_set_fn(L, L->globals, "pairs",        lz_bi_pairs);
    (void)lz_set_fn(L, L->globals, "ipairs",       lz_bi_ipairs);
    (void)lz_set_fn(L, L->globals, "error",        lz_bi_error);
    (void)lz_set_fn(L, L->globals, "assert",       lz_bi_assert);
    (void)lz_set_fn(L, L->globals, "pcall",        lz_bi_pcall);
    (void)lz_set_fn(L, L->globals, "xpcall",       lz_bi_xpcall);
    (void)lz_set_fn(L, L->globals, "setmetatable", lz_bi_setmetatable);
    (void)lz_set_fn(L, L->globals, "getmetatable", lz_bi_getmetatable);
    (void)lz_set_fn(L, L->globals, "select",       lz_bi_select);
    (void)lz_set_fn(L, L->globals, "rawget",       lz_bi_rawget);
    (void)lz_set_fn(L, L->globals, "rawset",       lz_bi_rawset);
    (void)lz_set_fn(L, L->globals, "rawequal",     lz_bi_rawequal);

    /* string table */
    st = luaz_tbl_new(L);
    if (!st) return LUAZ_ERR_OOM;
    (void)lz_set_fn(L, st, "len",     lz_str_len);
    (void)lz_set_fn(L, st, "sub",     lz_str_sub);
    (void)lz_set_fn(L, st, "byte",    lz_str_byte);
    (void)lz_set_fn(L, st, "char",    lz_str_char);
    (void)lz_set_fn(L, st, "find",    lz_str_find);
    (void)lz_set_fn(L, st, "rep",     lz_str_rep);
    (void)lz_set_fn(L, st, "reverse", lz_str_reverse);
    (void)lz_set_fn(L, st, "upper",   lz_str_upper);
    (void)lz_set_fn(L, st, "lower",   lz_str_lower);
    (void)lz_set_fn(L, st, "format",  lz_str_format);
    tv = luaz_val_tbl(st);
    (void)luaz_tbl_rawset_cstr(L, L->globals, "string", &tv);

    /* table */
    tt = luaz_tbl_new(L);
    if (!tt) return LUAZ_ERR_OOM;
    (void)lz_set_fn(L, tt, "insert", lz_tbl_insert);
    (void)lz_set_fn(L, tt, "remove", lz_tbl_remove);
    (void)lz_set_fn(L, tt, "concat", lz_tbl_concat);
    (void)lz_set_fn(L, tt, "sort",   lz_tbl_sort);
    tv = luaz_val_tbl(tt);
    (void)luaz_tbl_rawset_cstr(L, L->globals, "table", &tv);

    /* math */
    mt = luaz_tbl_new(L);
    if (!mt) return LUAZ_ERR_OOM;
    (void)lz_set_fn(L, mt, "abs",   lz_math_abs);
    (void)lz_set_fn(L, mt, "floor", lz_math_floor);
    (void)lz_set_fn(L, mt, "ceil",  lz_math_ceil);
    (void)lz_set_fn(L, mt, "sqrt",  lz_math_sqrt);
    (void)lz_set_fn(L, mt, "sin",   lz_math_sin);
    (void)lz_set_fn(L, mt, "cos",   lz_math_cos);
    (void)lz_set_fn(L, mt, "fmod",  lz_math_fmod);
    (void)lz_set_fn(L, mt, "min",   lz_math_min);
    (void)lz_set_fn(L, mt, "max",   lz_math_max);
    tv = luaz_val_float(3.14159265358979323846);
    (void)luaz_tbl_rawset_cstr(L, mt, "pi", &tv);
    tv = luaz_val_float(1e308);
    (void)luaz_tbl_rawset_cstr(L, mt, "huge", &tv);
    tv = luaz_val_tbl(mt);
    (void)luaz_tbl_rawset_cstr(L, L->globals, "math", &tv);

    /* bit32 */
    bt = luaz_tbl_new(L);
    if (!bt) return LUAZ_ERR_OOM;
    (void)lz_set_fn(L, bt, "band",   lz_bit_band);
    (void)lz_set_fn(L, bt, "bor",    lz_bit_bor);
    (void)lz_set_fn(L, bt, "bxor",   lz_bit_bxor);
    (void)lz_set_fn(L, bt, "bnot",   lz_bit_bnot);
    (void)lz_set_fn(L, bt, "lshift", lz_bit_lshift);
    (void)lz_set_fn(L, bt, "rshift", lz_bit_rshift);
    tv = luaz_val_tbl(bt);
    (void)luaz_tbl_rawset_cstr(L, L->globals, "bit32", &tv);

    /* os (sandboxed: zero getenv() inside libluaz; uses CLI-injected env_getter) */
    {
        luaz_table_t *ot = luaz_tbl_new(L);
        if (!ot) return LUAZ_ERR_OOM;
        (void)lz_set_fn(L, ot, "clock",    lz_os_clock);
        (void)lz_set_fn(L, ot, "time",     lz_os_time);
        (void)lz_set_fn(L, ot, "difftime", lz_os_difftime);
        (void)lz_set_fn(L, ot, "getenv",   lz_os_getenv);
        tv = luaz_val_tbl(ot);
        (void)luaz_tbl_rawset_cstr(L, L->globals, "os", &tv);
    }

    /* io (sandboxed: fail-closed when !L->allow_io, binary-safe \0 slices) */
    {
        luaz_table_t *iot = luaz_tbl_new(L);
        if (!iot) return LUAZ_ERR_OOM;
        (void)lz_set_fn(L, iot, "open", lz_io_open);
        tv = luaz_val_tbl(iot);
        (void)luaz_tbl_rawset_cstr(L, L->globals, "io", &tv);
    }

    return LUAZ_OK;
}
