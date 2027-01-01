/******************************************************************************
- Filename:    utility_cdef_direct_call.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: STAGE-2 ONLY Clean-Room Pure-C89 Direct Call Engine (`ffi.C.*`).
               - Uses POSIX `dlopen(path, RTLD_NOW | RTLD_LOCAL)` exclusively.
               - Uses ISO-C89 pedantic-clean `memcpy(&fn, &raw_sym, sizeof(fn))`.
               - Compact exact typed dispatch switch (0-6 args, zero UB/punning).
               - Rejects variadics, by-value structs, >6 args, and unlisted
                 signatures with UTILITY_GLUE_ERR_UNSUPPORTED_SIG.
               - Rejects embedded NUL in CSTR args with UTILITY_GLUE_ERR_NUL_BYTE.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_cdef_direct_call.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void dc_set_err(char *buf, size_t cap, const char *msg) {
    size_t n;
    if (!buf || cap == 0U) return;
    if (!msg) { buf[0] = '\0'; return; }
    n = strlen(msg);
    if (n >= cap) n = cap - 1U;
    if (n > 0U) memcpy(buf, msg, n);
    buf[n] = '\0';
}

static volatile int s_dc_dl_lock = 0;

static void dc_dl_lock(void) {
    while (__atomic_exchange_n(&s_dc_dl_lock, 1, __ATOMIC_ACQUIRE) != 0) {
        /* spin briefly on cold dlopen/dlsym/dlclose path */
    }
}

static void dc_dl_unlock(void) {
    __atomic_store_n(&s_dc_dl_lock, 0, __ATOMIC_RELEASE);
}

utility_glue_status_t utility_cdef_dl_open(
    const char *so_path,
    void **out_handle,
    char *err_buf,
    size_t err_cap
) {
    void *h;
    if (!out_handle) return UTILITY_GLUE_ERR_INVALID;
    *out_handle = NULL;
    dc_dl_lock();
    h = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        const char *e = dlerror();
        dc_set_err(err_buf, err_cap, e ? e : "dlopen failed");
        dc_dl_unlock();
        return UTILITY_GLUE_ERR_DLOPEN;
    }
    dc_dl_unlock();
    *out_handle = h;
    return UTILITY_GLUE_OK;
}

void utility_cdef_dl_close(void *handle) {
    if (handle) {
        dc_dl_lock();
        (void)dlclose(handle);
        dc_dl_unlock();
    }
}

utility_glue_status_t utility_cdef_dl_sym(
    void *handle,
    const char *sym_name,
    void **out_sym,
    char *err_buf,
    size_t err_cap
) {
    void *sym;
    const char *e;
    if (!sym_name || !out_sym) return UTILITY_GLUE_ERR_INVALID;
    *out_sym = NULL;
    dc_dl_lock();
    (void)dlerror();
    sym = dlsym(handle, sym_name);
    e = dlerror();
    if (e != NULL || sym == NULL) {
        dc_set_err(err_buf, err_cap, e ? e : "symbol not found");
        dc_dl_unlock();
        return UTILITY_GLUE_ERR_NOT_FOUND;
    }
    dc_dl_unlock();
    *out_sym = sym;
    return UTILITY_GLUE_OK;
}

/* ============================================================================
 * Compact Exact ABI Category Encoding (4 bits per slot: ret + 6 args + argc)
 * Zero mismatched-width casts (i32 vs i64 vs f64 vs ptr/cstr stay distinct).
 * ============================================================================ */
#define DC_VOID ((utility_u64_t)0UL)
#define DC_I32  ((utility_u64_t)1UL)
#define DC_U32  ((utility_u64_t)2UL)
#define DC_I64  ((utility_u64_t)3UL)
#define DC_U64  ((utility_u64_t)4UL)
#define DC_F64  ((utility_u64_t)5UL)
#define DC_PTR  ((utility_u64_t)6UL)
#define DC_CSTR ((utility_u64_t)7UL)
#define DC_BAD  ((utility_u64_t)15UL)

#define DC_SIG0(r) \
    (((utility_u64_t)(r)) | ((utility_u64_t)0UL << 4))
