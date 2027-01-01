/******************************************************************************
- Filename:    utility_c89_types.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room ANSI C89 Type System & x86_64 SysV LP64
               Struct / Union / Bitfield Layout Engine.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_c89_types.h"

static size_t c89_align_up(size_t val, size_t align) {
    if (align <= 1U) return val;
    return (val + (align - 1U)) & ~(align - 1U);
}

static ccc_c89_type_t *c89_alloc_type(utility_arena_t *arena) {
    void *mem = NULL;
    if (!arena) return NULL;
    if (utility_arena_calloc(arena, 1U, sizeof(ccc_c89_type_t), &mem) != UTILITY_SUCCESS) {
        return NULL;
    }
    return (ccc_c89_type_t *)mem;
}

ccc_c89_type_t *ccc_c89_type_prim(
    utility_arena_t *arena,
    ccc_c89_type_kind_t kind,
    utility_u32_t quals
) {
    ccc_c89_type_t *t = c89_alloc_type(arena);
    if (!t) return NULL;
    t->kind = kind;
    t->quals = quals;
    t->is_complete = 1;

    /* Locked x86_64 SysV LP64 sizes and alignments */
    switch (kind) {
        case C89_TY_VOID:
            t->size = 0U; t->align = 1U; t->is_complete = 0; break;
        case C89_TY_CHAR:
        case C89_TY_SCHAR:
        case C89_TY_UCHAR:
            t->size = 1U; t->align = 1U; break;
        case C89_TY_SHORT:
        case C89_TY_USHORT:
            t->size = 2U; t->align = 2U; break;
        case C89_TY_INT:
        case C89_TY_UINT:
        case C89_TY_ENUM:
        case C89_TY_FLOAT:
            t->size = 4U; t->align = 4U; break;
        case C89_TY_LONG:
        case C89_TY_ULONG:
        case C89_TY_DOUBLE:
        case C89_TY_PTR:
            t->size = 8U; t->align = 8U; break;
        case C89_TY_LDOUBLE:
            t->size = 16U; t->align = 16U; break;
        default:
            t->size = 0U; t->align = 1U; t->is_complete = 0; break;
    }
    return t;
}

ccc_c89_type_t *ccc_c89_type_with_quals(
    utility_arena_t *arena,
    const ccc_c89_type_t *t,
    utility_u32_t quals
) {
    ccc_c89_type_t *copy;
    if (!t) return NULL;
    copy = c89_alloc_type(arena);
    if (!copy) return NULL;
    *copy = *t;
    copy->quals |= quals;
    return copy;
}

ccc_c89_type_t *ccc_c89_type_ptr(
    utility_arena_t *arena,
    ccc_c89_type_t *target,
    utility_u32_t ptr_quals
) {
    ccc_c89_type_t *t = c89_alloc_type(arena);
    if (!t) return NULL;
    t->kind = C89_TY_PTR;
    t->quals = ptr_quals;
    t->size = 8U;
    t->align = 8U;
    t->is_complete = 1;
    t->base = target;
    return t;
}

ccc_c89_type_t *ccc_c89_type_array(
    utility_arena_t *arena,
    ccc_c89_type_t *elem,
    size_t len,
    int has_len
) {
    ccc_c89_type_t *t = c89_alloc_type(arena);
    if (!t || !elem) return NULL;
    t->kind = C89_TY_ARRAY;
    t->base = elem;
    t->align = (elem->align > 0U) ? elem->align : 1U;
    t->array_len = len;
    if (has_len && elem->is_complete) {
        t->is_complete = 1;
        t->size = elem->size * len;
    } else {
        t->is_complete = 0;
        t->size = 0U;
    }
    return t;
}

ccc_c89_type_t *ccc_c89_type_func(
    utility_arena_t *arena,
    ccc_c89_type_t *ret,
    ccc_c89_param_t *params,
    size_t param_count,
    int is_variadic,
    int is_knr
) {
    ccc_c89_type_t *t = c89_alloc_type(arena);
    if (!t) return NULL;
    t->kind = C89_TY_FUNC;
    t->base = ret;
    t->params = params;
    t->param_count = param_count;
    t->is_variadic = is_variadic;
    t->is_knr = is_knr;
    t->size = 0U;
    t->align = 1U;
    t->is_complete = 0;
    return t;
}

