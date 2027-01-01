/******************************************************************************
- Filename:    luaz_dynaloader_posix.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: STAGE-2 ONLY POSIX Dynamic `.so` Loader & Pure-C89 `ffi.C.*`
               Direct Call Bridge for `luaz-dynamic`.
               - Strictly uses `RTLD_NOW | RTLD_LOCAL`.
               - Strictly uses pedantic-clean `memcpy` for `dlsym` extraction.
               - Rejects bad ABI magic/version/struct_size and immediately
                 calls `dlclose()` without leaking handles.
               - Teardown runs reverse-order `fini_fn` BEFORE `dlclose()`.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "luaz_dynaloader_posix.h"
#include "luaz_internal.h"
#include "luaz_value_core.h"
#include "luaz_table_store.h"
#include "luaz_cdef_bridge.h"
#include "utility_cdef_direct_call.h"
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

static void lz_posix_dlclose(void *handle) {
    utility_cdef_dl_close(handle);
}

luaz_status_t luaz_load_so_module(luaz_state_t *L, const char *so_path) {
    void *handle = NULL;
    void *raw_sym = NULL;
    const luaz_module_desc_t *desc = NULL;
    char err_buf[256];
    utility_glue_status_t gsc;
    luaz_status_t rc;

    if (!L || !so_path || so_path[0] == '\0') {
        if (L) luaz_state_set_error(L, "dl.load_so: invalid path");
        return LUAZ_ERR_INVALID;
    }

    err_buf[0] = '\0';
    gsc = utility_cdef_dl_open(so_path, &handle, err_buf, sizeof(err_buf));
    if (gsc != UTILITY_GLUE_OK || !handle) {
        luaz_state_set_error(L, err_buf[0] ? err_buf : "dl.load_so: dlopen failed");
        return LUAZ_ERR_RUNTIME;
    }

    gsc = utility_cdef_dl_sym(handle, "luaz_module_desc_v1", &raw_sym, err_buf, sizeof(err_buf));
    if (gsc != UTILITY_GLUE_OK || !raw_sym) {
        utility_cdef_dl_close(handle);
        luaz_state_set_error(L, "dl.load_so: missing luaz_module_desc_v1 symbol");
        return LUAZ_ERR_ABI;
    }

    desc = (const luaz_module_desc_t *)raw_sym;
    rc = luaz_validate_module_desc(desc);
    if (rc != LUAZ_OK) {
        utility_cdef_dl_close(handle);
        luaz_state_set_error(L, "dl.load_so: invalid module ABI descriptor (magic/version/size)");
        return rc;
    }

    rc = luaz_register_module(L, desc);
    if (rc != LUAZ_OK) {
        utility_cdef_dl_close(handle);
        return rc;
    }

    rc = luaz_state_track_dl_handle(L, handle, lz_posix_dlclose);
    if (rc != LUAZ_OK) {
        utility_cdef_dl_close(handle);
        luaz_state_set_error(L, "dl.load_so: max dynamic handles exceeded");
        return rc;
    }

    return LUAZ_OK;
}

/* dl.load_so(path) -> true */
static luaz_status_t lz_dl_load_so(luaz_state_t *L) {
    const char *path = NULL;
    luaz_status_t rc;
    if (luaz_gettop(L) != 1) {
        luaz_state_set_error(L, "dl.load_so: expected 1 argument (so_path)");
        return LUAZ_ERR_ARITY;
    }
    rc = luaz_to_cstr(L, 1, &path);
    if (rc != LUAZ_OK) return rc;
    rc = luaz_load_so_module(L, path);
    if (rc != LUAZ_OK) return rc;
    return luaz_push_bool(L, 1);
}