#define DC_SIG1(r,a0) \
    (((utility_u64_t)(r)) | ((utility_u64_t)1UL << 4) | ((utility_u64_t)(a0) << 8))
#define DC_SIG2(r,a0,a1) \
    (((utility_u64_t)(r)) | ((utility_u64_t)2UL << 4) | ((utility_u64_t)(a0) << 8) | ((utility_u64_t)(a1) << 12))
#define DC_SIG3(r,a0,a1,a2) \
    (((utility_u64_t)(r)) | ((utility_u64_t)3UL << 4) | ((utility_u64_t)(a0) << 8) | ((utility_u64_t)(a1) << 12) | ((utility_u64_t)(a2) << 16))
#define DC_SIG4(r,a0,a1,a2,a3) \
    (((utility_u64_t)(r)) | ((utility_u64_t)4UL << 4) | ((utility_u64_t)(a0) << 8) | ((utility_u64_t)(a1) << 12) | ((utility_u64_t)(a2) << 16) | ((utility_u64_t)(a3) << 20))
#define DC_SIG5(r,a0,a1,a2,a3,a4) \
    (((utility_u64_t)(r)) | ((utility_u64_t)5UL << 4) | ((utility_u64_t)(a0) << 8) | ((utility_u64_t)(a1) << 12) | ((utility_u64_t)(a2) << 16) | ((utility_u64_t)(a3) << 20) | ((utility_u64_t)(a4) << 24))
#define DC_SIG6(r,a0,a1,a2,a3,a4,a5) \
    (((utility_u64_t)(r)) | ((utility_u64_t)6UL << 4) | ((utility_u64_t)(a0) << 8) | ((utility_u64_t)(a1) << 12) | ((utility_u64_t)(a2) << 16) | ((utility_u64_t)(a3) << 20) | ((utility_u64_t)(a4) << 24) | ((utility_u64_t)(a5) << 28))

static utility_u64_t dc_map_kind(utility_u32_t k, int is_ret) {
    switch (k) {
        case UTILITY_GLUE_VAL_VOID:
            return is_ret ? DC_VOID : DC_BAD;
        case UTILITY_GLUE_VAL_BOOL:
        case UTILITY_GLUE_VAL_I8:
        case UTILITY_GLUE_VAL_I16:
        case UTILITY_GLUE_VAL_I32:
        case UTILITY_GLUE_VAL_ENUM:
            return DC_I32;
        case UTILITY_GLUE_VAL_U8:
        case UTILITY_GLUE_VAL_U16:
        case UTILITY_GLUE_VAL_U32:
            return DC_U32;
        case UTILITY_GLUE_VAL_I64:
            return DC_I64;
        case UTILITY_GLUE_VAL_U64:
            return DC_U64;
        case UTILITY_GLUE_VAL_F64:
            return DC_F64;
        case UTILITY_GLUE_VAL_PTR:
        case UTILITY_GLUE_VAL_OPAQUE:
            return DC_PTR;
        case UTILITY_GLUE_VAL_CSTR:
            return DC_CSTR;
        default:
            return DC_BAD;
    }
}

static utility_i32_t dc_as_i32(const utility_cdef_val_t *v) {
    if (v->kind == UTILITY_GLUE_VAL_F64) return (utility_i32_t)v->u.f64;
    if (v->kind == UTILITY_GLUE_VAL_U64) return (utility_i32_t)v->u.u64;
    return (utility_i32_t)v->u.i64;
}

static utility_u32_t dc_as_u32(const utility_cdef_val_t *v) {
    if (v->kind == UTILITY_GLUE_VAL_F64) return (utility_u32_t)v->u.f64;
    if (v->kind == UTILITY_GLUE_VAL_U64) return (utility_u32_t)v->u.u64;
    return (utility_u32_t)v->u.i64;
}

static utility_i64_t dc_as_i64(const utility_cdef_val_t *v) {
    if (v->kind == UTILITY_GLUE_VAL_F64) return (utility_i64_t)v->u.f64;
    if (v->kind == UTILITY_GLUE_VAL_U64) return (utility_i64_t)v->u.u64;
    return v->u.i64;
}

