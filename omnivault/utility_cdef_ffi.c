/******************************************************************************
- Filename:    utility_cdef_ffi.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room Runtime `ffi.cdef` Struct/Union/Bitfield/Enum/
               Prototype Layout Engine powered by `utility_preproc_engine` +
               `utility_c89_parser` + `utility_c89_types`.
               Pure ANSI C89, zero libffi, zero libdl, zero unaligned casts,
               zero <ctype.h>, zero global mutable state.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_cdef_ffi.h"
#include <stdlib.h>
#include <string.h>

static void cdef_copy_str(char *dst, size_t cap, const char *src, size_t len) {
    size_t n;
    if (!dst || cap == 0U) return;
    if (!src) { dst[0] = '\0'; return; }
    n = len;
    if (n >= cap) n = cap - 1U;
    if (n > 0U) memcpy(dst, src, n);
    dst[n] = '\0';
}

static void cdef_set_err(char *err_buf, size_t err_cap, const char *msg) {
    if (!err_buf || err_cap == 0U) return;
    cdef_copy_str(err_buf, err_cap, msg ? msg : "cdef error", msg ? strlen(msg) : 10U);
}

static utility_u32_t cdef_kind_from_c89_type(const ccc_c89_type_t *t, int *out_is_struct_by_val) {
    if (out_is_struct_by_val) *out_is_struct_by_val = 0;
    if (!t) return UTILITY_GLUE_VAL_VOID;
    switch (t->kind) {
        case C89_TY_VOID:    return UTILITY_GLUE_VAL_VOID;
        case C89_TY_CHAR:
        case C89_TY_SCHAR:   return UTILITY_GLUE_VAL_I8;
        case C89_TY_UCHAR:   return UTILITY_GLUE_VAL_U8;
        case C89_TY_SHORT:   return UTILITY_GLUE_VAL_I16;
        case C89_TY_USHORT:  return UTILITY_GLUE_VAL_U16;
        case C89_TY_INT:
        case C89_TY_ENUM:    return UTILITY_GLUE_VAL_I32;
        case C89_TY_UINT:    return UTILITY_GLUE_VAL_U32;
        case C89_TY_LONG:    return UTILITY_GLUE_VAL_I64;
        case C89_TY_ULONG:   return UTILITY_GLUE_VAL_U64;
        case C89_TY_FLOAT:   return UTILITY_GLUE_VAL_F32;
        case C89_TY_DOUBLE:
        case C89_TY_LDOUBLE: return UTILITY_GLUE_VAL_F64;
        case C89_TY_PTR:
            if (t->base && (t->base->kind == C89_TY_CHAR || t->base->kind == C89_TY_SCHAR) &&
                (t->base->quals & C89_QUAL_CONST) != 0U) {
                return UTILITY_GLUE_VAL_CSTR;
            }
            return UTILITY_GLUE_VAL_PTR;
        case C89_TY_ARRAY:
            return UTILITY_GLUE_VAL_ARRAY;
        case C89_TY_STRUCT:
            if (out_is_struct_by_val) *out_is_struct_by_val = 1;
            return UTILITY_GLUE_VAL_STRUCT;
        case C89_TY_UNION:
            if (out_is_struct_by_val) *out_is_struct_by_val = 1;
            return UTILITY_GLUE_VAL_UNION;
        default:
            return UTILITY_GLUE_VAL_I64;
    }
}

static int cdef_ensure_struct_cap(utility_cdef_registry_t *reg) {
    utility_u32_t ncap;
    utility_cdef_struct_t *arr;
    if (reg->struct_count < reg->struct_cap) return 1;
    if (reg->struct_cap >= UTILITY_CDEF_MAX_STRUCTS) return 0;
    ncap = reg->struct_cap ? (reg->struct_cap * 2U) : 16U;
    if (ncap > UTILITY_CDEF_MAX_STRUCTS) ncap = UTILITY_CDEF_MAX_STRUCTS;
    arr = (utility_cdef_struct_t *)realloc(reg->structs, (size_t)ncap * sizeof(utility_cdef_struct_t));
    if (!arr) return 0;
    reg->structs = arr;
    reg->struct_cap = ncap;
    return 1;
}

static int cdef_ensure_field_cap(utility_cdef_registry_t *reg) {
    utility_u32_t ncap;
    utility_cdef_field_t *arr;
    if (reg->field_count < reg->field_cap) return 1;
    if (reg->field_cap >= UTILITY_CDEF_MAX_FIELDS) return 0;
    ncap = reg->field_cap ? (reg->field_cap * 2U) : 64U;
    if (ncap > UTILITY_CDEF_MAX_FIELDS) ncap = UTILITY_CDEF_MAX_FIELDS;
    arr = (utility_cdef_field_t *)realloc(reg->fields, (size_t)ncap * sizeof(utility_cdef_field_t));
    if (!arr) return 0;
    reg->fields = arr;
    reg->field_cap = ncap;
    return 1;
}

static int cdef_ensure_enum_cap(utility_cdef_registry_t *reg) {
    utility_u32_t ncap;
    utility_cdef_enum_t *arr;
    if (reg->enum_count < reg->enum_cap) return 1;
    if (reg->enum_cap >= UTILITY_CDEF_MAX_ENUMS) return 0;
    ncap = reg->enum_cap ? (reg->enum_cap * 2U) : 32U;
    if (ncap > UTILITY_CDEF_MAX_ENUMS) ncap = UTILITY_CDEF_MAX_ENUMS;
    arr = (utility_cdef_enum_t *)realloc(reg->enums, (size_t)ncap * sizeof(utility_cdef_enum_t));
    if (!arr) return 0;
    reg->enums = arr;
    reg->enum_cap = ncap;
    return 1;
}

static int cdef_ensure_func_cap(utility_cdef_registry_t *reg) {
    utility_u32_t ncap;
    utility_cdef_func_t *arr;
    if (reg->func_count < reg->func_cap) return 1;
    if (reg->func_cap >= UTILITY_CDEF_MAX_FUNCS) return 0;
    ncap = reg->func_cap ? (reg->func_cap * 2U) : 16U;
    if (ncap > UTILITY_CDEF_MAX_FUNCS) ncap = UTILITY_CDEF_MAX_FUNCS;
    arr = (utility_cdef_func_t *)realloc(reg->funcs, (size_t)ncap * sizeof(utility_cdef_func_t));
    if (!arr) return 0;
    reg->funcs = arr;
    reg->func_cap = ncap;
    return 1;
}

static char *cdef_arena_strdup(utility_arena_t *arena, const char *s) {
    size_t n;
    void *mem = NULL;
    if (!arena || !s) return NULL;
    n = strlen(s);
    if (utility_arena_alloc(arena, n + 1U, &mem) != UTILITY_SUCCESS || !mem) return NULL;
    if (n > 0U) memcpy(mem, s, n);
    ((char *)mem)[n] = '\0';
    return (char *)mem;
}

/* Recursively flatten record fields (direct fields + nested struct/union dotted paths) */
static utility_error_t cdef_emit_record_fields(
    utility_cdef_registry_t *reg,
    const utility_intern_t *intern,
    const ccc_c89_type_t *rec_ty,
    const char *prefix,
    size_t base_offset,
    int depth
) {
    const ccc_c89_field_t *f;
    if (!rec_ty || depth > 16) return UTILITY_SUCCESS;

    for (f = rec_ty->fields; f != NULL; f = f->next) {
        const char *fname;
        char full_name[128];
        size_t abs_off;
        utility_cdef_field_t *out_f;

        if (f->name_id == UTILITY_SYM_INVALID || !f->type) continue;
        fname = utility_intern_cstr_by_id(intern, f->name_id);
        if (!fname || fname[0] == '\0') continue;

        if (prefix && prefix[0] != '\0') {
            size_t pl = strlen(prefix);
            size_t fl = strlen(fname);
            if (pl + 1U + fl >= sizeof(full_name)) continue;
            memcpy(full_name, prefix, pl);
            full_name[pl] = '.';
            memcpy(full_name + pl + 1U, fname, fl + 1U);
        } else {
            cdef_copy_str(full_name, sizeof(full_name), fname, strlen(fname));
        }

        abs_off = base_offset + f->byte_offset;

        if (!cdef_ensure_field_cap(reg)) {
            return UTILITY_ERROR_SIZE_LIMIT;
        }
        out_f = &reg->fields[reg->field_count++];
        memset(out_f, 0, sizeof(*out_f));
        out_f->name = cdef_arena_strdup(&reg->arena, full_name);
        out_f->offset = (utility_u64_t)abs_off;
        out_f->size = (utility_u64_t)f->type->size;
        out_f->align = (utility_u32_t)f->type->align;
        out_f->kind = cdef_kind_from_c89_type(f->type, NULL);
        out_f->is_bitfield = f->is_bitfield ? 1U : 0U;
        out_f->bit_offset = f->bit_offset;
        out_f->bit_width = f->bit_width;
        out_f->is_signed = (f->type->kind == C89_TY_SCHAR || f->type->kind == C89_TY_CHAR ||
                            f->type->kind == C89_TY_SHORT || f->type->kind == C89_TY_INT ||
                            f->type->kind == C89_TY_LONG) ? 1U : 0U;
        out_f->array_len = (f->type->kind == C89_TY_ARRAY) ? (utility_u64_t)f->type->array_len : (utility_u64_t)1U;
        out_f->nested_struct_id = UTILITY_CDEF_NO_NESTED;
        out_f->flags = 0U;

        if ((f->type->kind == C89_TY_STRUCT || f->type->kind == C89_TY_UNION) &&
            f->type->fields != NULL) {
            utility_error_t sub_rc = cdef_emit_record_fields(
                reg, intern, f->type, full_name, abs_off, depth + 1);
            if (sub_rc != UTILITY_SUCCESS) return sub_rc;
        }
    }
    return UTILITY_SUCCESS;
}