ccc_c89_type_t *ccc_c89_type_record_new(
    utility_arena_t *arena,
    ccc_c89_type_kind_t kind,
    utility_sym_id_t tag_id
) {
    ccc_c89_type_t *t = c89_alloc_type(arena);
    if (!t) return NULL;
    t->kind = kind;
    t->tag_id = tag_id;
    t->size = 0U;
    t->align = 1U;
    t->is_complete = 0;
    return t;
}

utility_error_t ccc_c89_type_layout_record(ccc_c89_type_t *rec) {
    ccc_c89_field_t *f;
    size_t max_align = 1U;

    if (!rec) return UTILITY_ERROR_NULL_POINTER;
    if (rec->kind != C89_TY_STRUCT && rec->kind != C89_TY_UNION) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    if (rec->kind == C89_TY_UNION) {
        size_t max_size = 0U;
        for (f = rec->fields; f != NULL; f = f->next) {
            if (!f->type || !f->type->is_complete) {
                return UTILITY_ERROR_INVALID_INPUT;
            }
            f->byte_offset = 0U;
            f->bit_offset = 0U;
            if (f->type->align > max_align) max_align = f->type->align;
            if (f->type->size > max_size) max_size = f->type->size;
        }
        rec->align = max_align;
        rec->size = c89_align_up(max_size, max_align);
        rec->is_complete = 1;
        return UTILITY_SUCCESS;
    }

    /* x86_64 SysV ABI LP64 struct & bitfield layout */
    {
        size_t cur_bit = 0U;
        for (f = rec->fields; f != NULL; f = f->next) {
            size_t f_align;
            size_t f_size;

            if (!f->type || !f->type->is_complete) {
                return UTILITY_ERROR_INVALID_INPUT;
            }
            f_align = (f->type->align > 0U) ? f->type->align : 1U;
            f_size = f->type->size;

            if (f->is_bitfield) {
                size_t unit_bits = f_size * 8U;
                if (f->bit_width > (utility_u32_t)unit_bits) {
                    return UTILITY_ERROR_INVALID_INPUT;
                }
                /* Zero-width bitfield aligns to next storage unit boundary */
                if (f->bit_width == 0U) {
                    cur_bit = c89_align_up(cur_bit, f_align * 8U);
                    f->byte_offset = cur_bit / 8U;
                    f->bit_offset = 0U;
                    continue;
                }
                /* Unnamed bitfields do not affect struct alignment on SysV ABI */
                if (f->name_id != UTILITY_SYM_INVALID && f_align > max_align) {
                    max_align = f_align;
                }
                /* If bitfield crosses a storage unit boundary, advance to next unit */
                if ((cur_bit / unit_bits) != ((cur_bit + (size_t)f->bit_width - 1U) / unit_bits)) {
                    cur_bit = c89_align_up(cur_bit, unit_bits);
                }
                f->byte_offset = (cur_bit / unit_bits) * f_size;
                f->bit_offset = (utility_u32_t)(cur_bit % unit_bits);
                cur_bit += (size_t)f->bit_width;
            } else {
                size_t byte_off = c89_align_up((cur_bit + 7U) / 8U, f_align);
                if (f_align > max_align) max_align = f_align;
                f->byte_offset = byte_off;
                f->bit_offset = 0U;
                cur_bit = (byte_off + f_size) * 8U;
            }
        }
        rec->align = max_align;
        rec->size = c89_align_up((cur_bit + 7U) / 8U, max_align);
        rec->is_complete = 1;
    }

    return UTILITY_SUCCESS;
}

const ccc_c89_field_t *ccc_c89_type_find_field(
    const ccc_c89_type_t *rec,
    utility_sym_id_t field_id
) {
    const ccc_c89_field_t *f;
    if (!rec || field_id == UTILITY_SYM_INVALID) return NULL;
    if (rec->kind != C89_TY_STRUCT && rec->kind != C89_TY_UNION) return NULL;
    for (f = rec->fields; f != NULL; f = f->next) {
        if (f->name_id == field_id) return f;
    }
    return NULL;
}