/* ffi.load(path) -> opaque lib handle */
static luaz_status_t lz_ffi_load(luaz_state_t *L) {
    const char *path = NULL;
    void *handle = NULL;
    char err_buf[256];
    utility_glue_status_t gsc;
    luaz_status_t rc;

    if (luaz_gettop(L) != 1) {
        luaz_state_set_error(L, "ffi.load: expected 1 argument (so_path)");
        return LUAZ_ERR_ARITY;
    }
    rc = luaz_to_cstr(L, 1, &path);
    if (rc != LUAZ_OK) return rc;

    err_buf[0] = '\0';
    gsc = utility_cdef_dl_open(path, &handle, err_buf, sizeof(err_buf));
    if (gsc != UTILITY_GLUE_OK || !handle) {
        luaz_state_set_error(L, err_buf[0] ? err_buf : "ffi.load: dlopen failed");
        return LUAZ_ERR_RUNTIME;
    }
    rc = luaz_state_track_dl_handle(L, handle, lz_posix_dlclose);
    if (rc != LUAZ_OK) {
        utility_cdef_dl_close(handle);
        luaz_state_set_error(L, "ffi.load: max dynamic handles exceeded");
        return rc;
    }
    return luaz_push_opaque(L, LUAZ_FFI_LIB_TAG, handle);
}

/* Convert Lua stack arg at stack_idx into utility_cdef_val_t */
static luaz_status_t lz_arg_to_cdef_val(
    luaz_state_t *L,
    int stack_idx,
    utility_u32_t expected_kind,
    utility_cdef_val_t *out_val
) {
    luaz_type_t tp = luaz_type(L, stack_idx);
    memset(out_val, 0, sizeof(*out_val));

    if (tp == LUAZ_TNIL) {
        out_val->kind = UTILITY_GLUE_VAL_PTR;
        out_val->u.ptr = NULL;
        return LUAZ_OK;
    }
    if (expected_kind == UTILITY_GLUE_VAL_CSTR) {
        utility_slice_t sl;
        if (tp != LUAZ_TSTRING) {
            luaz_state_set_error(L, "ffi.call: expected string for CSTR parameter");
            return LUAZ_ERR_TYPE;
        }
        if (luaz_to_slice(L, stack_idx, &sl) != LUAZ_OK) return LUAZ_ERR_TYPE;
        out_val->kind = UTILITY_GLUE_VAL_CSTR;
        out_val->u.slice = sl;
        return LUAZ_OK;
    }
    if (expected_kind == UTILITY_GLUE_VAL_PTR || expected_kind == UTILITY_GLUE_VAL_OPAQUE) {
        if (tp == LUAZ_TOPAQUE) {
            void *p = NULL;
            if (luaz_to_opaque(L, stack_idx, 0UL, &p) != LUAZ_OK) return LUAZ_ERR_TYPE;
            out_val->kind = UTILITY_GLUE_VAL_PTR;
            out_val->u.ptr = p;
            return LUAZ_OK;
        }
        if (tp == LUAZ_TSTRING) {
            utility_slice_t sl;
            if (luaz_to_slice(L, stack_idx, &sl) != LUAZ_OK) return LUAZ_ERR_TYPE;
            out_val->kind = UTILITY_GLUE_VAL_SLICE;
            out_val->u.slice = sl;
            return LUAZ_OK;
        }
        luaz_state_set_error(L, "ffi.call: expected pointer/opaque/nil/string for pointer parameter");
        return LUAZ_ERR_TYPE;
    }
    if (expected_kind == UTILITY_GLUE_VAL_F64 || expected_kind == UTILITY_GLUE_VAL_F32) {
        double d = 0.0;
        if (luaz_to_f64(L, stack_idx, &d) != LUAZ_OK) return LUAZ_ERR_TYPE;
        out_val->kind = UTILITY_GLUE_VAL_F64;
        out_val->u.f64 = d;
        return LUAZ_OK;
    }
    if (tp == LUAZ_TBOOL) {
        int b = 0;
        if (luaz_to_bool(L, stack_idx, &b) != LUAZ_OK) return LUAZ_ERR_TYPE;
        out_val->kind = UTILITY_GLUE_VAL_I64;
        out_val->u.i64 = b ? 1 : 0;
        return LUAZ_OK;
    }
    if (tp == LUAZ_TFLOAT) {
        double d = 0.0;
        if (luaz_to_f64(L, stack_idx, &d) != LUAZ_OK) return LUAZ_ERR_TYPE;
        out_val->kind = UTILITY_GLUE_VAL_F64;
        out_val->u.f64 = d;
        return LUAZ_OK;
    }
    {
        utility_i64_t iv = 0;
        if (luaz_to_i64(L, stack_idx, &iv) != LUAZ_OK) {
            luaz_state_set_error(L, "ffi.call: expected integer parameter");
            return LUAZ_ERR_TYPE;
        }
        out_val->kind = UTILITY_GLUE_VAL_I64;
        out_val->u.i64 = iv;
        return LUAZ_OK;
    }
}