static utility_error_t cdef_register_record(
    utility_cdef_registry_t *reg,
    const utility_intern_t *intern,
    const char *name,
    const ccc_c89_type_t *rec_ty
) {
    utility_u32_t i;
    utility_u32_t first_field;
    utility_cdef_struct_t *st;
    utility_error_t rc;

    if (!name || name[0] == '\0' || !rec_ty || !rec_ty->is_complete) {
        return UTILITY_SUCCESS;
    }
    for (i = 0U; i < reg->struct_count; i++) {
        if (reg->structs[i].name && strcmp(reg->structs[i].name, name) == 0) {
            return UTILITY_SUCCESS;
        }
    }
    if (!cdef_ensure_struct_cap(reg)) return UTILITY_ERROR_SIZE_LIMIT;

    first_field = reg->field_count;
    rc = cdef_emit_record_fields(reg, intern, rec_ty, "", 0U, 0);
    if (rc != UTILITY_SUCCESS) return rc;

    st = &reg->structs[reg->struct_count];
    memset(st, 0, sizeof(*st));
    st->name = cdef_arena_strdup(&reg->arena, name);
    st->size = (utility_u64_t)rec_ty->size;
    st->align = (utility_u64_t)rec_ty->align;
    st->fields = (reg->field_count > first_field) ? &reg->fields[first_field] : NULL;
    st->field_count = reg->field_count - first_field;
    st->kind = (rec_ty->kind == C89_TY_UNION) ? UTILITY_CDEF_RECORD_UNION : UTILITY_CDEF_RECORD_STRUCT;
    st->struct_id = reg->struct_count;
    st->flags = 0U;
    reg->struct_count++;
    return UTILITY_SUCCESS;
}

