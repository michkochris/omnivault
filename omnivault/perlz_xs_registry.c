/******************************************************************************
- Filename:    perlz_xs_registry.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Unified Tier 3 XS Registry, Bounds-Checked Call-Frame API
               (`perlz_frame_*`), ABI Descriptor Validation, and Deterministic
               Zero-libdl Teardown Hooks for perlz (Stage 1 / 1.5 / 2).
               Pure ANSI C89, zero <ctype.h>, zero external libs, zero libdl.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_internal.h"

void perlz_xs_reg_init(perlz_xs_reg_t *reg) {
    if (!reg) return;
    memset(reg, 0, sizeof(*reg));
}

void perlz_xs_reg_destroy(perlz_xs_reg_t *reg) {
    utility_u32_t i;
    if (!reg) return;

    /* Step 1: Run all module fini_fn hooks in reverse load order BEFORE any dlclose() */
    for (i = reg->module_count; i > 0U; i--) {
        const perlz_xs_module_desc_t *m = reg->modules[i - 1U];
        if (m != NULL && m->fini_fn != NULL) {
            (void)m->fini_fn(NULL);
        }
    }

    /* Step 2: Close all dynamically loaded handles in reverse load order */
    for (i = reg->dl_count; i > 0U; i--) {
        perlz_xs_dl_rec_t *rec = &reg->dl_recs[i - 1U];
        if (rec->close_fn != NULL && rec->handle != NULL) {
            rec->close_fn(rec->handle);
        }
        rec->handle = NULL;
        rec->close_fn = NULL;
        rec->fini_fn = NULL;
    }

    memset(reg, 0, sizeof(*reg));
}

PERLZ_API perlz_status_t perlz_xs_validate_desc(const perlz_xs_module_desc_t *desc) {
    utility_u32_t i;

    if (desc == NULL) return PERLZ_ERR_ABI;
    if (desc->abi_magic != PERLZ_XS_ABI_MAGIC) return PERLZ_ERR_ABI;
    if (desc->abi_version != PERLZ_XS_ABI_VERSION_1) return PERLZ_ERR_ABI;
    if (desc->struct_size != (utility_u32_t)sizeof(perlz_xs_module_desc_t)) return PERLZ_ERR_ABI;
    if (desc->module_name == NULL || desc->module_name[0] == '\0') return PERLZ_ERR_ABI;
    if (desc->function_count > 0U && desc->functions == NULL) return PERLZ_ERR_ABI;

    for (i = 0U; i < desc->function_count; i++) {
        if (desc->functions[i].name == NULL || desc->functions[i].name[0] == '\0' ||
            desc->functions[i].fn == NULL) {
            return PERLZ_ERR_ABI;
        }
    }
    return PERLZ_OK;
}

PERLZ_API perlz_status_t perlz_xs_register_module(
    perlz_xs_reg_t *reg,
    const perlz_xs_module_desc_t *desc
) {
    perlz_status_t st;
    utility_u32_t i;
    utility_u32_t j;

    if (reg == NULL) return PERLZ_ERR_INVALID;
    st = perlz_xs_validate_desc(desc);
    if (st != PERLZ_OK) return st;

    if (reg->module_count >= PERLZ_XS_MAX_MODULES) return PERLZ_ERR_LIMIT;
    if (reg->fn_count + desc->function_count > PERLZ_XS_MAX_FNS) return PERLZ_ERR_LIMIT;

    /* Reject duplicate module name */
    for (i = 0U; i < reg->module_count; i++) {
        if (strcmp(reg->modules[i]->module_name, desc->module_name) == 0) {
            return PERLZ_ERR_ABI;
        }
    }

    /* Reject duplicate qualified function name */
    for (i = 0U; i < desc->function_count; i++) {
        for (j = 0U; j < reg->fn_count; j++) {
            if (strcmp(reg->fns[j].name, desc->functions[i].name) == 0) {
                return PERLZ_ERR_ABI;
            }
        }
    }

    reg->modules[reg->module_count++] = desc;
    for (i = 0U; i < desc->function_count; i++) {
        reg->fns[reg->fn_count++] = desc->functions[i];
    }

    if (desc->boot_fn != NULL) {
        st = desc->boot_fn(NULL);
        if (st != PERLZ_OK) {
            reg->module_count--;
            reg->fn_count -= desc->function_count;
            return st;
        }
    }
    return PERLZ_OK;
}

