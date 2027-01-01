/******************************************************************************
- Filename:    luaz_value_core.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Tagged Value Constructors, Binary-Safe Strings, Deterministic
               State-Owned Heap Teardown (Cycle-Safe under ASan detect_leaks=1)
               & Conversions for `luaz`.
               Pure ANSI C89, zero <ctype.h>, zero external libs, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "luaz_value_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

luaz_val_t luaz_val_nil(void) {
    luaz_val_t v;
    memset(&v, 0, sizeof(v));
    v.type = LUAZ_TNIL;
    return v;
}

luaz_val_t luaz_val_bool(int b) {
    luaz_val_t v;
    memset(&v, 0, sizeof(v));
    v.type = LUAZ_TBOOL;
    v.u.b = b ? 1 : 0;
    return v;
}

luaz_val_t luaz_val_int(utility_i64_t i) {
    luaz_val_t v;
    memset(&v, 0, sizeof(v));
    v.type = LUAZ_TINT;
    v.u.i = i;
    return v;
}

luaz_val_t luaz_val_float(double f) {
    luaz_val_t v;
    memset(&v, 0, sizeof(v));
    v.type = LUAZ_TFLOAT;
    v.u.f = f;
    return v;
}

luaz_val_t luaz_val_str(luaz_str_t *s) {
    luaz_val_t v;
    memset(&v, 0, sizeof(v));
    v.type = LUAZ_TSTRING;
    v.u.str = s;
    return v;
}

luaz_val_t luaz_val_tbl(luaz_table_t *t) {
    luaz_val_t v;
    memset(&v, 0, sizeof(v));
    v.type = LUAZ_TTABLE;
    v.u.tbl = t;
    return v;
}

luaz_val_t luaz_val_closure(luaz_closure_t *cl) {
    luaz_val_t v;
    memset(&v, 0, sizeof(v));
    v.type = LUAZ_TFUNC;
    v.u.cl = cl;
    return v;
}

luaz_val_t luaz_val_cfunc(luaz_cfunc_t fn) {
    luaz_val_t v;
    memset(&v, 0, sizeof(v));
    v.type = LUAZ_TCFUNC;
    v.u.cfunc = fn;
    return v;
}

luaz_val_t luaz_val_opaque(utility_u64_t tag, void *ptr) {
    luaz_val_t v;
    memset(&v, 0, sizeof(v));
    v.type = LUAZ_TOPAQUE;
    v.u.opq.tag = tag;
    v.u.opq.ptr = ptr;
    return v;
}

void luaz_obj_link(luaz_state_t *L, luaz_obj_hdr_t *hdr, luaz_obj_kind_t kind) {
    if (!L || !hdr) return;
    hdr->kind = kind;
    hdr->next = L->obj_head;
    L->obj_head = hdr;
}

void luaz_obj_free_all(luaz_state_t *L) {
    luaz_obj_hdr_t *cur;
    if (!L) return;
    cur = L->obj_head;
    L->obj_head = NULL;
    while (cur) {
        luaz_obj_hdr_t *nxt = cur->next;
        switch (cur->kind) {
            case LUAZ_OBJ_STRING: {
                luaz_str_t *s = (luaz_str_t *)cur;
                free(s->data);
                free(s);
                break;
            }
            case LUAZ_OBJ_TABLE: {
                luaz_table_t *t = (luaz_table_t *)cur;
                free(t->arr);
                free(t->entries);
                free(t);
                break;
            }
            case LUAZ_OBJ_CLOSURE: {
                luaz_closure_t *cl = (luaz_closure_t *)cur;
                free(cl->upvals);
                free(cl);
                break;
            }
            case LUAZ_OBJ_UPVAL: {
                free(cur);
                break;
            }
            case LUAZ_OBJ_CDEF_REG: {
                luaz_cdef_box_t *box = (luaz_cdef_box_t *)cur;
                utility_cdef_destroy(&box->reg);
                free(box);
                break;
            }
            case LUAZ_OBJ_CORO: {
                luaz_coro_t *co = (luaz_coro_t *)cur;
                free(co->saved_stack);
                free(co->saved_frames);
                free(co);
                break;
            }
            case LUAZ_OBJ_FILE: {
                luaz_file_box_t *fb = (luaz_file_box_t *)cur;
                if (fb->fp && !fb->closed) {
                    fclose((FILE *)fb->fp);
                    fb->fp = NULL;
                    fb->closed = 1;
                }
                free(fb);
                break;
            }
            case LUAZ_OBJ_PROG_REF: {
                luaz_prog_box_t *pb = (luaz_prog_box_t *)cur;
                if (pb->prog) {
                    luaz_prog_destroy(pb->prog);
                    pb->prog = NULL;
                }
                free(pb);
                break;
            }
            default:
                free(cur);
                break;
        }
        cur = nxt;
    }
}

utility_u32_t luaz_hash_bytes(const char *data, size_t len) {
    utility_u32_t h = 2166136261UL;
    size_t i;
    for (i = 0U; i < len; i++) {
        h ^= (utility_u32_t)(unsigned char)data[i];
        h *= 16777619UL;
    }
    return h;
}

luaz_str_t *luaz_str_new(luaz_state_t *L, const char *data, size_t len) {
    luaz_str_t *s;
    char *buf;
    if (!L) return NULL;
    s = (luaz_str_t *)malloc(sizeof(luaz_str_t));
    if (!s) return NULL;
    buf = (char *)malloc(len + 1U);
    if (!buf) {
        free(s);
        return NULL;
    }
    if (len > 0U && data) memcpy(buf, data, len);
    buf[len] = '\0';
    s->data = buf;
    s->len = len;
    s->hash = luaz_hash_bytes(buf, len);
    luaz_obj_link(L, &s->hdr, LUAZ_OBJ_STRING);
    return s;
}

luaz_str_t *luaz_str_from_cstr(luaz_state_t *L, const char *cstr) {
    if (!cstr) return luaz_str_new(L, "", 0U);
    return luaz_str_new(L, cstr, strlen(cstr));
}

luaz_str_t *luaz_str_concat(luaz_state_t *L, const luaz_str_t *a, const luaz_str_t *b) {
    size_t la = a ? a->len : 0U;
    size_t lb = b ? b->len : 0U;
    luaz_str_t *s;
    char *buf;
    if (!L) return NULL;
    if (la + lb < la) return NULL;
    s = (luaz_str_t *)malloc(sizeof(luaz_str_t));
    if (!s) return NULL;
    buf = (char *)malloc(la + lb + 1U);
    if (!buf) {
        free(s);
        return NULL;
    }
    if (la > 0U) memcpy(buf, a->data, la);
    if (lb > 0U) memcpy(buf + la, b->data, lb);
    buf[la + lb] = '\0';
    s->data = buf;
    s->len = la + lb;
    s->hash = luaz_hash_bytes(buf, s->len);
    luaz_obj_link(L, &s->hdr, LUAZ_OBJ_STRING);
    return s;
}

int luaz_val_truthy(const luaz_val_t *v) {
    if (!v) return 0;
    if (v->type == LUAZ_TNIL) return 0;
    if (v->type == LUAZ_TBOOL) return v->u.b != 0;
    return 1;
}

int luaz_val_rawequal(const luaz_val_t *a, const luaz_val_t *b) {
    if (!a || !b) return 0;
    if (a->type == LUAZ_TINT && b->type == LUAZ_TFLOAT) {
        return ((double)a->u.i) == b->u.f;
    }
    if (a->type == LUAZ_TFLOAT && b->type == LUAZ_TINT) {
        return a->u.f == ((double)b->u.i);
    }
    if (a->type != b->type) return 0;
    switch (a->type) {
        case LUAZ_TNIL:    return 1;
        case LUAZ_TBOOL:   return a->u.b == b->u.b;
        case LUAZ_TINT:    return a->u.i == b->u.i;
        case LUAZ_TFLOAT:  return a->u.f == b->u.f;
        case LUAZ_TSTRING:
            if (a->u.str == b->u.str) return 1;
            if (!a->u.str || !b->u.str) return 0;
            if (a->u.str->len != b->u.str->len || a->u.str->hash != b->u.str->hash) return 0;
            return (a->u.str->len == 0U) ? 1 : (memcmp(a->u.str->data, b->u.str->data, a->u.str->len) == 0);
        case LUAZ_TTABLE:  return a->u.tbl == b->u.tbl;
        case LUAZ_TFUNC:   return a->u.cl == b->u.cl;
        case LUAZ_TCFUNC:  return a->u.cfunc == b->u.cfunc;
        case LUAZ_TOPAQUE: return (a->u.opq.tag == b->u.opq.tag && a->u.opq.ptr == b->u.opq.ptr);
        default:           return 0;
    }
}

static int lz_is_space(unsigned char c) {
    return (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v');
}

int luaz_val_to_number(const luaz_val_t *v, double *out_f, utility_i64_t *out_i, int *is_int) {
    if (!v) return 0;
    if (v->type == LUAZ_TINT) {
        if (out_i) *out_i = v->u.i;
        if (out_f) *out_f = (double)v->u.i;
        if (is_int) *is_int = 1;
        return 1;
    }
    if (v->type == LUAZ_TFLOAT) {
        if (out_f) *out_f = v->u.f;
        if (out_i) *out_i = (utility_i64_t)v->u.f;
        if (is_int) *is_int = 0;
        return 1;
    }
    if (v->type == LUAZ_TSTRING && v->u.str) {
        const char *p = v->u.str->data;
        const char *end = p + v->u.str->len;
        char *ep = NULL;
        int has_dot = 0;
        const char *q;
        if (memchr(p, '\0', v->u.str->len) != NULL) return 0;
        while (p < end && lz_is_space((unsigned char)*p)) p++;
        if (p == end) return 0;
        for (q = p; q < end; q++) {
            if (*q == '.' || *q == 'e' || *q == 'E') has_dot = 1;
        }
        if (!has_dot) {
            long iv = strtol(p, &ep, 0);
            if (ep > p) {
                while (ep < end && lz_is_space((unsigned char)*ep)) ep++;
                if (ep == end) {
                    if (out_i) *out_i = (utility_i64_t)iv;
                    if (out_f) *out_f = (double)iv;
                    if (is_int) *is_int = 1;
                    return 1;
                }
            }
        }
        {
            double fv = strtod(p, &ep);
            if (ep > p) {
                while (ep < end && lz_is_space((unsigned char)*ep)) ep++;
                if (ep == end) {
                    if (out_f) *out_f = fv;
                    if (out_i) *out_i = (utility_i64_t)fv;
                    if (is_int) *is_int = 0;
                    return 1;
                }
            }
        }
    }
    return 0;
}

luaz_str_t *luaz_val_to_string(luaz_state_t *L, const luaz_val_t *v) {
    char buf[64];
    if (!L || !v) return NULL;
    switch (v->type) {
        case LUAZ_TNIL:
            return luaz_str_from_cstr(L, "nil");
        case LUAZ_TBOOL:
            return luaz_str_from_cstr(L, v->u.b ? "true" : "false");
        case LUAZ_TINT:
            sprintf(buf, "%ld", (long)v->u.i);
            return luaz_str_from_cstr(L, buf);
        case LUAZ_TFLOAT:
            sprintf(buf, "%.14g", v->u.f);
            return luaz_str_from_cstr(L, buf);
        case LUAZ_TSTRING:
            return v->u.str;
        case LUAZ_TTABLE:
            sprintf(buf, "table: %p", (void *)v->u.tbl);
            return luaz_str_from_cstr(L, buf);
        case LUAZ_TFUNC:
        case LUAZ_TCFUNC:
            return luaz_str_from_cstr(L, "function");
        case LUAZ_TOPAQUE:
            sprintf(buf, "userdata: 0x%lx", (unsigned long)v->u.opq.tag);
            return luaz_str_from_cstr(L, buf);
        default:
            return luaz_str_from_cstr(L, "nil");
    }
}

const char *luaz_type_name(luaz_type_t t) {
    switch (t) {
        case LUAZ_TNIL:    return "nil";
        case LUAZ_TBOOL:   return "boolean";
        case LUAZ_TINT:
        case LUAZ_TFLOAT:  return "number";
        case LUAZ_TSTRING: return "string";
        case LUAZ_TTABLE:  return "table";
        case LUAZ_TFUNC:
        case LUAZ_TCFUNC:  return "function";
        case LUAZ_TOPAQUE: return "userdata";
        default:           return "no value";
    }
}