int ccc_c89_type_is_integer(const ccc_c89_type_t *t) {
    if (!t) return 0;
    return (t->kind >= C89_TY_CHAR && t->kind <= C89_TY_ULONG) ||
           t->kind == C89_TY_ENUM;
}

int ccc_c89_type_is_unsigned(const ccc_c89_type_t *t) {
    if (!t) return 0;
    return (t->kind == C89_TY_UCHAR || t->kind == C89_TY_USHORT ||
            t->kind == C89_TY_UINT || t->kind == C89_TY_ULONG);
}

int ccc_c89_type_is_floating(const ccc_c89_type_t *t) {
    if (!t) return 0;
    return (t->kind == C89_TY_FLOAT || t->kind == C89_TY_DOUBLE || t->kind == C89_TY_LDOUBLE);
}

int ccc_c89_type_is_arith(const ccc_c89_type_t *t) {
    return ccc_c89_type_is_integer(t) || ccc_c89_type_is_floating(t);
}

int ccc_c89_type_is_pointer(const ccc_c89_type_t *t) {
    return (t != NULL && t->kind == C89_TY_PTR);
}

int ccc_c89_type_is_scalar(const ccc_c89_type_t *t) {
    return ccc_c89_type_is_arith(t) || ccc_c89_type_is_pointer(t);
}

ccc_c89_type_t *ccc_c89_type_decay(utility_arena_t *arena, ccc_c89_type_t *t) {
    if (!t) return NULL;
    if (t->kind == C89_TY_ARRAY) {
        return ccc_c89_type_ptr(arena, t->base, C89_QUAL_NONE);
    }
    if (t->kind == C89_TY_FUNC) {
        return ccc_c89_type_ptr(arena, t, C89_QUAL_NONE);
    }
    return t;
}

ccc_c89_type_t *ccc_c89_type_promote_int(utility_arena_t *arena, ccc_c89_type_t *t) {
    if (!t) return NULL;
    if (t->kind == C89_TY_CHAR || t->kind == C89_TY_SCHAR ||
        t->kind == C89_TY_UCHAR || t->kind == C89_TY_SHORT ||
        t->kind == C89_TY_USHORT || t->kind == C89_TY_ENUM) {
        return ccc_c89_type_prim(arena, C89_TY_INT, C89_QUAL_NONE);
    }
    return t;
}

ccc_c89_type_t *ccc_c89_type_usual_arith(
    utility_arena_t *arena,
    ccc_c89_type_t *a,
    ccc_c89_type_t *b
) {
    ccc_c89_type_t *pa;
    ccc_c89_type_t *pb;
    if (!a || !b) return NULL;
    if (a->kind == C89_TY_LDOUBLE || b->kind == C89_TY_LDOUBLE) {
        return ccc_c89_type_prim(arena, C89_TY_LDOUBLE, C89_QUAL_NONE);
    }
    if (a->kind == C89_TY_DOUBLE || b->kind == C89_TY_DOUBLE) {
        return ccc_c89_type_prim(arena, C89_TY_DOUBLE, C89_QUAL_NONE);
    }
    if (a->kind == C89_TY_FLOAT || b->kind == C89_TY_FLOAT) {
        return ccc_c89_type_prim(arena, C89_TY_FLOAT, C89_QUAL_NONE);
    }
    pa = ccc_c89_type_promote_int(arena, a);
    pb = ccc_c89_type_promote_int(arena, b);
    if (pa->kind == C89_TY_ULONG || pb->kind == C89_TY_ULONG) {
        return ccc_c89_type_prim(arena, C89_TY_ULONG, C89_QUAL_NONE);
    }
    if (pa->kind == C89_TY_LONG || pb->kind == C89_TY_LONG) {
        /* On LP64, signed long can represent all unsigned int values */
        return ccc_c89_type_prim(arena, C89_TY_LONG, C89_QUAL_NONE);
    }
    if (pa->kind == C89_TY_UINT || pb->kind == C89_TY_UINT) {
        return ccc_c89_type_prim(arena, C89_TY_UINT, C89_QUAL_NONE);
    }
    return ccc_c89_type_prim(arena, C89_TY_INT, C89_QUAL_NONE);
}