const perlz_xs_fn_t *perlz_xs_reg_lookup(
    const perlz_xs_reg_t *reg,
    const char *name,
    size_t len
) {
    utility_u32_t i;
    if (!reg || !name) return NULL;
    for (i = 0U; i < reg->fn_count; i++) {
        const char *fn = reg->fns[i].name;
        if (fn && strlen(fn) == len && memcmp(fn, name, len) == 0) {
            return &reg->fns[i];
        }
    }
    return NULL;
}

perlz_status_t perlz_xs_reg_track_dl(
    perlz_xs_reg_t *reg,
    void *handle,
    perlz_dl_close_fn close_fn,
    perlz_xs_hook_fn fini_fn
) {
    perlz_xs_dl_rec_t *rec;
    if (!reg || !handle || !close_fn) return PERLZ_ERR_INVALID;
    if (reg->dl_count >= PERLZ_XS_MAX_MODULES) return PERLZ_ERR_LIMIT;
    rec = &reg->dl_recs[reg->dl_count++];
    rec->handle = handle;
    rec->close_fn = close_fn;
    rec->fini_fn = fini_fn;
    return PERLZ_OK;
}

PERLZ_API perlz_xs_reg_t *perlz_prog_xs_reg(perlz_prog_t *prog) {
    return prog ? &prog->xs_reg : NULL;
}

PERLZ_API perlz_status_t perlz_prog_register_xs_module(
    perlz_prog_t *prog,
    const perlz_xs_module_desc_t *desc
) {
    if (!prog) return PERLZ_ERR_INVALID;
    return perlz_xs_register_module(&prog->xs_reg, desc);
}

PERLZ_API perlz_status_t perlz_prog_track_dl_handle(
    perlz_prog_t *prog,
    void *handle,
    perlz_dl_close_fn close_fn,
    perlz_xs_hook_fn fini_fn
) {
    if (!prog) return PERLZ_ERR_INVALID;
    return perlz_xs_reg_track_dl(&prog->xs_reg, handle, close_fn, fini_fn);
}

PERLZ_API perlz_xs_reg_t *perlz_thr_dyn_xs_reg(perlz_thr_t *thr) {
    if (!thr) return NULL;
    if (!thr->dyn_xs_reg) {
        thr->dyn_xs_reg = (perlz_xs_reg_t *)calloc(1U, sizeof(perlz_xs_reg_t));
        if (thr->dyn_xs_reg) {
            perlz_xs_reg_init(thr->dyn_xs_reg);
        }
    }
    return thr->dyn_xs_reg;
}

const char *perlz_xs_status_name(perlz_status_t st) {
    switch (st) {
        case PERLZ_OK:           return "PERLZ_OK";
        case PERLZ_ERR_INVALID:  return "PERLZ_ERR_INVALID";
        case PERLZ_ERR_ABI:      return "PERLZ_ERR_ABI";
        case PERLZ_ERR_OOM:      return "PERLZ_ERR_OOM";
        case PERLZ_ERR_COMPILE:  return "PERLZ_ERR_COMPILE";
        case PERLZ_ERR_RUNTIME:  return "PERLZ_ERR_RUNTIME";
        case PERLZ_ERR_LIMIT:    return "PERLZ_ERR_LIMIT";
        case PERLZ_ERR_TYPE:     return "PERLZ_ERR_TYPE";
        case PERLZ_ERR_RANGE:    return "PERLZ_ERR_RANGE";
        case PERLZ_ERR_PERM:     return "PERLZ_ERR_PERM";
        case PERLZ_ERR_ARITY:    return "PERLZ_ERR_ARITY";
        case PERLZ_ERR_NUL_BYTE: return "PERLZ_ERR_NUL_BYTE";
        case PERLZ_ERR_OPAQUE:   return "PERLZ_ERR_OPAQUE";
        case PERLZ_ERR_DLOPEN:   return "PERLZ_ERR_DLOPEN";
        default:                 return "PERLZ_ERR_UNKNOWN";
    }
}

/* ============================================================================
 * Public Tier 3 Bounds-Checked Call-Frame API (`perlz_frame_*`)
 * ============================================================================ */
PERLZ_API utility_u32_t perlz_frame_argc(const perlz_frame_t *frame) {
    return frame ? frame->argc : 0U;
}

