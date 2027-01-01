/******************************************************************************
- Filename:    luaz_cdef_bridge.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Built-In `ffi` Table Bridge for `luaz` over Layer 0
               `utility_cdef_ffi`:
               - ffi.cdef(c89_decls) -> compiles C89 structs/unions/bitfields/
                 enums/prototypes into state-owned registry (auto-freed on
                 luaz_state_destroy -> zero leaks under ASan detect_leaks=1).
               - ffi.sizeof(name), ffi.offsetof(struct, field), ffi.enum(name)
               - ffi.new(struct_name) -> zeroed binary buffer string
               - ffi.set(buf, struct, field, val) -> returns updated buffer
               - ffi.get(buf, struct, field) -> typed int/float/bytes
               - ffi.set_bytes(buf, struct, field, bytes) -> updated buffer
               - ffi.bytes(buf, struct, field) -> exact binary byte slice
               Pure ANSI C89, zero libdl, zero libffi, zero <ctype.h>.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "luaz_cdef_bridge.h"
#include "luaz_value_core.h"
#include "luaz_table_store.h"
#include <stdlib.h>
#include <string.h>

static luaz_cdef_box_t *lz_get_or_create_cdef(luaz_state_t *L) {
    luaz_val_t ffi_v = luaz_tbl_rawget_cstr(L->globals, "ffi");
    luaz_val_t box_v;
    luaz_cdef_box_t *box;
    if (ffi_v.type != LUAZ_TTABLE || !ffi_v.u.tbl) return NULL;
    box_v = luaz_tbl_rawget_cstr(ffi_v.u.tbl, "_reg");
    if (box_v.type == LUAZ_TOPAQUE && box_v.u.opq.tag == LUAZ_CDEF_BOX_TAG && box_v.u.opq.ptr) {
        return (luaz_cdef_box_t *)box_v.u.opq.ptr;
    }
    box = (luaz_cdef_box_t *)calloc(1U, sizeof(luaz_cdef_box_t));
    if (!box) return NULL;
    if (utility_cdef_init(&box->reg) != UTILITY_SUCCESS) {
        free(box);
        return NULL;
    }
    luaz_obj_link(L, &box->hdr, LUAZ_OBJ_CDEF_REG);
    box_v = luaz_val_opaque(LUAZ_CDEF_BOX_TAG, box);
    (void)luaz_tbl_rawset_cstr(L, ffi_v.u.tbl, "_reg", &box_v);
    return box;
}

utility_cdef_registry_t *luaz_get_state_cdef_reg(luaz_state_t *L) {
    luaz_cdef_box_t *box = lz_get_or_create_cdef(L);
    return box ? &box->reg : NULL;
}

static luaz_status_t lz_ffi_cdef(luaz_state_t *L) {
    utility_slice_t src;
    luaz_cdef_box_t *box;
    char err_buf[256];
    if (luaz_to_slice(L, 1, &src) != LUAZ_OK) {
        luaz_state_set_error(L, "ffi.cdef expects a C89 declaration string");
        return LUAZ_ERR_TYPE;
    }
    box = lz_get_or_create_cdef(L);
    if (!box) return LUAZ_ERR_OOM;
    err_buf[0] = '\0';
    if (utility_cdef_compile(&box->reg, src.data ? src.data : "", src.len, err_buf, sizeof(err_buf)) != UTILITY_SUCCESS) {
        luaz_state_set_error(L, err_buf[0] ? err_buf : "ffi.cdef syntax error");
        return LUAZ_ERR_SYNTAX;
    }
    return luaz_push_bool(L, 1);
}

static luaz_status_t lz_ffi_sizeof(luaz_state_t *L) {
    const char *sname = NULL;
    luaz_cdef_box_t *box;
    const utility_cdef_struct_t *s;
    if (luaz_to_cstr(L, 1, &sname) != LUAZ_OK) {
        luaz_state_set_error(L, "ffi.sizeof expects type name string");
        return LUAZ_ERR_TYPE;
    }
    box = lz_get_or_create_cdef(L);
    s = box ? utility_cdef_find_struct(&box->reg, sname) : NULL;
    if (!s) {
        luaz_state_set_error(L, "ffi.sizeof: unknown struct/union");
        return LUAZ_ERR_RUNTIME;
    }
    return luaz_push_i64(L, (utility_i64_t)s->size);
}

static luaz_status_t lz_ffi_offsetof(luaz_state_t *L) {
    const char *sname = NULL, *fname = NULL;
    luaz_cdef_box_t *box;
    const utility_cdef_struct_t *s;
    const utility_cdef_field_t *f;
    if (luaz_to_cstr(L, 1, &sname) != LUAZ_OK || luaz_to_cstr(L, 2, &fname) != LUAZ_OK) {
        luaz_state_set_error(L, "ffi.offsetof expects (struct_name, field_name)");
        return LUAZ_ERR_TYPE;
    }
    box = lz_get_or_create_cdef(L);
    s = box ? utility_cdef_find_struct(&box->reg, sname) : NULL;
    f = box ? utility_cdef_find_field(&box->reg, s, fname) : NULL;
    if (!f) {
        luaz_state_set_error(L, "ffi.offsetof: unknown struct or field");
        return LUAZ_ERR_RUNTIME;
    }
    return luaz_push_i64(L, (utility_i64_t)f->offset);
}

static luaz_status_t lz_ffi_enum(luaz_state_t *L) {
    const char *ename = NULL;
    luaz_cdef_box_t *box;
    utility_i64_t val = 0;
    if (luaz_to_cstr(L, 1, &ename) != LUAZ_OK) {
        luaz_state_set_error(L, "ffi.enum expects constant name");
        return LUAZ_ERR_TYPE;
    }
    box = lz_get_or_create_cdef(L);
    if (!box || !utility_cdef_find_enum(&box->reg, ename, &val)) {
        luaz_state_set_error(L, "ffi.enum: unknown enum constant");
        return LUAZ_ERR_RUNTIME;
    }
    return luaz_push_i64(L, val);
}

static luaz_status_t lz_ffi_new(luaz_state_t *L) {
    const char *sname = NULL;
    luaz_cdef_box_t *box;
    const utility_cdef_struct_t *s;
    unsigned char *buf;
    utility_slice_t sl;
    luaz_status_t st;
    if (luaz_to_cstr(L, 1, &sname) != LUAZ_OK) {
        luaz_state_set_error(L, "ffi.new expects struct/union name");
        return LUAZ_ERR_TYPE;
    }
    box = lz_get_or_create_cdef(L);
    s = box ? utility_cdef_find_struct(&box->reg, sname) : NULL;
    if (!s) {
        luaz_state_set_error(L, "ffi.new: unknown struct/union");
        return LUAZ_ERR_RUNTIME;
    }
    buf = (unsigned char *)calloc(s->size > 0U ? (size_t)s->size : 1U, 1U);
    if (!buf) return LUAZ_ERR_OOM;
    sl.data = (const char *)buf;
    sl.len = (size_t)s->size;
    st = luaz_push_slice(L, sl);
    free(buf);
    return st;
}

static luaz_status_t lz_ffi_set(luaz_state_t *L) {
    utility_slice_t buf_sl;
    const char *sname = NULL, *fname = NULL;
    luaz_cdef_box_t *box;
    const utility_cdef_struct_t *s;
    const utility_cdef_field_t *f;
    unsigned char *copy;
    utility_cdef_val_t v;
    utility_slice_t out_sl;
    luaz_status_t st;

    if (luaz_to_slice(L, 1, &buf_sl) != LUAZ_OK ||
        luaz_to_cstr(L, 2, &sname) != LUAZ_OK ||
        luaz_to_cstr(L, 3, &fname) != LUAZ_OK) {
        luaz_state_set_error(L, "ffi.set expects (buf, struct, field, val)");
        return LUAZ_ERR_TYPE;
    }
    box = lz_get_or_create_cdef(L);
    s = box ? utility_cdef_find_struct(&box->reg, sname) : NULL;
    f = box ? utility_cdef_find_field(&box->reg, s, fname) : NULL;
    if (!f) {
        luaz_state_set_error(L, "ffi.set: unknown struct or field");
        return LUAZ_ERR_RUNTIME;
    }
    copy = (unsigned char *)malloc(buf_sl.len > 0U ? buf_sl.len : 1U);
    if (!copy) return LUAZ_ERR_OOM;
    if (buf_sl.len > 0U) memcpy(copy, buf_sl.data, buf_sl.len);

    memset(&v, 0, sizeof(v));
    v.kind = f->kind;
    if (f->kind == UTILITY_GLUE_VAL_F32 || f->kind == UTILITY_GLUE_VAL_F64) {
        double fv = 0.0;
        if (luaz_to_f64(L, 4, &fv) != LUAZ_OK) { free(copy); return LUAZ_ERR_TYPE; }
        v.u.f64 = fv;
    } else {
        utility_i64_t iv = 0;
        if (luaz_to_i64(L, 4, &iv) != LUAZ_OK) { free(copy); return LUAZ_ERR_TYPE; }
        v.u.i64 = iv;
        if (f->kind == UTILITY_GLUE_VAL_U8 || f->kind == UTILITY_GLUE_VAL_U16 ||
            f->kind == UTILITY_GLUE_VAL_U32 || f->kind == UTILITY_GLUE_VAL_U64 ||
            f->kind == UTILITY_GLUE_VAL_BOOL) {
            v.u.u64 = (utility_u64_t)iv;
        }
    }
    if (utility_cdef_write_field(f, copy, buf_sl.len, &v) != UTILITY_SUCCESS) {
        free(copy);
        luaz_state_set_error(L, "ffi.set: out-of-bounds buffer write");
        return LUAZ_ERR_RUNTIME;
    }
    out_sl.data = (const char *)copy;
    out_sl.len = buf_sl.len;
    st = luaz_push_slice(L, out_sl);
    free(copy);
    return st;
}

static luaz_status_t lz_ffi_get(luaz_state_t *L) {
    utility_slice_t buf_sl;
    const char *sname = NULL, *fname = NULL;
    luaz_cdef_box_t *box;
    const utility_cdef_struct_t *s;
    const utility_cdef_field_t *f;
    utility_cdef_val_t v;

    if (luaz_to_slice(L, 1, &buf_sl) != LUAZ_OK ||
        luaz_to_cstr(L, 2, &sname) != LUAZ_OK ||
        luaz_to_cstr(L, 3, &fname) != LUAZ_OK) {
        luaz_state_set_error(L, "ffi.get expects (buf, struct, field)");
        return LUAZ_ERR_TYPE;
    }
    box = lz_get_or_create_cdef(L);
    s = box ? utility_cdef_find_struct(&box->reg, sname) : NULL;
    f = box ? utility_cdef_find_field(&box->reg, s, fname) : NULL;
    if (!f || utility_cdef_read_field(f, (const unsigned char *)buf_sl.data, buf_sl.len, &v) != UTILITY_SUCCESS) {
        luaz_state_set_error(L, "ffi.get: out-of-bounds or unknown field");
        return LUAZ_ERR_RUNTIME;
    }
    if (f->kind == UTILITY_GLUE_VAL_F32 || f->kind == UTILITY_GLUE_VAL_F64) {
        return luaz_push_f64(L, v.u.f64);
    }
    if ((f->is_bitfield != 0U && f->is_signed == 0U) ||
        f->kind == UTILITY_GLUE_VAL_U8 || f->kind == UTILITY_GLUE_VAL_U16 ||
        f->kind == UTILITY_GLUE_VAL_U32 || f->kind == UTILITY_GLUE_VAL_U64 ||
        f->kind == UTILITY_GLUE_VAL_BOOL) {
        return luaz_push_i64(L, (utility_i64_t)v.u.u64);
    }
    return luaz_push_i64(L, v.u.i64);
}

static luaz_status_t lz_ffi_set_bytes(luaz_state_t *L) {
    utility_slice_t buf_sl, bytes_sl;
    const char *sname = NULL, *fname = NULL;
    luaz_cdef_box_t *box;
    const utility_cdef_struct_t *s;
    const utility_cdef_field_t *f;
    unsigned char *copy;
    utility_slice_t out_sl;
    luaz_status_t st;

    if (luaz_to_slice(L, 1, &buf_sl) != LUAZ_OK ||
        luaz_to_cstr(L, 2, &sname) != LUAZ_OK ||
        luaz_to_cstr(L, 3, &fname) != LUAZ_OK ||
        luaz_to_slice(L, 4, &bytes_sl) != LUAZ_OK) {
        luaz_state_set_error(L, "ffi.set_bytes expects (buf, struct, field, bytes)");
        return LUAZ_ERR_TYPE;
    }
    box = lz_get_or_create_cdef(L);
    s = box ? utility_cdef_find_struct(&box->reg, sname) : NULL;
    f = box ? utility_cdef_find_field(&box->reg, s, fname) : NULL;
    if (!f) {
        luaz_state_set_error(L, "ffi.set_bytes: unknown struct or field");
        return LUAZ_ERR_RUNTIME;
    }
    copy = (unsigned char *)malloc(buf_sl.len > 0U ? buf_sl.len : 1U);
    if (!copy) return LUAZ_ERR_OOM;
    if (buf_sl.len > 0U) memcpy(copy, buf_sl.data, buf_sl.len);
    if (utility_cdef_write_bytes(f, copy, buf_sl.len, (const unsigned char *)bytes_sl.data, bytes_sl.len) != UTILITY_SUCCESS) {
        free(copy);
        luaz_state_set_error(L, "ffi.set_bytes: out-of-bounds write");
        return LUAZ_ERR_RUNTIME;
    }
    out_sl.data = (const char *)copy;
    out_sl.len = buf_sl.len;
    st = luaz_push_slice(L, out_sl);
    free(copy);
    return st;
}

static luaz_status_t lz_ffi_bytes(luaz_state_t *L) {
    utility_slice_t buf_sl;
    const char *sname = NULL, *fname = NULL;
    luaz_cdef_box_t *box;
    const utility_cdef_struct_t *s;
    const utility_cdef_field_t *f;
    unsigned char *out;
    size_t written = 0U;
    utility_slice_t out_sl;
    luaz_status_t st;

    if (luaz_to_slice(L, 1, &buf_sl) != LUAZ_OK ||
        luaz_to_cstr(L, 2, &sname) != LUAZ_OK ||
        luaz_to_cstr(L, 3, &fname) != LUAZ_OK) {
        luaz_state_set_error(L, "ffi.bytes expects (buf, struct, field)");
        return LUAZ_ERR_TYPE;
    }
    box = lz_get_or_create_cdef(L);
    s = box ? utility_cdef_find_struct(&box->reg, sname) : NULL;
    f = box ? utility_cdef_find_field(&box->reg, s, fname) : NULL;
    if (!f || f->size == 0U) {
        luaz_state_set_error(L, "ffi.bytes: unknown struct or field");
        return LUAZ_ERR_RUNTIME;
    }
    out = (unsigned char *)malloc((size_t)f->size);
    if (!out) return LUAZ_ERR_OOM;
    if (utility_cdef_read_bytes(f, (const unsigned char *)buf_sl.data, buf_sl.len,
                                out, (size_t)f->size, &written) != UTILITY_SUCCESS) {
        free(out);
        luaz_state_set_error(L, "ffi.bytes: out-of-bounds read");
        return LUAZ_ERR_RUNTIME;
    }
    out_sl.data = (const char *)out;
    out_sl.len = written;
    st = luaz_push_slice(L, out_sl);
    free(out);
    return st;
}

static luaz_status_t lz_set_ffi_fn(luaz_state_t *L, luaz_table_t *t, const char *name, luaz_cfunc_t fn) {
    luaz_val_t v = luaz_val_cfunc(fn);
    return luaz_tbl_rawset_cstr(L, t, name, &v);
}

luaz_status_t luaz_register_cdef_lib(luaz_state_t *L) {
    luaz_table_t *ft = luaz_tbl_new(L);
    luaz_val_t tv;
    if (!ft) return LUAZ_ERR_OOM;
    (void)lz_set_ffi_fn(L, ft, "cdef",      lz_ffi_cdef);
    (void)lz_set_ffi_fn(L, ft, "sizeof",    lz_ffi_sizeof);
    (void)lz_set_ffi_fn(L, ft, "offsetof",  lz_ffi_offsetof);
    (void)lz_set_ffi_fn(L, ft, "enum",      lz_ffi_enum);
    (void)lz_set_ffi_fn(L, ft, "new",       lz_ffi_new);
    (void)lz_set_ffi_fn(L, ft, "set",       lz_ffi_set);
    (void)lz_set_ffi_fn(L, ft, "get",       lz_ffi_get);
    (void)lz_set_ffi_fn(L, ft, "set_bytes", lz_ffi_set_bytes);
    (void)lz_set_ffi_fn(L, ft, "bytes",     lz_ffi_bytes);
    tv = luaz_val_tbl(ft);
    return luaz_tbl_rawset_cstr(L, L->globals, "ffi", &tv);
}