static void cdef_register_func_type(
    utility_cdef_registry_t *reg,
    const char *name,
    const ccc_c89_type_t *fty
) {
    utility_u32_t i;
    utility_cdef_func_t *fn;
    const ccc_c89_param_t *pm;
    int ret_struct = 0;

    if (!name || name[0] == '\0' || !fty || fty->kind != C89_TY_FUNC) return;
    for (i = 0U; i < reg->func_count; i++) {
        if (strcmp(reg->funcs[i].name, name) == 0) return;
    }
    if (!cdef_ensure_func_cap(reg)) return;

    fn = &reg->funcs[reg->func_count++];
    memset(fn, 0, sizeof(*fn));
    cdef_copy_str(fn->name, sizeof(fn->name), name, strlen(name));
    fn->ret_kind = cdef_kind_from_c89_type(fty->base, &ret_struct);
    fn->is_variadic = fty->is_variadic ? 1 : 0;
    fn->has_struct_by_value = ret_struct;
    fn->param_count = 0U;

    for (pm = fty->params; pm != NULL && fn->param_count < UTILITY_CDEF_MAX_PARAMS; pm = pm->next) {
        int p_struct = 0;
        if (pm->type && pm->type->kind == C89_TY_VOID && pm->next == NULL && fn->param_count == 0U) {
            break;
        }
        fn->param_kinds[fn->param_count++] = cdef_kind_from_c89_type(pm->type, &p_struct);
        if (p_struct) fn->has_struct_by_value = 1;
    }
}