PERLZ_API perlz_status_t perlz_frame_arg_i64(
    const perlz_frame_t *frame,
    utility_u32_t idx,
    utility_i64_t *out
) {
    int is_fl = 0;
    utility_i64_t iv = 0;
    double fv = 0.0;

    if (!frame || !out) return PERLZ_ERR_INVALID;
    if (idx >= frame->argc) return PERLZ_ERR_ARITY;
    if (frame->args[idx].tag == (utility_u32_t)PERLZ_VAL_INT) {
        *out = frame->args[idx].u.i;
        return PERLZ_OK;
    }
    if (frame->args[idx].tag == (utility_u32_t)PERLZ_VAL_UINT) {
        if (frame->args[idx].u.u64 > (utility_u64_t)9223372036854775807UL) {
            return PERLZ_ERR_RANGE;
        }
        *out = (utility_i64_t)frame->args[idx].u.u64;
        return PERLZ_OK;
    }
    if (perlz_val_to_num(&frame->args[idx], &is_fl, &iv, &fv) != 0) {
        return PERLZ_ERR_TYPE;
    }
    *out = is_fl ? (utility_i64_t)fv : iv;
    return PERLZ_OK;
}

PERLZ_API perlz_status_t perlz_frame_arg_u64(
    const perlz_frame_t *frame,
    utility_u32_t idx,
    utility_u64_t *out
) {
    int is_fl = 0;
    utility_i64_t iv = 0;
    double fv = 0.0;

    if (!frame || !out) return PERLZ_ERR_INVALID;
    if (idx >= frame->argc) return PERLZ_ERR_ARITY;
    if (frame->args[idx].tag == (utility_u32_t)PERLZ_VAL_UINT) {
        *out = frame->args[idx].u.u64;
        return PERLZ_OK;
    }
    if (frame->args[idx].tag == (utility_u32_t)PERLZ_VAL_INT) {
        if (frame->args[idx].u.i < 0) return PERLZ_ERR_RANGE;
        *out = (utility_u64_t)frame->args[idx].u.i;
        return PERLZ_OK;
    }
    if (perlz_val_to_num(&frame->args[idx], &is_fl, &iv, &fv) != 0) {
        return PERLZ_ERR_TYPE;
    }
    if (is_fl) {
        if (fv < 0.0) return PERLZ_ERR_RANGE;
        *out = (utility_u64_t)fv;
    } else {
        if (iv < 0) return PERLZ_ERR_RANGE;
        *out = (utility_u64_t)iv;
    }
    return PERLZ_OK;
}

PERLZ_API perlz_status_t perlz_frame_arg_f64(
    const perlz_frame_t *frame,
    utility_u32_t idx,
    double *out
) {
    int is_fl = 0;
    utility_i64_t iv = 0;
    double fv = 0.0;

    if (!frame || !out) return PERLZ_ERR_INVALID;
    if (idx >= frame->argc) return PERLZ_ERR_ARITY;
    if (perlz_val_to_num(&frame->args[idx], &is_fl, &iv, &fv) != 0) {
        return PERLZ_ERR_TYPE;
    }
    *out = is_fl ? fv : (double)iv;
    return PERLZ_OK;
}

PERLZ_API perlz_status_t perlz_frame_arg_slice(
    const perlz_frame_t *frame,
    utility_u32_t idx,
    utility_slice_t *out
) {
    if (!frame || !out) return PERLZ_ERR_INVALID;
    if (idx >= frame->argc) return PERLZ_ERR_ARITY;
    if (frame->args[idx].tag != (utility_u32_t)PERLZ_VAL_STR) {
        return PERLZ_ERR_TYPE;
    }
    out->data = frame->args[idx].u.s.data ? frame->args[idx].u.s.data : "";
    out->len = frame->args[idx].u.s.len;
    return PERLZ_OK;
}

PERLZ_API perlz_status_t perlz_frame_arg_cstr(
    perlz_thr_t *thr,
    const perlz_frame_t *frame,
    utility_u32_t idx,
    const char **out
) {
    const char *data;
    size_t len;
    void *mem = NULL;
    char *copy;

    if (!thr || !frame || !out) return PERLZ_ERR_INVALID;
    if (idx >= frame->argc) return PERLZ_ERR_ARITY;
    if (frame->args[idx].tag != (utility_u32_t)PERLZ_VAL_STR) {
        return PERLZ_ERR_TYPE;
    }
    data = frame->args[idx].u.s.data ? frame->args[idx].u.s.data : "";
    len = frame->args[idx].u.s.len;

    /* [NEG-08] Strict full-length embedded-NUL scan — NEVER silently truncate! */
    if (len > 0U && memchr(data, '\0', len) != NULL) {
        return PERLZ_ERR_NUL_BYTE;
    }

    if (utility_arena_alloc(&thr->scratch_arena, len + 1U, &mem) != UTILITY_SUCCESS) {
        return PERLZ_ERR_OOM;
    }
    copy = (char *)mem;
    if (len > 0U) memcpy(copy, data, len);
    copy[len] = '\0';
    *out = copy;
    return PERLZ_OK;
}