static utility_u64_t dc_as_u64(const utility_cdef_val_t *v) {
    if (v->kind == UTILITY_GLUE_VAL_F64) return (utility_u64_t)v->u.f64;
    if (v->kind == UTILITY_GLUE_VAL_U64) return v->u.u64;
    return (utility_u64_t)v->u.i64;
}

static double dc_as_f64(const utility_cdef_val_t *v) {
    if (v->kind == UTILITY_GLUE_VAL_F64) return v->u.f64;
    if (v->kind == UTILITY_GLUE_VAL_U64) return (double)v->u.u64;
    return (double)v->u.i64;
}

static void *dc_as_ptr(const utility_cdef_val_t *v) {
    if (v->kind == UTILITY_GLUE_VAL_PTR || v->kind == UTILITY_GLUE_VAL_OPAQUE) {
        return v->u.ptr;
    }
    if (v->kind == UTILITY_GLUE_VAL_SLICE || v->kind == UTILITY_GLUE_VAL_CSTR) {
        return (void *)(size_t)v->u.slice.data;
    }
    return NULL;
}

/* Validate CSTR has zero embedded NUL bytes; allocate temp NUL-terminated copy if needed */
static utility_glue_status_t dc_prepare_cstr(
    const utility_cdef_val_t *v,
    const char **out_cstr,
    char **out_alloc
) {
    const char *s;
    size_t len;
    char *copy;

    *out_cstr = NULL;
    *out_alloc = NULL;

    if (v->kind == UTILITY_GLUE_VAL_VOID ||
        (v->kind == UTILITY_GLUE_VAL_PTR && v->u.ptr == NULL)) {
        *out_cstr = NULL;
        return UTILITY_GLUE_OK;
    }
    if (v->kind != UTILITY_GLUE_VAL_SLICE && v->kind != UTILITY_GLUE_VAL_CSTR) {
        return UTILITY_GLUE_ERR_TYPE;
    }
    s = v->u.slice.data;
    len = v->u.slice.len;
    if (!s) {
        *out_cstr = "";
        return UTILITY_GLUE_OK;
    }
    if (len > 0U && memchr(s, '\0', len) != NULL) {
        return UTILITY_GLUE_ERR_NUL_BYTE;
    }
    copy = (char *)malloc(len + 1U);
    if (!copy) return UTILITY_GLUE_ERR_OOM;
    if (len > 0U) memcpy(copy, s, len);
    copy[len] = '\0';
    *out_cstr = copy;
    *out_alloc = copy;
    return UTILITY_GLUE_OK;
}