static void cdef_register_enum_const(
    utility_cdef_registry_t *reg,
    const char *name,
    utility_i64_t val
) {
    utility_u32_t i;
    if (!name || name[0] == '\0') return;
    for (i = 0U; i < reg->enum_count; i++) {
        if (strcmp(reg->enums[i].name, name) == 0) {
            reg->enums[i].value = val;
            return;
        }
    }
    if (!cdef_ensure_enum_cap(reg)) return;
    cdef_copy_str(reg->enums[reg->enum_count].name, sizeof(reg->enums[0].name), name, strlen(name));
    reg->enums[reg->enum_count].value = val;
    reg->enum_count++;
}

static void cdef_fixup_struct_field_ptrs(utility_cdef_registry_t *reg, const utility_u32_t *first_idxs) {
    utility_u32_t i;
    for (i = 0U; i < reg->struct_count; i++) {
        if (reg->structs[i].field_count > 0U) {
            reg->structs[i].fields = &reg->fields[first_idxs[i]];
        } else {
            reg->structs[i].fields = NULL;
        }
    }
}

utility_error_t utility_cdef_init(utility_cdef_registry_t *reg) {
    utility_error_t err;
    if (!reg) return UTILITY_ERROR_NULL_POINTER;
    memset(reg, 0, sizeof(*reg));
    err = utility_arena_init_heap(&reg->arena, 16384U, 16U * 1024U * 1024U);
    if (err != UTILITY_SUCCESS) return err;
    reg->initialized = 1;
    return UTILITY_SUCCESS;
}

void utility_cdef_destroy(utility_cdef_registry_t *reg) {
    if (!reg || !reg->initialized) return;
    free(reg->structs);
    free(reg->fields);
    free(reg->enums);
    free(reg->funcs);
    utility_arena_destroy(&reg->arena);
    memset(reg, 0, sizeof(*reg));
}

static const char k_cdef_prelude[] =
    "typedef signed char int8_t;\n"
    "typedef unsigned char uint8_t;\n"
    "typedef short int16_t;\n"
    "typedef unsigned short uint16_t;\n"
    "typedef int int32_t;\n"
    "typedef unsigned int uint32_t;\n"
    "typedef long int64_t;\n"
    "typedef unsigned long uint64_t;\n"
    "typedef unsigned long size_t;\n"
    "typedef long ssize_t;\n"
    "typedef long ptrdiff_t;\n"
    "typedef unsigned long uintptr_t;\n";