PERLZ_API perlz_status_t perlz_frame_arg_opaque(
    const perlz_frame_t *frame,
    utility_u32_t idx,
    utility_u64_t expected_tag,
    void **out
) {
    if (!frame || !out) return PERLZ_ERR_INVALID;
    if (idx >= frame->argc) return PERLZ_ERR_ARITY;
    if (frame->args[idx].tag != (utility_u32_t)PERLZ_VAL_OPAQUE) {
        return PERLZ_ERR_OPAQUE;
    }
    if (frame->args[idx].u.opaque.type_tag != expected_tag) {
        return PERLZ_ERR_OPAQUE;
    }
    *out = frame->args[idx].u.opaque.ptr;
    return PERLZ_OK;
}

PERLZ_API perlz_status_t perlz_frame_ret_i64(
    perlz_thr_t *thr,
    perlz_frame_t *frame,
    utility_i64_t v
) {
    if (!thr || !frame) return PERLZ_ERR_INVALID;
    perlz_val_drop(thr, &frame->ret);
    frame->ret = perlz_val_int(v);
    frame->has_ret = 1;
    return PERLZ_OK;
}

PERLZ_API perlz_status_t perlz_frame_ret_u64(
    perlz_thr_t *thr,
    perlz_frame_t *frame,
    utility_u64_t v
) {
    if (!thr || !frame) return PERLZ_ERR_INVALID;
    perlz_val_drop(thr, &frame->ret);
    frame->ret = perlz_val_uint(v);
    frame->has_ret = 1;
    return PERLZ_OK;
}

PERLZ_API perlz_status_t perlz_frame_ret_f64(
    perlz_thr_t *thr,
    perlz_frame_t *frame,
    double v
) {
    if (!thr || !frame) return PERLZ_ERR_INVALID;
    perlz_val_drop(thr, &frame->ret);
    frame->ret = perlz_val_float(v);
    frame->has_ret = 1;
    return PERLZ_OK;
}

PERLZ_API perlz_status_t perlz_frame_ret_slice(
    perlz_thr_t *thr,
    perlz_frame_t *frame,
    utility_slice_t v
) {
    perlz_val_t sv;
    if (!thr || !frame || (!v.data && v.len > 0U)) return PERLZ_ERR_INVALID;
    if (perlz_val_str_owned(thr, v.data ? v.data : "", v.len, &sv) != 0) {
        return perlz_err_to_abi(thr->fault);
    }
    perlz_val_drop(thr, &frame->ret);
    frame->ret = sv;
    frame->has_ret = 1;
    return PERLZ_OK;
}

PERLZ_API perlz_status_t perlz_frame_ret_cstr(
    perlz_thr_t *thr,
    perlz_frame_t *frame,
    const char *s
) {
    utility_slice_t sl;
    if (!thr || !frame) return PERLZ_ERR_INVALID;
    if (s == NULL) {
        perlz_val_drop(thr, &frame->ret);
        frame->ret = perlz_val_undef();
        frame->has_ret = 1;
        return PERLZ_OK;
    }
    sl.data = s;
    sl.len = strlen(s);
    return perlz_frame_ret_slice(thr, frame, sl);
}

PERLZ_API perlz_status_t perlz_frame_ret_opaque(
    perlz_thr_t *thr,
    perlz_frame_t *frame,
    utility_u64_t tag,
    void *ptr
) {
    if (!thr || !frame) return PERLZ_ERR_INVALID;
    perlz_val_drop(thr, &frame->ret);
    frame->ret = perlz_val_opaque(tag, ptr);
    frame->has_ret = 1;
    return PERLZ_OK;
}

PERLZ_API void perlz_frame_set_error(
    perlz_thr_t *thr,
    perlz_frame_t *frame,
    const char *msg
) {
    (void)thr;
    if (!frame || !msg) return;
    (void)utility_defensive_secure_strcpy(frame->err_msg, sizeof(frame->err_msg), msg);
}
