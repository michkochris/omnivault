/******************************************************************************
- Filename:    perlz_cdef_ffi.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Tier 3 XS Module `FFI::C89` bridging Layer 0 `utility_cdef_ffi`
               into `perlz` (runtime C89 struct/union/bitfield/enum layout,
               sizeof, offsetof, and strictly bounds-checked pack/unpack).
               Pure ANSI C89, zero libdl, zero libffi, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_cdef_ffi.h"
#include "utility_cdef_ffi.h"
#include <stdlib.h>
#include <string.h>

static utility_slice_t pz_make_slice(const char *data, size_t len) {
    utility_slice_t sl;
    sl.data = data;
    sl.len = len;
    return sl;
}

static perlz_status_t pz_cdef_compile_fn(perlz_thr_t *thr, perlz_frame_t *frame) {
    utility_slice_t src;
    utility_cdef_registry_t *reg;
    char err_buf[256];
    perlz_status_t st;

    st = perlz_frame_arg_slice(frame, 0U, &src);
    if (st != PERLZ_OK) return st;

    reg = (utility_cdef_registry_t *)malloc(sizeof(utility_cdef_registry_t));
    if (!reg) {
        perlz_frame_set_error(thr, frame, "FFI::C89::_compile: out of memory");
        return PERLZ_ERR_OOM;
    }
    if (utility_cdef_init(reg) != UTILITY_SUCCESS) {
        free(reg);
        perlz_frame_set_error(thr, frame, "FFI::C89::_compile: init failed");
        return PERLZ_ERR_OOM;
    }
    err_buf[0] = '\0';
    if (utility_cdef_compile(reg, src.data ? src.data : "", src.len, err_buf, sizeof(err_buf)) != UTILITY_SUCCESS) {
        utility_cdef_destroy(reg);
        free(reg);
        perlz_frame_set_error(thr, frame, err_buf[0] ? err_buf : "FFI::C89::_compile: syntax error");
        return PERLZ_ERR_RUNTIME;
    }
    return perlz_frame_ret_opaque(thr, frame, PERLZ_CDEF_REG_TAG, reg);
}

static perlz_status_t pz_cdef_destroy_fn(perlz_thr_t *thr, perlz_frame_t *frame) {
    void *raw = NULL;
    perlz_status_t st = perlz_frame_arg_opaque(frame, 0U, PERLZ_CDEF_REG_TAG, &raw);
    if (st != PERLZ_OK) return st;
    if (raw) {
        utility_cdef_registry_t *reg = (utility_cdef_registry_t *)raw;
        utility_cdef_destroy(reg);
        free(reg);
    }
    return perlz_frame_ret_i64(thr, frame, 1);
}

static perlz_status_t pz_cdef_sizeof_fn(perlz_thr_t *thr, perlz_frame_t *frame) {
    void *raw = NULL;
    const char *sname = NULL;
    const utility_cdef_struct_t *s;
    perlz_status_t st;

    st = perlz_frame_arg_opaque(frame, 0U, PERLZ_CDEF_REG_TAG, &raw);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 1U, &sname);
    if (st != PERLZ_OK) return st;

    s = utility_cdef_find_struct((const utility_cdef_registry_t *)raw, sname);
    if (!s) {
        perlz_frame_set_error(thr, frame, "FFI::C89::_sizeof: unknown struct/union");
        return PERLZ_ERR_RUNTIME;
    }
    return perlz_frame_ret_i64(thr, frame, (utility_i64_t)s->size);
}

static perlz_status_t pz_cdef_offsetof_fn(perlz_thr_t *thr, perlz_frame_t *frame) {
    void *raw = NULL;
    const char *sname = NULL;
    const char *fname = NULL;
    const utility_cdef_struct_t *s;
    const utility_cdef_field_t *f;
    perlz_status_t st;

    st = perlz_frame_arg_opaque(frame, 0U, PERLZ_CDEF_REG_TAG, &raw);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 1U, &sname);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 2U, &fname);
    if (st != PERLZ_OK) return st;

    s = utility_cdef_find_struct((const utility_cdef_registry_t *)raw, sname);
    f = utility_cdef_find_field((const utility_cdef_registry_t *)raw, s, fname);
    if (!f) {
        perlz_frame_set_error(thr, frame, "FFI::C89::_offsetof: unknown struct or field");
        return PERLZ_ERR_RUNTIME;
    }
    return perlz_frame_ret_i64(thr, frame, (utility_i64_t)f->offset);
}

static perlz_status_t pz_cdef_enum_val_fn(perlz_thr_t *thr, perlz_frame_t *frame) {
    void *raw = NULL;
    const char *ename = NULL;
    utility_i64_t val = 0;
    perlz_status_t st;

    st = perlz_frame_arg_opaque(frame, 0U, PERLZ_CDEF_REG_TAG, &raw);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 1U, &ename);
    if (st != PERLZ_OK) return st;

    if (!utility_cdef_find_enum((const utility_cdef_registry_t *)raw, ename, &val)) {
        perlz_frame_set_error(thr, frame, "FFI::C89::_enum_val: unknown enum constant");
        return PERLZ_ERR_RUNTIME;
    }
    return perlz_frame_ret_i64(thr, frame, val);
}

static perlz_status_t pz_cdef_new_buf_fn(perlz_thr_t *thr, perlz_frame_t *frame) {
    utility_i64_t sz = 0;
    unsigned char *buf;
    perlz_status_t st;

    st = perlz_frame_arg_i64(frame, 0U, &sz);
    if (st != PERLZ_OK) return st;
    if (sz < 0 || sz > (utility_i64_t)(16 * 1024 * 1024)) {
        perlz_frame_set_error(thr, frame, "FFI::C89::_new_buf: invalid buffer size");
        return PERLZ_ERR_LIMIT;
    }
    buf = (unsigned char *)calloc((size_t)(sz > 0 ? sz : 1), 1U);
    if (!buf) return PERLZ_ERR_OOM;
    st = perlz_frame_ret_slice(thr, frame, pz_make_slice((const char *)buf, (size_t)sz));
    free(buf);
    return st;
}

static perlz_status_t pz_cdef_pack_int_fn(perlz_thr_t *thr, perlz_frame_t *frame) {
    void *raw = NULL;
    utility_slice_t buf_sl;
    const char *sname = NULL;
    const char *fname = NULL;
    utility_i64_t ival = 0;
    const utility_cdef_struct_t *s;
    const utility_cdef_field_t *f;
    unsigned char *copy;
    utility_cdef_val_t v;
    perlz_status_t st;

    st = perlz_frame_arg_opaque(frame, 0U, PERLZ_CDEF_REG_TAG, &raw);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_slice(frame, 1U, &buf_sl);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 2U, &sname);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 3U, &fname);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_i64(frame, 4U, &ival);
    if (st != PERLZ_OK) return st;

    s = utility_cdef_find_struct((const utility_cdef_registry_t *)raw, sname);
    f = utility_cdef_find_field((const utility_cdef_registry_t *)raw, s, fname);
    if (!f) {
        perlz_frame_set_error(thr, frame, "FFI::C89::_pack_int: unknown struct/field");
        return PERLZ_ERR_RUNTIME;
    }
    copy = (unsigned char *)malloc(buf_sl.len > 0U ? buf_sl.len : 1U);
    if (!copy) return PERLZ_ERR_OOM;
    if (buf_sl.len > 0U) memcpy(copy, buf_sl.data, buf_sl.len);
    memset(&v, 0, sizeof(v));
    v.kind = f->kind;
    v.u.i64 = ival;
    if (f->kind == UTILITY_GLUE_VAL_U8 || f->kind == UTILITY_GLUE_VAL_U16 ||
        f->kind == UTILITY_GLUE_VAL_U32 || f->kind == UTILITY_GLUE_VAL_U64 ||
        f->kind == UTILITY_GLUE_VAL_BOOL) {
        v.u.u64 = (utility_u64_t)ival;
    }
    if (utility_cdef_write_field(f, copy, buf_sl.len, &v) != UTILITY_SUCCESS) {
        free(copy);
        perlz_frame_set_error(thr, frame, "FFI::C89::_pack_int: out-of-bounds buffer write");
        return PERLZ_ERR_RUNTIME;
    }
    st = perlz_frame_ret_slice(thr, frame, pz_make_slice((const char *)copy, buf_sl.len));
    free(copy);
    return st;
}

static perlz_status_t pz_cdef_pack_f64_fn(perlz_thr_t *thr, perlz_frame_t *frame) {
    void *raw = NULL;
    utility_slice_t buf_sl;
    const char *sname = NULL;
    const char *fname = NULL;
    double fval = 0.0;
    const utility_cdef_struct_t *s;
    const utility_cdef_field_t *f;
    unsigned char *copy;
    utility_cdef_val_t v;
    perlz_status_t st;

    st = perlz_frame_arg_opaque(frame, 0U, PERLZ_CDEF_REG_TAG, &raw);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_slice(frame, 1U, &buf_sl);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 2U, &sname);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 3U, &fname);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_f64(frame, 4U, &fval);
    if (st != PERLZ_OK) return st;

    s = utility_cdef_find_struct((const utility_cdef_registry_t *)raw, sname);
    f = utility_cdef_find_field((const utility_cdef_registry_t *)raw, s, fname);
    if (!f) {
        perlz_frame_set_error(thr, frame, "FFI::C89::_pack_f64: unknown struct/field");
        return PERLZ_ERR_RUNTIME;
    }
    copy = (unsigned char *)malloc(buf_sl.len > 0U ? buf_sl.len : 1U);
    if (!copy) return PERLZ_ERR_OOM;
    if (buf_sl.len > 0U) memcpy(copy, buf_sl.data, buf_sl.len);
    memset(&v, 0, sizeof(v));
    v.kind = f->kind;
    v.u.f64 = fval;
    if (utility_cdef_write_field(f, copy, buf_sl.len, &v) != UTILITY_SUCCESS) {
        free(copy);
        perlz_frame_set_error(thr, frame, "FFI::C89::_pack_f64: out-of-bounds buffer write");
        return PERLZ_ERR_RUNTIME;
    }
    st = perlz_frame_ret_slice(thr, frame, pz_make_slice((const char *)copy, buf_sl.len));
    free(copy);
    return st;
}

static perlz_status_t pz_cdef_pack_bytes_fn(perlz_thr_t *thr, perlz_frame_t *frame) {
    void *raw = NULL;
    utility_slice_t buf_sl;
    const char *sname = NULL;
    const char *fname = NULL;
    utility_slice_t bytes_sl;
    const utility_cdef_struct_t *s;
    const utility_cdef_field_t *f;
    unsigned char *copy;
    perlz_status_t st;

    st = perlz_frame_arg_opaque(frame, 0U, PERLZ_CDEF_REG_TAG, &raw);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_slice(frame, 1U, &buf_sl);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 2U, &sname);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 3U, &fname);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_slice(frame, 4U, &bytes_sl);
    if (st != PERLZ_OK) return st;

    s = utility_cdef_find_struct((const utility_cdef_registry_t *)raw, sname);
    f = utility_cdef_find_field((const utility_cdef_registry_t *)raw, s, fname);
    if (!f) {
        perlz_frame_set_error(thr, frame, "FFI::C89::_pack_bytes: unknown struct/field");
        return PERLZ_ERR_RUNTIME;
    }
    copy = (unsigned char *)malloc(buf_sl.len > 0U ? buf_sl.len : 1U);
    if (!copy) return PERLZ_ERR_OOM;
    if (buf_sl.len > 0U) memcpy(copy, buf_sl.data, buf_sl.len);
    if (utility_cdef_write_bytes(f, copy, buf_sl.len, (const unsigned char *)bytes_sl.data, bytes_sl.len) != UTILITY_SUCCESS) {
        free(copy);
        perlz_frame_set_error(thr, frame, "FFI::C89::_pack_bytes: out-of-bounds byte write");
        return PERLZ_ERR_RUNTIME;
    }
    st = perlz_frame_ret_slice(thr, frame, pz_make_slice((const char *)copy, buf_sl.len));
    free(copy);
    return st;
}

static perlz_status_t pz_cdef_unpack_i64_fn(perlz_thr_t *thr, perlz_frame_t *frame) {
    void *raw = NULL;
    utility_slice_t buf_sl;
    const char *sname = NULL;
    const char *fname = NULL;
    const utility_cdef_struct_t *s;
    const utility_cdef_field_t *f;
    utility_cdef_val_t v;
    perlz_status_t st;

    st = perlz_frame_arg_opaque(frame, 0U, PERLZ_CDEF_REG_TAG, &raw);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_slice(frame, 1U, &buf_sl);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 2U, &sname);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 3U, &fname);
    if (st != PERLZ_OK) return st;

    s = utility_cdef_find_struct((const utility_cdef_registry_t *)raw, sname);
    f = utility_cdef_find_field((const utility_cdef_registry_t *)raw, s, fname);
    if (!f || utility_cdef_read_field(f, (const unsigned char *)buf_sl.data, buf_sl.len, &v) != UTILITY_SUCCESS) {
        perlz_frame_set_error(thr, frame, "FFI::C89::_unpack_i64: out-of-bounds or unknown field");
        return PERLZ_ERR_RUNTIME;
    }
    if (f->is_bitfield != 0U && f->is_signed == 0U) {
        return perlz_frame_ret_i64(thr, frame, (utility_i64_t)v.u.u64);
    }
    if (f->kind == UTILITY_GLUE_VAL_U8 || f->kind == UTILITY_GLUE_VAL_U16 ||
        f->kind == UTILITY_GLUE_VAL_U32 || f->kind == UTILITY_GLUE_VAL_U64 ||
        f->kind == UTILITY_GLUE_VAL_BOOL) {
        return perlz_frame_ret_i64(thr, frame, (utility_i64_t)v.u.u64);
    }
    return perlz_frame_ret_i64(thr, frame, v.u.i64);
}

static perlz_status_t pz_cdef_unpack_f64_fn(perlz_thr_t *thr, perlz_frame_t *frame) {
    void *raw = NULL;
    utility_slice_t buf_sl;
    const char *sname = NULL;
    const char *fname = NULL;
    const utility_cdef_struct_t *s;
    const utility_cdef_field_t *f;
    utility_cdef_val_t v;
    perlz_status_t st;

    st = perlz_frame_arg_opaque(frame, 0U, PERLZ_CDEF_REG_TAG, &raw);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_slice(frame, 1U, &buf_sl);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 2U, &sname);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 3U, &fname);
    if (st != PERLZ_OK) return st;

    s = utility_cdef_find_struct((const utility_cdef_registry_t *)raw, sname);
    f = utility_cdef_find_field((const utility_cdef_registry_t *)raw, s, fname);
    if (!f || utility_cdef_read_field(f, (const unsigned char *)buf_sl.data, buf_sl.len, &v) != UTILITY_SUCCESS) {
        perlz_frame_set_error(thr, frame, "FFI::C89::_unpack_f64: out-of-bounds or unknown field");
        return PERLZ_ERR_RUNTIME;
    }
    return perlz_frame_ret_f64(thr, frame, v.u.f64);
}

static perlz_status_t pz_cdef_unpack_bytes_fn(perlz_thr_t *thr, perlz_frame_t *frame) {
    void *raw = NULL;
    utility_slice_t buf_sl;
    const char *sname = NULL;
    const char *fname = NULL;
    const utility_cdef_struct_t *s;
    const utility_cdef_field_t *f;
    unsigned char *out;
    size_t written = 0U;
    perlz_status_t st;

    st = perlz_frame_arg_opaque(frame, 0U, PERLZ_CDEF_REG_TAG, &raw);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_slice(frame, 1U, &buf_sl);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 2U, &sname);
    if (st != PERLZ_OK) return st;
    st = perlz_frame_arg_cstr(thr, frame, 3U, &fname);
    if (st != PERLZ_OK) return st;

    s = utility_cdef_find_struct((const utility_cdef_registry_t *)raw, sname);
    f = utility_cdef_find_field((const utility_cdef_registry_t *)raw, s, fname);
    if (!f || f->size == 0U) {
        perlz_frame_set_error(thr, frame, "FFI::C89::_unpack_bytes: unknown struct/field");
        return PERLZ_ERR_RUNTIME;
    }
    out = (unsigned char *)malloc((size_t)f->size);
    if (!out) return PERLZ_ERR_OOM;
    if (utility_cdef_read_bytes(f, (const unsigned char *)buf_sl.data, buf_sl.len,
                                out, (size_t)f->size, &written) != UTILITY_SUCCESS) {
        free(out);
        perlz_frame_set_error(thr, frame, "FFI::C89::_unpack_bytes: out-of-bounds read");
        return PERLZ_ERR_RUNTIME;
    }
    st = perlz_frame_ret_slice(thr, frame, pz_make_slice((const char *)out, written));
    free(out);
    return st;
}

static const perlz_xs_fn_t pz_cdef_fns[12] = {
    { "FFI::C89::_compile",      pz_cdef_compile_fn,      1U, 1U },
    { "FFI::C89::_destroy",      pz_cdef_destroy_fn,      1U, 1U },
    { "FFI::C89::_sizeof",       pz_cdef_sizeof_fn,       2U, 2U },
    { "FFI::C89::_offsetof",     pz_cdef_offsetof_fn,     3U, 3U },
    { "FFI::C89::_enum_val",     pz_cdef_enum_val_fn,     2U, 2U },
    { "FFI::C89::_new_buf",      pz_cdef_new_buf_fn,      1U, 1U },
    { "FFI::C89::_pack_int",     pz_cdef_pack_int_fn,     5U, 5U },
    { "FFI::C89::_pack_f64",     pz_cdef_pack_f64_fn,     5U, 5U },
    { "FFI::C89::_pack_bytes",   pz_cdef_pack_bytes_fn,   5U, 5U },
    { "FFI::C89::_unpack_i64",   pz_cdef_unpack_i64_fn,   4U, 4U },
    { "FFI::C89::_unpack_f64",   pz_cdef_unpack_f64_fn,   4U, 4U },
    { "FFI::C89::_unpack_bytes", pz_cdef_unpack_bytes_fn, 4U, 4U }
};

PERLZ_API const perlz_xs_module_desc_t perlz_xs_mod_FFIC89_desc_v1 = {
    PERLZ_XS_ABI_MAGIC,
    PERLZ_XS_ABI_VERSION_1,
    (utility_u32_t)sizeof(perlz_xs_module_desc_t),
    "FFI::C89",
    pz_cdef_fns,
    12U,
    NULL,
    NULL
};