/* ffi.call(lib_or_nil, fn_name, ...) */
static luaz_status_t lz_ffi_call(luaz_state_t *L) {
    int top = luaz_gettop(L);
    void *lib_handle = NULL;
    void *default_handle = NULL;
    const char *fn_name = NULL;
    utility_cdef_registry_t *reg;
    const utility_cdef_func_t *fn;
    void *raw_sym = NULL;
    utility_cdef_val_t cargs[UTILITY_CDEF_DIRECT_MAX_ARGS];
    utility_cdef_val_t cret;
    utility_u32_t nargs;
    utility_u32_t i;
    char err_buf[256];
    utility_glue_status_t gsc;
    luaz_status_t rc;

    if (top < 2) {
        luaz_state_set_error(L, "ffi.call: expected (lib_or_nil, fn_name, ...)");
        return LUAZ_ERR_ARITY;
    }

    if (luaz_type(L, 1) == LUAZ_TNIL) {
        err_buf[0] = '\0';
        gsc = utility_cdef_dl_open(NULL, &default_handle, err_buf, sizeof(err_buf));
        if (gsc != UTILITY_GLUE_OK || !default_handle) {
            luaz_state_set_error(L, err_buf[0] ? err_buf : "ffi.call: failed to open default process symbols");
            return LUAZ_ERR_RUNTIME;
        }
        lib_handle = default_handle;
    } else {
        rc = luaz_to_opaque(L, 1, LUAZ_FFI_LIB_TAG, &lib_handle);
        if (rc != LUAZ_OK || !lib_handle) {
            luaz_state_set_error(L, "ffi.call: arg 1 must be nil or handle from ffi.load()");
            return LUAZ_ERR_OPAQUE;
        }
    }

    rc = luaz_to_cstr(L, 2, &fn_name);
    if (rc != LUAZ_OK || !fn_name) {
        if (default_handle) utility_cdef_dl_close(default_handle);
        return LUAZ_ERR_TYPE;
    }

    reg = luaz_get_state_cdef_reg(L);
    if (!reg) {
        if (default_handle) utility_cdef_dl_close(default_handle);
        luaz_state_set_error(L, "ffi.call: ffi.cdef registry not initialized");
        return LUAZ_ERR_RUNTIME;
    }

    fn = utility_cdef_find_func(reg, fn_name);
    if (!fn) {
        if (default_handle) utility_cdef_dl_close(default_handle);
        luaz_state_set_error(L, "ffi.call: function not declared in ffi.cdef");
        return LUAZ_ERR_RUNTIME;
    }

    nargs = (utility_u32_t)(top - 2);
    if (fn->is_variadic || fn->has_struct_by_value || fn->param_count > UTILITY_CDEF_DIRECT_MAX_ARGS) {
        if (default_handle) utility_cdef_dl_close(default_handle);
        luaz_state_set_error(L, "UTILITY_GLUE_ERR_UNSUPPORTED_SIG");
        return LUAZ_ERR_RUNTIME;
    }
    if (nargs != fn->param_count) {
        if (default_handle) utility_cdef_dl_close(default_handle);
        luaz_state_set_error(L, "ffi.call: arity mismatch");
        return LUAZ_ERR_ARITY;
    }

    for (i = 0U; i < nargs; i++) {
        rc = lz_arg_to_cdef_val(L, (int)(3U + i), fn->param_kinds[i], &cargs[i]);
        if (rc != LUAZ_OK) {
            if (default_handle) utility_cdef_dl_close(default_handle);
            return rc;
        }
    }

    err_buf[0] = '\0';
    gsc = utility_cdef_dl_sym(lib_handle, fn_name, &raw_sym, err_buf, sizeof(err_buf));
    if (gsc != UTILITY_GLUE_OK || !raw_sym) {
        if (default_handle) utility_cdef_dl_close(default_handle);
        luaz_state_set_error(L, err_buf[0] ? err_buf : "ffi.call: symbol not found");
        return LUAZ_ERR_RUNTIME;
    }

    err_buf[0] = '\0';
    memset(&cret, 0, sizeof(cret));
    gsc = utility_cdef_direct_call(fn, raw_sym, cargs, nargs, &cret, err_buf, sizeof(err_buf));
    if (default_handle) utility_cdef_dl_close(default_handle);

    if (gsc != UTILITY_GLUE_OK) {
        if (gsc == UTILITY_GLUE_ERR_UNSUPPORTED_SIG) {
            luaz_state_set_error(L, "UTILITY_GLUE_ERR_UNSUPPORTED_SIG");
        } else if (gsc == UTILITY_GLUE_ERR_NUL_BYTE) {
            luaz_state_set_error(L, "UTILITY_GLUE_ERR_NUL_BYTE");
        } else {
            luaz_state_set_error(L, err_buf[0] ? err_buf : "ffi.call failed");
        }
        return LUAZ_ERR_RUNTIME;
    }

    switch (cret.kind) {
        case UTILITY_GLUE_VAL_VOID:
            return LUAZ_OK;
        case UTILITY_GLUE_VAL_I64:
            return luaz_push_i64(L, cret.u.i64);
        case UTILITY_GLUE_VAL_U64:
            return luaz_push_i64(L, (utility_i64_t)cret.u.u64);
        case UTILITY_GLUE_VAL_F64:
            return luaz_push_f64(L, cret.u.f64);
        case UTILITY_GLUE_VAL_CSTR:
            if (!cret.u.slice.data) return luaz_push_nil(L);
            return luaz_push_slice(L, cret.u.slice);
        case UTILITY_GLUE_VAL_PTR:
            if (!cret.u.ptr) return luaz_push_nil(L);
            return luaz_push_opaque(L, 0UL, cret.u.ptr);
        default:
            return luaz_push_nil(L);
    }
}