utility_glue_status_t utility_cdef_direct_call(
    const utility_cdef_func_t *fn,
    void *raw_sym,
    const utility_cdef_val_t *args,
    utility_u32_t argc,
    utility_cdef_val_t *out_ret,
    char *err_buf,
    size_t err_cap
) {
    utility_u64_t rcat;
    utility_u64_t acat[UTILITY_CDEF_DIRECT_MAX_ARGS];
    utility_u64_t sig;
    utility_u32_t i;
    const char *cstrs[UTILITY_CDEF_DIRECT_MAX_ARGS];
    char *allocs[UTILITY_CDEF_DIRECT_MAX_ARGS];
    utility_glue_status_t rc = UTILITY_GLUE_OK;

    if (!fn || !raw_sym || !out_ret) {
        dc_set_err(err_buf, err_cap, "null argument to direct_call");
        return UTILITY_GLUE_ERR_INVALID;
    }
    memset(out_ret, 0, sizeof(*out_ret));
    memset(cstrs, 0, sizeof(cstrs));
    memset(allocs, 0, sizeof(allocs));

    if (fn->is_variadic) {
        dc_set_err(err_buf, err_cap, "variadic C functions are not supported by ffi.C direct call");
        return UTILITY_GLUE_ERR_UNSUPPORTED_SIG;
    }
    if (fn->has_struct_by_value) {
        dc_set_err(err_buf, err_cap, "by-value struct/union arguments or returns are not supported by ffi.C direct call");
        return UTILITY_GLUE_ERR_UNSUPPORTED_SIG;
    }
    if (fn->param_count > UTILITY_CDEF_DIRECT_MAX_ARGS) {
        dc_set_err(err_buf, err_cap, "functions with >6 parameters are not supported by ffi.C direct call");
        return UTILITY_GLUE_ERR_UNSUPPORTED_SIG;
    }
    if (argc != fn->param_count) {
        dc_set_err(err_buf, err_cap, "ffi.C direct call arity mismatch");
        return UTILITY_GLUE_ERR_INVALID;
    }

    rcat = dc_map_kind(fn->ret_kind, 1);
    if (rcat == DC_BAD) {
        dc_set_err(err_buf, err_cap, "unsupported return type in ffi.C direct call");
        return UTILITY_GLUE_ERR_UNSUPPORTED_SIG;
    }

    sig = rcat | ((utility_u64_t)argc << 4);
    for (i = 0U; i < argc; i++) {
        acat[i] = dc_map_kind(fn->param_kinds[i], 0);
        if (acat[i] == DC_BAD) {
            dc_set_err(err_buf, err_cap, "unsupported parameter type in ffi.C direct call");
            return UTILITY_GLUE_ERR_UNSUPPORTED_SIG;
        }
        sig |= (acat[i] << (8U + i * 4U));
    }

    /* Pre-validate all CSTR arguments (embedded NUL rejection) */
    for (i = 0U; i < argc; i++) {
        if (acat[i] == DC_CSTR) {
            rc = dc_prepare_cstr(&args[i], &cstrs[i], &allocs[i]);
            if (rc != UTILITY_GLUE_OK) {
                utility_u32_t j;
                for (j = 0U; j < i; j++) free(allocs[j]);
                if (rc == UTILITY_GLUE_ERR_NUL_BYTE) {
                    dc_set_err(err_buf, err_cap, "embedded NUL byte rejected in CSTR argument");
                } else {
                    dc_set_err(err_buf, err_cap, "invalid CSTR argument");
                }
                return rc;
            }
        }
    }

    /* Exact typed C89 dispatch using pedantic-clean memcpy(&fp, &raw_sym, sizeof(fp)) */
    switch (sig) {
        /* --- 0 arguments --- */
        case DC_SIG0(DC_VOID): {
            void (*fp)(void);
            memcpy(&fp, &raw_sym, sizeof(fp));
            fp();
            out_ret->kind = UTILITY_GLUE_VAL_VOID;
            break;
        }
        case DC_SIG0(DC_I32): {
            utility_i32_t (*fp)(void);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp();
            break;
        }
        case DC_SIG0(DC_U32): {
            utility_u32_t (*fp)(void);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_U64;
            out_ret->u.u64 = (utility_u64_t)fp();
            break;
        }
        case DC_SIG0(DC_I64): {
            utility_i64_t (*fp)(void);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = fp();
            break;
        }
        case DC_SIG0(DC_F64): {
            double (*fp)(void);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_F64;
            out_ret->u.f64 = fp();
            break;
        }
        case DC_SIG0(DC_PTR): {
            void *(*fp)(void);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_PTR;
            out_ret->u.ptr = fp();
            break;
        }
        case DC_SIG0(DC_CSTR): {
            const char *(*fp)(void);
            const char *rs;
            memcpy(&fp, &raw_sym, sizeof(fp));
            rs = fp();
            out_ret->kind = UTILITY_GLUE_VAL_CSTR;
            out_ret->u.slice.data = rs;
            out_ret->u.slice.len = rs ? strlen(rs) : 0U;
            break;
        }

        /* --- 1 argument --- */
        case DC_SIG1(DC_VOID, DC_PTR): {
            void (*fp)(void *);
            memcpy(&fp, &raw_sym, sizeof(fp));
            fp(dc_as_ptr(&args[0]));
            out_ret->kind = UTILITY_GLUE_VAL_VOID;
            break;
        }
        case DC_SIG1(DC_VOID, DC_I32): {
            void (*fp)(utility_i32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            fp(dc_as_i32(&args[0]));
            out_ret->kind = UTILITY_GLUE_VAL_VOID;
            break;
        }
        case DC_SIG1(DC_I32, DC_I32): {
            utility_i32_t (*fp)(utility_i32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(dc_as_i32(&args[0]));
            break;
        }
        case DC_SIG1(DC_U32, DC_U32): {
            utility_u32_t (*fp)(utility_u32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_U64;
            out_ret->u.u64 = (utility_u64_t)fp(dc_as_u32(&args[0]));
            break;
        }
        case DC_SIG1(DC_I64, DC_I64): {
            utility_i64_t (*fp)(utility_i64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = fp(dc_as_i64(&args[0]));
            break;
        }
        case DC_SIG1(DC_U64, DC_U64): {
            utility_u64_t (*fp)(utility_u64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_U64;
            out_ret->u.u64 = fp(dc_as_u64(&args[0]));
            break;
        }
        case DC_SIG1(DC_F64, DC_F64): {
            double (*fp)(double);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_F64;
            out_ret->u.f64 = fp(dc_as_f64(&args[0]));
            break;
        }
        case DC_SIG1(DC_U64, DC_CSTR): {
            utility_u64_t (*fp)(const char *);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_U64;
            out_ret->u.u64 = fp(cstrs[0]);
            break;
        }
        case DC_SIG1(DC_I32, DC_CSTR): {
            utility_i32_t (*fp)(const char *);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(cstrs[0]);
            break;
        }
        case DC_SIG1(DC_I64, DC_CSTR): {
            utility_i64_t (*fp)(const char *);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = fp(cstrs[0]);
            break;
        }
        case DC_SIG1(DC_PTR, DC_U64): {
            void *(*fp)(utility_u64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_PTR;
            out_ret->u.ptr = fp(dc_as_u64(&args[0]));
            break;
        }
        case DC_SIG1(DC_I32, DC_PTR): {
            utility_i32_t (*fp)(void *);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(dc_as_ptr(&args[0]));
            break;
        }
        case DC_SIG1(DC_I64, DC_PTR): {
            utility_i64_t (*fp)(void *);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = fp(dc_as_ptr(&args[0]));
            break;
        }

        /* --- 2 arguments --- */
        case DC_SIG2(DC_I32, DC_I32, DC_I32): {
            utility_i32_t (*fp)(utility_i32_t, utility_i32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(dc_as_i32(&args[0]), dc_as_i32(&args[1]));
            break;
        }
        case DC_SIG2(DC_U32, DC_U32, DC_U32): {
            utility_u32_t (*fp)(utility_u32_t, utility_u32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_U64;
            out_ret->u.u64 = (utility_u64_t)fp(dc_as_u32(&args[0]), dc_as_u32(&args[1]));
            break;
        }
        case DC_SIG2(DC_I64, DC_I64, DC_I64): {
            utility_i64_t (*fp)(utility_i64_t, utility_i64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = fp(dc_as_i64(&args[0]), dc_as_i64(&args[1]));
            break;
        }
        case DC_SIG2(DC_U64, DC_U64, DC_U64): {
            utility_u64_t (*fp)(utility_u64_t, utility_u64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_U64;
            out_ret->u.u64 = fp(dc_as_u64(&args[0]), dc_as_u64(&args[1]));
            break;
        }
        case DC_SIG2(DC_F64, DC_F64, DC_F64): {
            double (*fp)(double, double);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_F64;
            out_ret->u.f64 = fp(dc_as_f64(&args[0]), dc_as_f64(&args[1]));
            break;
        }
        case DC_SIG2(DC_I32, DC_CSTR, DC_CSTR): {
            utility_i32_t (*fp)(const char *, const char *);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(cstrs[0], cstrs[1]);
            break;
        }
        case DC_SIG2(DC_I32, DC_CSTR, DC_U64): {
            utility_i32_t (*fp)(const char *, utility_u64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(cstrs[0], dc_as_u64(&args[1]));
            break;
        }
        case DC_SIG2(DC_U64, DC_PTR, DC_U64): {
            utility_u64_t (*fp)(void *, utility_u64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_U64;
            out_ret->u.u64 = fp(dc_as_ptr(&args[0]), dc_as_u64(&args[1]));
            break;
        }
        case DC_SIG2(DC_I32, DC_PTR, DC_I32): {
            utility_i32_t (*fp)(void *, utility_i32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(dc_as_ptr(&args[0]), dc_as_i32(&args[1]));
            break;
        }
        case DC_SIG2(DC_I32, DC_PTR, DC_U64): {
            utility_i32_t (*fp)(void *, utility_u64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(dc_as_ptr(&args[0]), dc_as_u64(&args[1]));
            break;
        }
        case DC_SIG2(DC_F64, DC_I32, DC_F64): {
            double (*fp)(utility_i32_t, double);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_F64;
            out_ret->u.f64 = fp(dc_as_i32(&args[0]), dc_as_f64(&args[1]));
            break;
        }
        case DC_SIG2(DC_F64, DC_F64, DC_I32): {
            double (*fp)(double, utility_i32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_F64;
            out_ret->u.f64 = fp(dc_as_f64(&args[0]), dc_as_i32(&args[1]));
            break;
        }

        /* --- 3 arguments --- */
        case DC_SIG3(DC_I32, DC_I32, DC_I32, DC_I32): {
            utility_i32_t (*fp)(utility_i32_t, utility_i32_t, utility_i32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(dc_as_i32(&args[0]), dc_as_i32(&args[1]), dc_as_i32(&args[2]));
            break;
        }
        case DC_SIG3(DC_I64, DC_I64, DC_I64, DC_I64): {
            utility_i64_t (*fp)(utility_i64_t, utility_i64_t, utility_i64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = fp(dc_as_i64(&args[0]), dc_as_i64(&args[1]), dc_as_i64(&args[2]));
            break;
        }
        case DC_SIG3(DC_F64, DC_F64, DC_F64, DC_F64): {
            double (*fp)(double, double, double);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_F64;
            out_ret->u.f64 = fp(dc_as_f64(&args[0]), dc_as_f64(&args[1]), dc_as_f64(&args[2]));
            break;
        }
        case DC_SIG3(DC_I32, DC_CSTR, DC_CSTR, DC_U64): {
            utility_i32_t (*fp)(const char *, const char *, utility_u64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(cstrs[0], cstrs[1], dc_as_u64(&args[2]));
            break;
        }
        case DC_SIG3(DC_I32, DC_PTR, DC_PTR, DC_U64): {
            utility_i32_t (*fp)(void *, void *, utility_u64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(dc_as_ptr(&args[0]), dc_as_ptr(&args[1]), dc_as_u64(&args[2]));
            break;
        }
        case DC_SIG3(DC_I32, DC_PTR, DC_U64, DC_I32): {
            utility_i32_t (*fp)(void *, utility_u64_t, utility_i32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(dc_as_ptr(&args[0]), dc_as_u64(&args[1]), dc_as_i32(&args[2]));
            break;
        }

        /* --- 4 arguments --- */
        case DC_SIG4(DC_I32, DC_I32, DC_I32, DC_I32, DC_I32): {
            utility_i32_t (*fp)(utility_i32_t, utility_i32_t, utility_i32_t, utility_i32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(dc_as_i32(&args[0]), dc_as_i32(&args[1]),
                                               dc_as_i32(&args[2]), dc_as_i32(&args[3]));
            break;
        }
        case DC_SIG4(DC_I64, DC_I64, DC_I64, DC_I64, DC_I64): {
            utility_i64_t (*fp)(utility_i64_t, utility_i64_t, utility_i64_t, utility_i64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = fp(dc_as_i64(&args[0]), dc_as_i64(&args[1]),
                                dc_as_i64(&args[2]), dc_as_i64(&args[3]));
            break;
        }
        case DC_SIG4(DC_F64, DC_F64, DC_F64, DC_F64, DC_F64): {
            double (*fp)(double, double, double, double);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_F64;
            out_ret->u.f64 = fp(dc_as_f64(&args[0]), dc_as_f64(&args[1]),
                                dc_as_f64(&args[2]), dc_as_f64(&args[3]));
            break;
        }
        case DC_SIG4(DC_I32, DC_CSTR, DC_U64, DC_CSTR, DC_U64): {
            utility_i32_t (*fp)(const char *, utility_u64_t, const char *, utility_u64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(cstrs[0], dc_as_u64(&args[1]),
                                               cstrs[2], dc_as_u64(&args[3]));
            break;
        }
        case DC_SIG4(DC_I32, DC_PTR, DC_U64, DC_PTR, DC_U64): {
            utility_i32_t (*fp)(void *, utility_u64_t, void *, utility_u64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(dc_as_ptr(&args[0]), dc_as_u64(&args[1]),
                                               dc_as_ptr(&args[2]), dc_as_u64(&args[3]));
            break;
        }

        /* --- 5 arguments --- */
        case DC_SIG5(DC_I32, DC_I32, DC_I32, DC_I32, DC_I32, DC_I32): {
            utility_i32_t (*fp)(utility_i32_t, utility_i32_t, utility_i32_t, utility_i32_t, utility_i32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(dc_as_i32(&args[0]), dc_as_i32(&args[1]),
                                               dc_as_i32(&args[2]), dc_as_i32(&args[3]),
                                               dc_as_i32(&args[4]));
            break;
        }
        case DC_SIG5(DC_I64, DC_I64, DC_I64, DC_I64, DC_I64, DC_I64): {
            utility_i64_t (*fp)(utility_i64_t, utility_i64_t, utility_i64_t, utility_i64_t, utility_i64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = fp(dc_as_i64(&args[0]), dc_as_i64(&args[1]),
                                dc_as_i64(&args[2]), dc_as_i64(&args[3]),
                                dc_as_i64(&args[4]));
            break;
        }
        case DC_SIG5(DC_F64, DC_F64, DC_F64, DC_F64, DC_F64, DC_F64): {
            double (*fp)(double, double, double, double, double);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_F64;
            out_ret->u.f64 = fp(dc_as_f64(&args[0]), dc_as_f64(&args[1]),
                                dc_as_f64(&args[2]), dc_as_f64(&args[3]),
                                dc_as_f64(&args[4]));
            break;
        }

        /* --- 6 arguments --- */
        case DC_SIG6(DC_I32, DC_I32, DC_I32, DC_I32, DC_I32, DC_I32, DC_I32): {
            utility_i32_t (*fp)(utility_i32_t, utility_i32_t, utility_i32_t,
                                utility_i32_t, utility_i32_t, utility_i32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = (utility_i64_t)fp(dc_as_i32(&args[0]), dc_as_i32(&args[1]),
                                               dc_as_i32(&args[2]), dc_as_i32(&args[3]),
                                               dc_as_i32(&args[4]), dc_as_i32(&args[5]));
            break;
        }
        case DC_SIG6(DC_I64, DC_I64, DC_I64, DC_I64, DC_I64, DC_I64, DC_I64): {
            utility_i64_t (*fp)(utility_i64_t, utility_i64_t, utility_i64_t,
                                utility_i64_t, utility_i64_t, utility_i64_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = fp(dc_as_i64(&args[0]), dc_as_i64(&args[1]),
                                dc_as_i64(&args[2]), dc_as_i64(&args[3]),
                                dc_as_i64(&args[4]), dc_as_i64(&args[5]));
            break;
        }
        case DC_SIG6(DC_F64, DC_F64, DC_F64, DC_F64, DC_F64, DC_F64, DC_F64): {
            double (*fp)(double, double, double, double, double, double);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_F64;
            out_ret->u.f64 = fp(dc_as_f64(&args[0]), dc_as_f64(&args[1]),
                                dc_as_f64(&args[2]), dc_as_f64(&args[3]),
                                dc_as_f64(&args[4]), dc_as_f64(&args[5]));
            break;
        }
        case DC_SIG6(DC_I64, DC_I32, DC_I64, DC_F64, DC_CSTR, DC_PTR, DC_U32): {
            utility_i64_t (*fp)(utility_i32_t, utility_i64_t, double,
                                const char *, void *, utility_u32_t);
            memcpy(&fp, &raw_sym, sizeof(fp));
            out_ret->kind = UTILITY_GLUE_VAL_I64;
            out_ret->u.i64 = fp(dc_as_i32(&args[0]), dc_as_i64(&args[1]),
                                dc_as_f64(&args[2]), cstrs[3],
                                dc_as_ptr(&args[4]), dc_as_u32(&args[5]));
            break;
        }

        default:
            dc_set_err(err_buf, err_cap, "C prototype signature not in Stage-2 pure-C89 direct call table");
            rc = UTILITY_GLUE_ERR_UNSUPPORTED_SIG;
            break;
    }

    for (i = 0U; i < argc; i++) {
        free(allocs[i]);
    }
    return rc;
}