void ccc_c89_type_format(
    const utility_intern_t *intern,
    const ccc_c89_type_t *t,
    char *buf,
    size_t cap
) {
    char inner[256];
    const char *q = "";
    if (!buf || cap == 0U) return;
    if (!t) {
        (void)utility_defensive_secure_strcpy(buf, cap, "<null>");
        return;
    }
    if ((t->quals & C89_QUAL_CONST) != 0U && (t->quals & C89_QUAL_VOLATILE) != 0U) {
        q = "const volatile ";
    } else if ((t->quals & C89_QUAL_CONST) != 0U) {
        q = "const ";
    } else if ((t->quals & C89_QUAL_VOLATILE) != 0U) {
        q = "volatile ";
    }

    switch (t->kind) {
        case C89_TY_VOID:    (void)utility_secure_snprintf(buf, cap, "%svoid", q); break;
        case C89_TY_CHAR:    (void)utility_secure_snprintf(buf, cap, "%schar", q); break;
        case C89_TY_SCHAR:   (void)utility_secure_snprintf(buf, cap, "%ssigned char", q); break;
        case C89_TY_UCHAR:   (void)utility_secure_snprintf(buf, cap, "%sunsigned char", q); break;
        case C89_TY_SHORT:   (void)utility_secure_snprintf(buf, cap, "%sshort", q); break;
        case C89_TY_USHORT:  (void)utility_secure_snprintf(buf, cap, "%sunsigned short", q); break;
        case C89_TY_INT:     (void)utility_secure_snprintf(buf, cap, "%sint", q); break;
        case C89_TY_UINT:    (void)utility_secure_snprintf(buf, cap, "%sunsigned int", q); break;
        case C89_TY_LONG:    (void)utility_secure_snprintf(buf, cap, "%slong", q); break;
        case C89_TY_ULONG:   (void)utility_secure_snprintf(buf, cap, "%sunsigned long", q); break;
        case C89_TY_FLOAT:   (void)utility_secure_snprintf(buf, cap, "%sfloat", q); break;
        case C89_TY_DOUBLE:  (void)utility_secure_snprintf(buf, cap, "%sdouble", q); break;
        case C89_TY_LDOUBLE: (void)utility_secure_snprintf(buf, cap, "%slong double", q); break;
        case C89_TY_ENUM: {
            const char *tag = (intern && t->tag_id) ? utility_intern_cstr_by_id(intern, t->tag_id) : "<anon>";
            (void)utility_secure_snprintf(buf, cap, "%senum %s", q, tag ? tag : "<anon>");
            break;
        }
        case C89_TY_STRUCT: {
            const char *tag = (intern && t->tag_id) ? utility_intern_cstr_by_id(intern, t->tag_id) : "<anon>";
            (void)utility_secure_snprintf(buf, cap, "%sstruct %s", q, tag ? tag : "<anon>");
            break;
        }
        case C89_TY_UNION: {
            const char *tag = (intern && t->tag_id) ? utility_intern_cstr_by_id(intern, t->tag_id) : "<anon>";
            (void)utility_secure_snprintf(buf, cap, "%sunion %s", q, tag ? tag : "<anon>");
            break;
        }
        case C89_TY_PTR:
            ccc_c89_type_format(intern, t->base, inner, sizeof(inner));
            (void)utility_secure_snprintf(buf, cap, "%s*%s", inner, q[0] ? " const" : "");
            break;
        case C89_TY_ARRAY:
            ccc_c89_type_format(intern, t->base, inner, sizeof(inner));
            if (t->is_complete) {
                (void)utility_secure_snprintf(buf, cap, "%s[%lu]", inner, (unsigned long)t->array_len);
            } else {
                (void)utility_secure_snprintf(buf, cap, "%s[]", inner);
            }
            break;
        case C89_TY_FUNC:
            ccc_c89_type_format(intern, t->base, inner, sizeof(inner));
            (void)utility_secure_snprintf(buf, cap, "%s(%lu params%s)", inner,
                                          (unsigned long)t->param_count,
                                          t->is_variadic ? ", ..." : "");
            break;
    }
}