/* Helper: shared direct-call execution given lib_handle (or NULL for process), fn_name, and stack arg base */
static luaz_status_t lz_ffi_invoke_common(
    luaz_state_t *L,
    void *lib_handle,
    const char *fn_name,
    int first_arg_idx,
    int top
) {
    void *default_handle = NULL;
    utility_cdef_registry_t *reg;
    const utility_cdef_func_t *fn;
    void *raw_sym = NULL;
    utility_cdef_val_t cargs[UTILITY_CDEF_DIRECT_MAX_ARGS];
    utility_cdef_val_t cret;
    utility_u32_t nargs;
    utility_u32_t i;
    char err_buf[256];
    utility_glue_status_t gsc;
    luaz_status_t rc;

    if (!lib_handle) {
        err_buf[0] = '\0';
        gsc = utility_cdef_dl_open(NULL, &default_handle, err_buf, sizeof(err_buf));
        if (gsc != UTILITY_GLUE_OK || !default_handle) {
            luaz_state_set_error(L, err_buf[0] ? err_buf : "ffi.C: failed to open default process symbols");
            return LUAZ_ERR_RUNTIME;
        }
        lib_handle = default_handle;
    }

    reg = luaz_get_state_cdef_reg(L);
    if (!reg) {
        if (default_handle) utility_cdef_dl_close(default_handle);
        luaz_state_set_error(L, "ffi.C: ffi.cdef registry not initialized");
        return LUAZ_ERR_RUNTIME;
    }

    fn = utility_cdef_find_func(reg, fn_name);
    if (!fn) {
        if (default_handle) utility_cdef_dl_close(default_handle);
        luaz_state_set_error(L, "ffi.C: function not declared in ffi.cdef");
        return LUAZ_ERR_RUNTIME;
    }

    nargs = (top >= first_arg_idx) ? (utility_u32_t)(top - first_arg_idx + 1) : 0U;
    if (fn->is_variadic || fn->has_struct_by_value || fn->param_count > UTILITY_CDEF_DIRECT_MAX_ARGS) {
        if (default_handle) utility_cdef_dl_close(default_handle);
        luaz_state_set_error(L, "UTILITY_GLUE_ERR_UNSUPPORTED_SIG");
        return LUAZ_ERR_RUNTIME;
    }
    if (nargs != fn->param_count) {
        if (default_handle) utility_cdef_dl_close(default_handle);
        luaz_state_set_error(L, "ffi.C: arity mismatch");
        return LUAZ_ERR_ARITY;
    }

    for (i = 0U; i < nargs; i++) {
        rc = lz_arg_to_cdef_val(L, first_arg_idx + (int)i, fn->param_kinds[i], &cargs[i]);
        if (rc != LUAZ_OK) {
            if (default_handle) utility_cdef_dl_close(default_handle);
            return rc;
        }
    }

    err_buf[0] = '\0';
    gsc = utility_cdef_dl_sym(lib_handle, fn_name, &raw_sym, err_buf, sizeof(err_buf));
    if (gsc != UTILITY_GLUE_OK || !raw_sym) {
        if (default_handle) utility_cdef_dl_close(default_handle);
        luaz_state_set_error(L, err_buf[0] ? err_buf : "ffi.C: symbol not found");
        return LUAZ_ERR_RUNTIME;
    }

    err_buf[0] = '\0';
    memset(&cret, 0, sizeof(cret));
    gsc = utility_cdef_direct_call(fn, raw_sym, cargs, nargs, &cret, err_buf, sizeof(err_buf));
    if (default_handle) utility_cdef_dl_close(default_handle);

    if (gsc != UTILITY_GLUE_OK) {
        if (gsc == UTILITY_GLUE_ERR_UNSUPPORTED_SIG) {
            luaz_state_set_error(L, "UTILITY_GLUE_ERR_UNSUPPORTED_SIG");
        } else if (gsc == UTILITY_GLUE_ERR_NUL_BYTE) {
            luaz_state_set_error(L, "UTILITY_GLUE_ERR_NUL_BYTE");
        } else {
            luaz_state_set_error(L, err_buf[0] ? err_buf : "ffi.C call failed");
        }
        return LUAZ_ERR_RUNTIME;
    }

    switch (cret.kind) {
        case UTILITY_GLUE_VAL_VOID:
            return LUAZ_OK;
        case UTILITY_GLUE_VAL_I64:
            return luaz_push_i64(L, cret.u.i64);
        case UTILITY_GLUE_VAL_U64:
            return luaz_push_i64(L, (utility_i64_t)cret.u.u64);
        case UTILITY_GLUE_VAL_F64:
            return luaz_push_f64(L, cret.u.f64);
        case UTILITY_GLUE_VAL_CSTR:
            if (!cret.u.slice.data) return luaz_push_nil(L);
            return luaz_push_slice(L, cret.u.slice);
        case UTILITY_GLUE_VAL_PTR:
            if (!cret.u.ptr) return luaz_push_nil(L);
            return luaz_push_opaque(L, 0UL, cret.u.ptr);
        default:
            return luaz_push_nil(L);
    }
}