utility_error_t utility_cdef_compile(
    utility_cdef_registry_t *reg,
    const char *c89_src,
    size_t src_len,
    char *err_buf,
    size_t err_cap
) {
    ccc_pp_ctx_t pp;
    ccc_c89_ctx_t c89;
    ccc_c89_tu_t tu;
    char *combined;
    size_t pre_len;
    utility_error_t rc;
    utility_u32_t first_idxs[UTILITY_CDEF_MAX_STRUCTS];
    utility_u32_t i;

    if (!reg || !reg->initialized || !c89_src) {
        cdef_set_err(err_buf, err_cap, "cdef_compile: null registry or source");
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (err_buf && err_cap > 0U) err_buf[0] = '\0';

    for (i = 0U; i < reg->struct_count && i < UTILITY_CDEF_MAX_STRUCTS; i++) {
        if (reg->structs[i].fields && reg->fields) {
            first_idxs[i] = (utility_u32_t)(reg->structs[i].fields - reg->fields);
        } else {
            first_idxs[i] = 0U;
        }
    }

    pre_len = sizeof(k_cdef_prelude) - 1U;
    combined = (char *)malloc(pre_len + src_len + 2U);
    if (!combined) {
        cdef_set_err(err_buf, err_cap, "cdef_compile: out of memory");
        return UTILITY_ERROR_MEMORY_ALLOCATION;
    }
    memcpy(combined, k_cdef_prelude, pre_len);
    if (src_len > 0U) memcpy(combined + pre_len, c89_src, src_len);
    combined[pre_len + src_len] = '\n';
    combined[pre_len + src_len + 1U] = '\0';

    memset(&pp, 0, sizeof(pp));
    memset(&c89, 0, sizeof(c89));
    memset(&tu, 0, sizeof(tu));

    rc = ccc_pp_init(&pp, NULL);
    if (rc != UTILITY_SUCCESS) {
        free(combined);
        cdef_set_err(err_buf, err_cap, "cdef_compile: preprocessor init failed");
        return rc;
    }

    rc = ccc_pp_run_mem(&pp, "<ffi.cdef>", utility_slice_from_cstr(combined));
    free(combined);
    if (rc != UTILITY_SUCCESS || utility_diag_bag_has_errors(&pp.diag)) {
        utility_diag_item_t it;
        if (utility_diag_bag_count(&pp.diag, UTILITY_DIAG_SEV_ERROR) > 0U &&
            utility_diag_bag_get(&pp.diag, 0U, &it) == UTILITY_SUCCESS && it.msg_slice.data) {
            cdef_set_err(err_buf, err_cap, it.msg_slice.data);
        } else {
            cdef_set_err(err_buf, err_cap, "cdef_compile: preprocessor error");
        }
        ccc_pp_destroy(&pp);
        return UTILITY_ERROR_INVALID_INPUT;
    }

    rc = ccc_c89_init(&c89, &pp.arena, &pp.intern, &pp.diag);
    if (rc != UTILITY_SUCCESS) {
        ccc_pp_destroy(&pp);
        cdef_set_err(err_buf, err_cap, "cdef_compile: c89 parser init failed");
        return rc;
    }

    rc = ccc_c89_parse_pp_stream(&c89, pp.output.items, pp.output.count, &tu);
    if (rc != UTILITY_SUCCESS || utility_diag_bag_has_errors(&pp.diag)) {
        utility_diag_item_t it;
        if (utility_diag_bag_count(&pp.diag, UTILITY_DIAG_SEV_ERROR) > 0U &&
            utility_diag_bag_get(&pp.diag, 0U, &it) == UTILITY_SUCCESS && it.msg_slice.data) {
            cdef_set_err(err_buf, err_cap, it.msg_slice.data);
        } else {
            cdef_set_err(err_buf, err_cap, "cdef_compile: C89 syntax/type error");
        }
        ccc_c89_destroy(&c89);
        ccc_pp_destroy(&pp);
        return UTILITY_ERROR_INVALID_INPUT;
    }

    /* Harvest file-scope tags, typedefs, enum constants, and function prototypes */
    {
        utility_u32_t si;
        for (si = 0U; si < c89.symtab.node_count; si++) {
            const utility_sym_entry_t *e = &c89.symtab.nodes[si].entry;
            const char *sname;
            const ccc_c89_type_t *ty;

            if (e->sym_id == UTILITY_SYM_INVALID) continue;
            sname = utility_intern_cstr_by_id(&pp.intern, e->sym_id);
            if (!sname || sname[0] == '\0') continue;

            if (e->kind == C89_SYM_ENUMVAL) {
                cdef_register_enum_const(reg, sname, (utility_i64_t)e->aux_u64);
                continue;
            }
            ty = (const ccc_c89_type_t *)e->user_ptr;
            if (!ty) continue;

            if (e->kind == C89_SYM_TAG || e->kind == C89_SYM_TYPEDEF) {
                if ((ty->kind == C89_TY_STRUCT || ty->kind == C89_TY_UNION) && ty->is_complete) {
                    utility_u32_t old_sc = reg->struct_count;
                    utility_u32_t start_f = reg->field_count;
                    rc = cdef_register_record(reg, &pp.intern, sname, ty);
                    if (rc != UTILITY_SUCCESS) {
                        cdef_set_err(err_buf, err_cap, "cdef_compile: struct/field limit exceeded");
                        ccc_c89_destroy(&c89);
                        ccc_pp_destroy(&pp);
                        return rc;
                    }
                    if (reg->struct_count > old_sc && old_sc < UTILITY_CDEF_MAX_STRUCTS) {
                        first_idxs[old_sc] = start_f;
                    }
                }
            } else if (e->kind == C89_SYM_FUNC ||
                       (e->kind == C89_SYM_VAR && ty->kind == C89_TY_FUNC)) {
                cdef_register_func_type(reg, sname, ty);
            }
        }
    }

    cdef_fixup_struct_field_ptrs(reg, first_idxs);
    ccc_c89_destroy(&c89);
    ccc_pp_destroy(&pp);
    return UTILITY_SUCCESS;
}

const utility_cdef_struct_t *utility_cdef_find_struct(
    const utility_cdef_registry_t *reg,
    const char *name
) {
    utility_u32_t i;
    if (!reg || !name) return NULL;
    for (i = 0U; i < reg->struct_count; i++) {
        if (reg->structs[i].name && strcmp(reg->structs[i].name, name) == 0) {
            return &reg->structs[i];
        }
    }
    return NULL;
}

const utility_cdef_field_t *utility_cdef_find_field(
    const utility_cdef_registry_t *reg,
    const utility_cdef_struct_t *st,
    const char *field_name
) {
    utility_u32_t i;
    (void)reg;
    if (!st || !field_name || !st->fields) return NULL;
    for (i = 0U; i < st->field_count; i++) {
        if (st->fields[i].name && strcmp(st->fields[i].name, field_name) == 0) {
            return &st->fields[i];
        }
    }
    return NULL;
}

int utility_cdef_find_enum(
    const utility_cdef_registry_t *reg,
    const char *name,
    utility_i64_t *out_val
) {
    utility_u32_t i;
    if (!reg || !name) return 0;
    for (i = 0U; i < reg->enum_count; i++) {
        if (strcmp(reg->enums[i].name, name) == 0) {
            if (out_val) *out_val = reg->enums[i].value;
            return 1;
        }
    }
    return 0;
}

const utility_cdef_func_t *utility_cdef_find_func(
    const utility_cdef_registry_t *reg,
    const char *name
) {
    utility_u32_t i;
    if (!reg || !name) return NULL;
    for (i = 0U; i < reg->func_count; i++) {
        if (strcmp(reg->funcs[i].name, name) == 0) {
            return &reg->funcs[i];
        }
    }
    return NULL;
}

/* Strictly bounds-checked memcpy field read (ZERO unaligned casts!) */
utility_error_t utility_cdef_read_field(
    const utility_cdef_field_t *fld,
    const unsigned char *buf,
    size_t buf_len,
    utility_cdef_val_t *out_val
) {
    size_t off;
    size_t sz;
    if (!fld || !buf || !out_val) return UTILITY_ERROR_NULL_POINTER;
    off = (size_t)fld->offset;
    sz = (size_t)fld->size;
    if (sz == 0U || off > buf_len || sz > buf_len - off) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }

    memset(out_val, 0, sizeof(*out_val));
    out_val->kind = fld->kind;

    if (fld->is_bitfield != 0U) {
        utility_u64_t unit = 0U;
        utility_u64_t mask;
        utility_u64_t raw;
        size_t copy_sz = sz;
        if (copy_sz > sizeof(unit)) copy_sz = sizeof(unit);
        memcpy(&unit, buf + off, copy_sz);
        if (fld->bit_width == 0U || fld->bit_offset + fld->bit_width > (utility_u32_t)(copy_sz * 8U)) {
            return UTILITY_ERROR_BUFFER_OVERFLOW;
        }
        mask = (fld->bit_width >= 64U)
            ? (~(utility_u64_t)0U)
            : (((utility_u64_t)1U << fld->bit_width) - (utility_u64_t)1U);
        raw = (unit >> fld->bit_offset) & mask;
        if (fld->is_signed != 0U && fld->bit_width < 64U) {
            utility_u64_t sign_bit = (utility_u64_t)1U << (fld->bit_width - 1U);
            if ((raw & sign_bit) != 0U) {
                raw |= ~mask;
            }
            out_val->u.i64 = (utility_i64_t)raw;
        } else {
            out_val->u.u64 = raw;
        }
        return UTILITY_SUCCESS;
    }

    switch (fld->kind) {
        case UTILITY_GLUE_VAL_I8: {
            signed char v = 0;
            memcpy(&v, buf + off, 1U);
            out_val->u.i64 = (utility_i64_t)v;
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_U8:
        case UTILITY_GLUE_VAL_BOOL: {
            unsigned char v = 0;
            memcpy(&v, buf + off, 1U);
            out_val->u.u64 = (utility_u64_t)v;
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_I16: {
            utility_i16_t v = 0;
            memcpy(&v, buf + off, sizeof(v));
            out_val->u.i64 = (utility_i64_t)v;
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_U16: {
            utility_u16_t v = 0;
            memcpy(&v, buf + off, sizeof(v));
            out_val->u.u64 = (utility_u64_t)v;
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_I32: {
            utility_i32_t v = 0;
            memcpy(&v, buf + off, sizeof(v));
            out_val->u.i64 = (utility_i64_t)v;
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_U32: {
            utility_u32_t v = 0;
            memcpy(&v, buf + off, sizeof(v));
            out_val->u.u64 = (utility_u64_t)v;
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_I64: {
            utility_i64_t v = 0;
            memcpy(&v, buf + off, sizeof(v));
            out_val->u.i64 = v;
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_U64: {
            utility_u64_t v = 0;
            memcpy(&v, buf + off, sizeof(v));
            out_val->u.u64 = v;
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_F32: {
            float v = 0.0f;
            memcpy(&v, buf + off, sizeof(v));
            out_val->u.f64 = (double)v;
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_F64: {
            double v = 0.0;
            memcpy(&v, buf + off, sizeof(v));
            out_val->u.f64 = v;
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_PTR:
        case UTILITY_GLUE_VAL_CSTR: {
            void *v = NULL;
            memcpy(&v, buf + off, sizeof(v));
            out_val->u.ptr = v;
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_ARRAY: {
            out_val->u.slice.data = (const char *)(buf + off);
            out_val->u.slice.len = sz;
            return UTILITY_SUCCESS;
        }
        default:
            return UTILITY_ERROR_INVALID_INPUT;
    }
}

/* Strictly bounds-checked memcpy field write (ZERO unaligned casts!) */
utility_error_t utility_cdef_write_field(
    const utility_cdef_field_t *fld,
    unsigned char *buf,
    size_t buf_len,
    const utility_cdef_val_t *val
) {
    size_t off;
    size_t sz;
    if (!fld || !buf || !val) return UTILITY_ERROR_NULL_POINTER;
    off = (size_t)fld->offset;
    sz = (size_t)fld->size;
    if (sz == 0U || off > buf_len || sz > buf_len - off) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }

    if (fld->is_bitfield != 0U) {
        utility_u64_t unit = 0U;
        utility_u64_t mask;
        utility_u64_t bits;
        size_t copy_sz = sz;
        if (copy_sz > sizeof(unit)) copy_sz = sizeof(unit);
        if (fld->bit_width == 0U || fld->bit_offset + fld->bit_width > (utility_u32_t)(copy_sz * 8U)) {
            return UTILITY_ERROR_BUFFER_OVERFLOW;
        }
        memcpy(&unit, buf + off, copy_sz);
        mask = (fld->bit_width >= 64U)
            ? (~(utility_u64_t)0U)
            : (((utility_u64_t)1U << fld->bit_width) - (utility_u64_t)1U);
        bits = (val->kind == UTILITY_GLUE_VAL_U64 || val->kind == UTILITY_GLUE_VAL_U32 ||
                val->kind == UTILITY_GLUE_VAL_U16 || val->kind == UTILITY_GLUE_VAL_U8)
            ? val->u.u64 : (utility_u64_t)val->u.i64;
        unit &= ~(mask << fld->bit_offset);
        unit |= (bits & mask) << fld->bit_offset;
        memcpy(buf + off, &unit, copy_sz);
        return UTILITY_SUCCESS;
    }

    switch (fld->kind) {
        case UTILITY_GLUE_VAL_I8: {
            signed char v = (signed char)val->u.i64;
            memcpy(buf + off, &v, 1U);
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_U8:
        case UTILITY_GLUE_VAL_BOOL: {
            unsigned char v = (unsigned char)val->u.u64;
            memcpy(buf + off, &v, 1U);
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_I16: {
            utility_i16_t v = (utility_i16_t)val->u.i64;
            memcpy(buf + off, &v, sizeof(v));
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_U16: {
            utility_u16_t v = (utility_u16_t)val->u.u64;
            memcpy(buf + off, &v, sizeof(v));
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_I32: {
            utility_i32_t v = (utility_i32_t)val->u.i64;
            memcpy(buf + off, &v, sizeof(v));
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_U32: {
            utility_u32_t v = (utility_u32_t)val->u.u64;
            memcpy(buf + off, &v, sizeof(v));
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_I64: {
            utility_i64_t v = val->u.i64;
            memcpy(buf + off, &v, sizeof(v));
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_U64: {
            utility_u64_t v = val->u.u64;
            memcpy(buf + off, &v, sizeof(v));
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_F32: {
            float v = (float)val->u.f64;
            memcpy(buf + off, &v, sizeof(v));
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_F64: {
            double v = val->u.f64;
            memcpy(buf + off, &v, sizeof(v));
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_PTR:
        case UTILITY_GLUE_VAL_CSTR: {
            void *v = val->u.ptr;
            memcpy(buf + off, &v, sizeof(v));
            return UTILITY_SUCCESS;
        }
        case UTILITY_GLUE_VAL_ARRAY: {
            if (!val->u.slice.data && val->u.slice.len > 0U) return UTILITY_ERROR_NULL_POINTER;
            if (val->u.slice.len > sz) return UTILITY_ERROR_BUFFER_OVERFLOW;
            if (val->u.slice.len > 0U) {
                memcpy(buf + off, val->u.slice.data, val->u.slice.len);
            }
            return UTILITY_SUCCESS;
        }
        default:
            return UTILITY_ERROR_INVALID_INPUT;
    }
}

utility_error_t utility_cdef_read_bytes(
    const utility_cdef_field_t *fld,
    const unsigned char *buf,
    size_t buf_len,
    unsigned char *out_bytes,
    size_t out_cap,
    size_t *out_written
) {
    size_t off;
    size_t sz;
    if (!fld || !buf || !out_bytes) return UTILITY_ERROR_NULL_POINTER;
    off = (size_t)fld->offset;
    sz = (size_t)fld->size;
    if (off > buf_len || sz > buf_len - off) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }
    if (sz > out_cap) return UTILITY_ERROR_SIZE_LIMIT;
    if (sz > 0U) {
        memcpy(out_bytes, buf + off, sz);
    }
    if (out_written) *out_written = sz;
    return UTILITY_SUCCESS;
}

utility_error_t utility_cdef_write_bytes(
    const utility_cdef_field_t *fld,
    unsigned char *buf,
    size_t buf_len,
    const unsigned char *src_bytes,
    size_t src_len
) {
    size_t off;
    size_t sz;
    if (!fld || !buf) return UTILITY_ERROR_NULL_POINTER;
    if (!src_bytes && src_len > 0U) return UTILITY_ERROR_NULL_POINTER;
    off = (size_t)fld->offset;
    sz = (size_t)fld->size;
    if (off > buf_len || sz > buf_len - off) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }
    if (src_len > sz) return UTILITY_ERROR_BUFFER_OVERFLOW;
    if (src_len > 0U) {
        memcpy(buf + off, src_bytes, src_len);
    }
    return UTILITY_SUCCESS;
}