/* __call metamethod on callable proxy table { __fn = "name", __lib = opaque_or_nil } */
static luaz_status_t lz_ffi_proxy_call(luaz_state_t *L) {
    int top = luaz_gettop(L);
    luaz_val_t fn_v;
    luaz_val_t lib_v;
    void *lib_h = NULL;
    luaz_frame_t *fr;
    luaz_val_t self_v;

    if (top < 1 || L->frame_count == 0U) return LUAZ_ERR_ARITY;
    fr = &L->frames[L->frame_count - 1U];
    self_v = L->stack[fr->base];
    if (self_v.type != LUAZ_TTABLE || !self_v.u.tbl) return LUAZ_ERR_TYPE;

    fn_v = luaz_tbl_rawget_cstr(self_v.u.tbl, "__fn");
    if (fn_v.type != LUAZ_TSTRING || !fn_v.u.str) {
        luaz_state_set_error(L, "ffi.C proxy missing __fn");
        return LUAZ_ERR_RUNTIME;
    }
    lib_v = luaz_tbl_rawget_cstr(self_v.u.tbl, "__lib");
    if (lib_v.type == LUAZ_TOPAQUE) {
        lib_h = lib_v.u.opq.ptr;
    }
    return lz_ffi_invoke_common(L, lib_h, fn_v.u.str->data, 2, top);
}

/* __index metamethod on ffi.C (returns callable proxy table for ffi.C.<name>(...)) */
static luaz_status_t lz_ffi_c_index(luaz_state_t *L) {
    const char *key = NULL;
    luaz_table_t *proxy;
    luaz_table_t *mt;
    luaz_val_t v;
    luaz_str_t *ks;
    luaz_status_t rc;

    if (luaz_gettop(L) < 2) return LUAZ_ERR_ARITY;
    rc = luaz_to_cstr(L, 2, &key);
    if (rc != LUAZ_OK || !key) return LUAZ_ERR_TYPE;

    proxy = luaz_tbl_new(L);
    mt = luaz_tbl_new(L);
    ks = luaz_str_new(L, key, strlen(key));
    if (!proxy || !mt || !ks) return LUAZ_ERR_OOM;

    v.type = LUAZ_TSTRING;
    v.u.str = ks;
    if (luaz_tbl_rawset_cstr(L, proxy, "__fn", &v) != LUAZ_OK) return LUAZ_ERR_OOM;

    v.type = LUAZ_TCFUNC;
    v.u.cfunc = lz_ffi_proxy_call;
    if (luaz_tbl_rawset_cstr(L, mt, "__call", &v) != LUAZ_OK) return LUAZ_ERR_OOM;
    proxy->metatable = mt;

    if (L->top >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
    L->stack[L->top].type = LUAZ_TTABLE;
    L->stack[L->top].u.tbl = proxy;
    L->top++;
    return LUAZ_OK;
}

luaz_status_t luaz_register_dynamic_libs(luaz_state_t *L) {
    luaz_val_t ffi_v;
    luaz_table_t *dl_tbl;
    luaz_table_t *ffi_tbl = NULL;
    luaz_table_t *ffi_c_tbl;
    luaz_table_t *ffi_c_mt;
    luaz_val_t v;

    if (!L || !L->globals) return LUAZ_ERR_INVALID;

    /* 1. Register `dl` table with `dl.load_so` */
    dl_tbl = luaz_tbl_new(L);
    if (!dl_tbl) return LUAZ_ERR_OOM;

    v.type = LUAZ_TCFUNC;
    v.u.cfunc = lz_dl_load_so;
    if (luaz_tbl_rawset_cstr(L, dl_tbl, "load_so", &v) != LUAZ_OK) return LUAZ_ERR_OOM;

    v.type = LUAZ_TTABLE;
    v.u.tbl = dl_tbl;
    if (luaz_tbl_rawset_cstr(L, L->globals, "dl", &v) != LUAZ_OK) return LUAZ_ERR_OOM;

    /* 2. Extend existing `ffi` table with `ffi.load`, `ffi.call`, and `ffi.C` */
    ffi_v = luaz_tbl_rawget_cstr(L->globals, "ffi");
    if (ffi_v.type == LUAZ_TTABLE) {
        ffi_tbl = ffi_v.u.tbl;
    } else {
        if (luaz_register_cdef_lib(L) != LUAZ_OK) return LUAZ_ERR_OOM;
        ffi_v = luaz_tbl_rawget_cstr(L->globals, "ffi");
        if (ffi_v.type == LUAZ_TTABLE) {
            ffi_tbl = ffi_v.u.tbl;
        }
    }
    if (!ffi_tbl) return LUAZ_ERR_OOM;

    v.type = LUAZ_TCFUNC;
    v.u.cfunc = lz_ffi_load;
    if (luaz_tbl_rawset_cstr(L, ffi_tbl, "load", &v) != LUAZ_OK) return LUAZ_ERR_OOM;

    v.type = LUAZ_TCFUNC;
    v.u.cfunc = lz_ffi_call;
    if (luaz_tbl_rawset_cstr(L, ffi_tbl, "call", &v) != LUAZ_OK) return LUAZ_ERR_OOM;

    /* 3. Attach `ffi.C` table with __index -> callable proxy table (__call) */
    ffi_c_tbl = luaz_tbl_new(L);
    ffi_c_mt = luaz_tbl_new(L);
    if (!ffi_c_tbl || !ffi_c_mt) return LUAZ_ERR_OOM;

    v.type = LUAZ_TCFUNC;
    v.u.cfunc = lz_ffi_c_index;
    if (luaz_tbl_rawset_cstr(L, ffi_c_mt, "__index", &v) != LUAZ_OK) return LUAZ_ERR_OOM;
    ffi_c_tbl->metatable = ffi_c_mt;

    v.type = LUAZ_TTABLE;
    v.u.tbl = ffi_c_tbl;
    if (luaz_tbl_rawset_cstr(L, ffi_tbl, "C", &v) != LUAZ_OK) return LUAZ_ERR_OOM;

    return LUAZ_OK;
}
