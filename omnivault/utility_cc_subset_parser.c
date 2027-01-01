/******************************************************************************
- Filename:    utility_cc_subset_parser.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Half-Way `ccc` Medium C++20 FFI Subset Header Parser.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_cc_subset_parser.h"
#include <string.h>

/* --- Strict ASCII Helpers (Zero <ctype.h>) --- */
static int cc_is_digit(unsigned char c) {
    return (c >= '0' && c <= '9');
}

static int cc_is_hex(unsigned char c) {
    return cc_is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static int cc_is_alpha(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static void cc_copy_str(char *dst, size_t cap, const char *src, size_t len) {
    size_t n;
    if (!dst || cap == 0U) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    n = len;
    if (n >= cap) {
        n = cap - 1U;
    }
    if (n > 0U) {
        memcpy(dst, src, n);
    }
    dst[n] = '\0';
}

static void cc_append_str(char *dst, size_t cap, const char *src) {
    size_t cur;
    size_t add;
    if (!dst || !src || cap == 0U) {
        return;
    }
    cur = strlen(dst);
    if (cur + 1U >= cap) {
        return;
    }
    add = strlen(src);
    if (cur + add >= cap) {
        add = cap - cur - 1U;
    }
    if (add > 0U) {
        memcpy(dst + cur, src, add);
    }
    dst[cur + add] = '\0';
}

static int cc_slice_eq_cstr(utility_slice_t s, const char *lit) {
    size_t n = strlen(lit);
    if (s.len != n) {
        return 0;
    }
    return (n == 0U) ? 1 : (memcmp(s.data, lit, n) == 0);
}

static int cc_parse_int_lit(utility_slice_t s, utility_i64_t *out) {
    size_t i = 0U;
    int neg = 0;
    utility_u64_t val = 0U;
    int base = 10;

    if (!out || s.len == 0U) {
        return 0;
    }
    if (s.data[0] == '-') {
        neg = 1;
        i = 1U;
    } else if (s.data[0] == '+') {
        i = 1U;
    }
    if (i >= s.len) {
        return 0;
    }
    if (s.data[i] == '0' && i + 1U < s.len && (s.data[i + 1U] == 'x' || s.data[i + 1U] == 'X')) {
        base = 16;
        i += 2U;
    } else if (s.data[i] == '0' && i + 1U < s.len && cc_is_digit((unsigned char)s.data[i + 1U])) {
        base = 8;
        i += 1U;
    }
    while (i < s.len) {
        unsigned char c = (unsigned char)s.data[i];
        unsigned int d = 0U;
        if (c == 'u' || c == 'U' || c == 'l' || c == 'L') {
            break;
        }
        if (base == 16) {
            if (!cc_is_hex(c)) return 0;
            if (c >= '0' && c <= '9') d = (unsigned int)(c - '0');
            else if (c >= 'a' && c <= 'f') d = (unsigned int)(c - 'a' + 10);
            else d = (unsigned int)(c - 'A' + 10);
        } else if (base == 8) {
            if (c < '0' || c > '7') return 0;
            d = (unsigned int)(c - '0');
        } else {
            if (!cc_is_digit(c)) return 0;
            d = (unsigned int)(c - '0');
        }
        val = val * (utility_u64_t)base + (utility_u64_t)d;
        i++;
    }
    *out = neg ? -(utility_i64_t)val : (utility_i64_t)val;
    return 1;
}

/* --- Internal Parser Cursor --- */
typedef struct {
    utility_cc_unit_t  *u;
    const ccc_pp_tok_t *toks;
    size_t              count;
    size_t              pos;
    char                ns_stack[UTILITY_CC_MAX_NS][64];
    size_t              ns_depth;
    int                 extern_c_depth;
    int                 had_error;
} cc_parser_t;

static void cc_emit_err(cc_parser_t *p, utility_u32_t code, utility_u32_t line, utility_u32_t col, const char *msg) {
    p->had_error = 1;
    (void)utility_diag_bag_emit(
        &p->u->pp.diag,
        UTILITY_DIAG_SEV_ERROR,
        code,
        p->u->file_id,
        line,
        col,
        1U,
        UTILITY_DIAG_NO_PARENT,
        msg,
        NULL
    );
}

static void *cc_arena_zalloc(utility_arena_t *arena, size_t sz) {
    void *ptr = NULL;
    if (utility_arena_alloc(arena, sz, &ptr) != UTILITY_SUCCESS || !ptr) {
        return NULL;
    }
    memset(ptr, 0, sz);
    return ptr;
}

static void cc_skip_ws(cc_parser_t *p) {
    while (p->pos < p->count) {
        ccc_pp_tok_kind_t k = p->toks[p->pos].kind;
        if (k == PP_TOK_NEWLINE || k == PP_TOK_EOF) {
            p->pos++;
        } else {
            break;
        }
    }
}

static const ccc_pp_tok_t *cc_peek(cc_parser_t *p) {
    cc_skip_ws(p);
    if (p->pos >= p->count) {
        return NULL;
    }
    return &p->toks[p->pos];
}

static const ccc_pp_tok_t *cc_peek_n(cc_parser_t *p, size_t n) {
    size_t idx = p->pos;
    size_t seen = 0U;
    while (idx < p->count) {
        ccc_pp_tok_kind_t k = p->toks[idx].kind;
        if (k == PP_TOK_NEWLINE || k == PP_TOK_EOF) {
            idx++;
            continue;
        }
        if (seen == n) {
            return &p->toks[idx];
        }
        seen++;
        idx++;
    }
    return NULL;
}

static const ccc_pp_tok_t *cc_next(cc_parser_t *p) {
    const ccc_pp_tok_t *t = cc_peek(p);
    if (t) {
        p->pos++;
    }
    return t;
}

static int cc_match_punct(cc_parser_t *p, const char *lit) {
    const ccc_pp_tok_t *t = cc_peek(p);
    if (t && t->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(t->text, lit)) {
        p->pos++;
        return 1;
    }
    return 0;
}

static int cc_match_ident(cc_parser_t *p, const char *lit) {
    const ccc_pp_tok_t *t = cc_peek(p);
    if (t && t->kind == PP_TOK_IDENT && cc_slice_eq_cstr(t->text, lit)) {
        p->pos++;
        return 1;
    }
    return 0;
}

static int cc_peek_is_colons(cc_parser_t *p) {
    const ccc_pp_tok_t *t0 = cc_peek(p);
    const ccc_pp_tok_t *t1 = cc_peek_n(p, 1U);
    if (t0 && t0->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(t0->text, "::")) {
        return 1;
    }
    if (t0 && t1 && t0->kind == PP_TOK_PUNCT && t1->kind == PP_TOK_PUNCT &&
        cc_slice_eq_cstr(t0->text, ":") && cc_slice_eq_cstr(t1->text, ":")) {
        return 1;
    }
    return 0;
}

static int cc_consume_colons(cc_parser_t *p) {
    const ccc_pp_tok_t *t0 = cc_peek(p);
    if (t0 && t0->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(t0->text, "::")) {
        p->pos++;
        return 1;
    }
    if (cc_peek_is_colons(p)) {
        (void)cc_next(p);
        (void)cc_next(p);
        return 1;
    }
    return 0;
}

static void cc_qualify_name(const cc_parser_t *p, const char *class_name, const char *leaf, char *out, size_t cap) {
    size_t i;
    out[0] = '\0';
    for (i = 0U; i < p->ns_depth; i++) {
        cc_append_str(out, cap, p->ns_stack[i]);
        cc_append_str(out, cap, "::");
    }
    if (class_name && class_name[0] != '\0') {
        cc_append_str(out, cap, class_name);
        cc_append_str(out, cap, "::");
    }
    cc_append_str(out, cap, leaf);
}

static void cc_flatten_symbol(const char *qualified, char *out, size_t cap) {
    size_t i = 0U;
    size_t o = 0U;
    if (!out || cap == 0U) return;
    while (qualified && qualified[i] != '\0' && o + 1U < cap) {
        if (qualified[i] == ':' && qualified[i + 1U] == ':') {
            out[o++] = '_';
            i += 2U;
        } else if (cc_is_alpha((unsigned char)qualified[i]) || cc_is_digit((unsigned char)qualified[i])) {
            out[o++] = qualified[i++];
        } else {
            out[o++] = '_';
            i++;
        }
    }
    out[o] = '\0';
}

/* Pre-scan token stream for hard-banned C++ bloat & STL references */
static int cc_is_stl_name(utility_slice_t s) {
    static const char *const banned_stl[] = {
        "string", "vector", "map", "unordered_map", "set", "unordered_set",
        "shared_ptr", "unique_ptr", "weak_ptr", "optional", "variant", "any",
        "function", "ostream", "istream", "iostream", "stringstream", "tuple",
        "array", "deque", "list", "span", "string_view"
    };
    size_t i;
    for (i = 0U; i < sizeof(banned_stl) / sizeof(banned_stl[0]); i++) {
        if (cc_slice_eq_cstr(s, banned_stl[i])) {
            return 1;
        }
    }
    return 0;
}

static void cc_scan_forbidden_tokens(cc_parser_t *p) {
    size_t i;
    for (i = 0U; i < p->count; i++) {
        const ccc_pp_tok_t *t = &p->toks[i];
        if (t->kind != PP_TOK_IDENT) {
            continue;
        }
        if (cc_slice_eq_cstr(t->text, "template")) {
            cc_emit_err(p, 5101U, t->line, t->col,
                "forbidden C++ bloat [NEG-G01]: 'template' is not permitted in medium C++20 FFI subset");
            return;
        }
        if (cc_slice_eq_cstr(t->text, "virtual")) {
            cc_emit_err(p, 5102U, t->line, t->col,
                "forbidden C++ bloat [NEG-G02]: 'virtual' methods are not permitted across FFI");
            return;
        }
        if (cc_slice_eq_cstr(t->text, "dynamic_cast")) {
            cc_emit_err(p, 5103U, t->line, t->col,
                "forbidden C++ bloat [NEG-G02]: 'dynamic_cast' / RTTI is not permitted across FFI");
            return;
        }
        if (cc_slice_eq_cstr(t->text, "operator")) {
            cc_emit_err(p, 5104U, t->line, t->col,
                "forbidden C++ bloat [NEG-G02]: operator overloading is not permitted in medium C++20 FFI subset");
            return;
        }
        if (cc_slice_eq_cstr(t->text, "std")) {
            /* Look ahead past whitespace for :: <stl_type> */
            size_t j = i + 1U;
            while (j < p->count && (p->toks[j].kind == PP_TOK_NEWLINE)) {
                j++;
            }
            if (j < p->count && p->toks[j].kind == PP_TOK_PUNCT &&
                (cc_slice_eq_cstr(p->toks[j].text, "::") || cc_slice_eq_cstr(p->toks[j].text, ":"))) {
                if (cc_slice_eq_cstr(p->toks[j].text, ":")) {
                    j++;
                    if (j < p->count && p->toks[j].kind == PP_TOK_PUNCT && cc_slice_eq_cstr(p->toks[j].text, ":")) {
                        j++;
                    }
                } else {
                    j++;
                }
                while (j < p->count && (p->toks[j].kind == PP_TOK_NEWLINE)) {
                    j++;
                }
                if (j < p->count && p->toks[j].kind == PP_TOK_IDENT && cc_is_stl_name(p->toks[j].text)) {
                    cc_emit_err(p, 5105U, t->line, t->col,
                        "forbidden C++ bloat [NEG-G02]: STL container/string type across FFI boundary is forbidden");
                    return;
                }
            }
        }
    }
}

/* Lookup typedef or record by simple or qualified name */
static ccc_c89_type_t *cc_lookup_named_type(const utility_cc_unit_t *u, const char *name) {
    const utility_cc_typedef_t *td;
    const utility_cc_record_t *rec;
    const utility_cc_enum_t *en;

    for (td = u->typedefs; td != NULL; td = td->next) {
        if (strcmp(td->name, name) == 0) {
            return td->c89_type;
        }
    }
    for (rec = u->records; rec != NULL; rec = rec->next) {
        if (strcmp(rec->qualified_name, name) == 0 || strcmp(rec->simple_name, name) == 0) {
            return rec->c89_type;
        }
    }
    for (en = u->enums; en != NULL; en = en->next) {
        if (strcmp(en->qualified_name, name) == 0) {
            return ccc_c89_type_prim((utility_arena_t *)&u->pp.arena, C89_TY_ENUM, C89_QUAL_NONE);
        }
    }
    return NULL;
}

static ccc_c89_type_t *cc_builtin_type_by_name(utility_arena_t *arena, const char *name, utility_u32_t quals) {
    if (strcmp(name, "void") == 0) return ccc_c89_type_prim(arena, C89_TY_VOID, quals);
    if (strcmp(name, "bool") == 0 || strcmp(name, "_Bool") == 0) return ccc_c89_type_prim(arena, C89_TY_UCHAR, quals);
    if (strcmp(name, "int8_t") == 0 || strcmp(name, "utility_i8_t") == 0) return ccc_c89_type_prim(arena, C89_TY_SCHAR, quals);
    if (strcmp(name, "uint8_t") == 0 || strcmp(name, "utility_u8_t") == 0) return ccc_c89_type_prim(arena, C89_TY_UCHAR, quals);
    if (strcmp(name, "int16_t") == 0 || strcmp(name, "utility_i16_t") == 0) return ccc_c89_type_prim(arena, C89_TY_SHORT, quals);
    if (strcmp(name, "uint16_t") == 0 || strcmp(name, "utility_u16_t") == 0) return ccc_c89_type_prim(arena, C89_TY_USHORT, quals);
    if (strcmp(name, "int32_t") == 0 || strcmp(name, "utility_i32_t") == 0 || strcmp(name, "utility_error_t") == 0) return ccc_c89_type_prim(arena, C89_TY_INT, quals);
    if (strcmp(name, "uint32_t") == 0 || strcmp(name, "utility_u32_t") == 0) return ccc_c89_type_prim(arena, C89_TY_UINT, quals);
    if (strcmp(name, "int64_t") == 0 || strcmp(name, "utility_i64_t") == 0 || strcmp(name, "ptrdiff_t") == 0 || strcmp(name, "ssize_t") == 0) return ccc_c89_type_prim(arena, C89_TY_LONG, quals);
    if (strcmp(name, "uint64_t") == 0 || strcmp(name, "utility_u64_t") == 0 || strcmp(name, "size_t") == 0 || strcmp(name, "uintptr_t") == 0) return ccc_c89_type_prim(arena, C89_TY_ULONG, quals);
    if (strcmp(name, "float") == 0) return ccc_c89_type_prim(arena, C89_TY_FLOAT, quals);
    if (strcmp(name, "double") == 0) return ccc_c89_type_prim(arena, C89_TY_DOUBLE, quals);
    return NULL;
}

utility_u32_t utility_cc_classify_type(const ccc_c89_type_t *t, const char *raw_name) {
    if (raw_name) {
        if (strcmp(raw_name, "utility_slice_t") == 0) return UTILITY_GLUE_VAL_SLICE;
        if (strcmp(raw_name, "bool") == 0) return UTILITY_GLUE_VAL_BOOL;
    }
    if (!t) {
        return UTILITY_GLUE_VAL_VOID;
    }
    switch (t->kind) {
        case C89_TY_VOID:   return UTILITY_GLUE_VAL_VOID;
        case C89_TY_CHAR:   return UTILITY_GLUE_VAL_I8;
        case C89_TY_SCHAR:  return UTILITY_GLUE_VAL_I8;
        case C89_TY_UCHAR:  return UTILITY_GLUE_VAL_U8;
        case C89_TY_SHORT:  return UTILITY_GLUE_VAL_I16;
        case C89_TY_USHORT: return UTILITY_GLUE_VAL_U16;
        case C89_TY_INT:    return UTILITY_GLUE_VAL_I32;
        case C89_TY_UINT:   return UTILITY_GLUE_VAL_U32;
        case C89_TY_LONG:   return UTILITY_GLUE_VAL_I64;
        case C89_TY_ULONG:  return UTILITY_GLUE_VAL_U64;
        case C89_TY_FLOAT:  return UTILITY_GLUE_VAL_F32;
        case C89_TY_DOUBLE:
        case C89_TY_LDOUBLE:return UTILITY_GLUE_VAL_F64;
        case C89_TY_ENUM:   return UTILITY_GLUE_VAL_I32;
        case C89_TY_PTR:
            if (t->base && (t->base->kind == C89_TY_CHAR || t->base->kind == C89_TY_SCHAR) &&
                (t->base->quals & C89_QUAL_CONST) != 0U) {
                return UTILITY_GLUE_VAL_CSTR;
            }
            if (t->base && (t->base->kind == C89_TY_STRUCT || t->base->kind == C89_TY_UNION)) {
                return UTILITY_GLUE_VAL_OPAQUE;
            }
            return UTILITY_GLUE_VAL_PTR;
        case C89_TY_STRUCT: return UTILITY_GLUE_VAL_STRUCT;
        case C89_TY_UNION:  return UTILITY_GLUE_VAL_UNION;
        case C89_TY_ARRAY:  return UTILITY_GLUE_VAL_ARRAY;
        default:            return UTILITY_GLUE_VAL_PTR;
    }
}

/* Parse a C89/C++20 type specifier (with optional pointers & const) */
static ccc_c89_type_t *cc_parse_type_spec(
    cc_parser_t *p,
    char *out_raw,
    size_t out_raw_cap,
    int *out_is_const,
    int *out_is_ptr
) {
    utility_u32_t quals = C89_QUAL_NONE;
    int is_signed = 0;
    int is_unsigned = 0;
    int is_short = 0;
    int long_count = 0;
    int saw_base = 0;
    ccc_c89_type_t *base = NULL;
    char raw_buf[128];

    raw_buf[0] = '\0';
    if (out_is_const) *out_is_const = 0;
    if (out_is_ptr) *out_is_ptr = 0;

    for (;;) {
        const ccc_pp_tok_t *t = cc_peek(p);
        if (!t || t->kind != PP_TOK_IDENT) {
            break;
        }
        if (cc_slice_eq_cstr(t->text, "const")) {
            quals |= C89_QUAL_CONST;
            if (out_is_const) *out_is_const = 1;
            p->pos++;
            continue;
        }
        if (cc_slice_eq_cstr(t->text, "volatile") ||
            cc_slice_eq_cstr(t->text, "inline") ||
            cc_slice_eq_cstr(t->text, "static") ||
            cc_slice_eq_cstr(t->text, "extern") ||
            cc_slice_eq_cstr(t->text, "constexpr")) {
            p->pos++;
            continue;
        }
        if (cc_slice_eq_cstr(t->text, "signed")) {
            is_signed = 1;
            saw_base = 1;
            p->pos++;
            continue;
        }
        if (cc_slice_eq_cstr(t->text, "unsigned")) {
            is_unsigned = 1;
            saw_base = 1;
            p->pos++;
            continue;
        }
        if (cc_slice_eq_cstr(t->text, "short")) {
            is_short = 1;
            saw_base = 1;
            p->pos++;
            continue;
        }
        if (cc_slice_eq_cstr(t->text, "long")) {
            long_count++;
            saw_base = 1;
            p->pos++;
            continue;
        }
        if (cc_slice_eq_cstr(t->text, "char")) {
            base = ccc_c89_type_prim(&p->u->pp.arena,
                is_unsigned ? C89_TY_UCHAR : (is_signed ? C89_TY_SCHAR : C89_TY_CHAR), quals);
            cc_copy_str(raw_buf, sizeof(raw_buf), "char", 4U);
            saw_base = 1;
            p->pos++;
            break;
        }
        if (cc_slice_eq_cstr(t->text, "int")) {
            saw_base = 1;
            p->pos++;
            continue;
        }
        if (cc_slice_eq_cstr(t->text, "struct") || cc_slice_eq_cstr(t->text, "union") ||
            cc_slice_eq_cstr(t->text, "class") || cc_slice_eq_cstr(t->text, "enum")) {
            int is_union = cc_slice_eq_cstr(t->text, "union");
            int is_enum = cc_slice_eq_cstr(t->text, "enum");
            const ccc_pp_tok_t *tag;
            p->pos++;
            tag = cc_peek(p);
            if (tag && tag->kind == PP_TOK_IDENT) {
                char tag_name[96];
                cc_copy_str(tag_name, sizeof(tag_name), tag->text.data, tag->text.len);
                cc_copy_str(raw_buf, sizeof(raw_buf), tag_name, strlen(tag_name));
                p->pos++;
                base = cc_lookup_named_type(p->u, tag_name);
                if (!base) {
                    if (is_enum) {
                        base = ccc_c89_type_prim(&p->u->pp.arena, C89_TY_ENUM, quals);
                    } else {
                        utility_sym_id_t tid = UTILITY_SYM_INVALID;
                        (void)utility_intern_cstr(&p->u->pp.intern, tag_name, &tid);
                        base = ccc_c89_type_record_new(&p->u->pp.arena,
                            is_union ? C89_TY_UNION : C89_TY_STRUCT, tid);
                    }
                }
                saw_base = 1;
            }
            break;
        }

        /* Qualified or simple identifier type name */
        if (!saw_base) {
            char qname[128];
            ccc_c89_type_t *bt;
            qname[0] = '\0';
            cc_copy_str(qname, sizeof(qname), t->text.data, t->text.len);
            p->pos++;
            while (cc_peek_is_colons(p)) {
                const ccc_pp_tok_t *seg;
                (void)cc_consume_colons(p);
                cc_append_str(qname, sizeof(qname), "::");
                seg = cc_peek(p);
                if (seg && seg->kind == PP_TOK_IDENT) {
                    char part[64];
                    cc_copy_str(part, sizeof(part), seg->text.data, seg->text.len);
                    cc_append_str(qname, sizeof(qname), part);
                    p->pos++;
                }
            }
            cc_copy_str(raw_buf, sizeof(raw_buf), qname, strlen(qname));
            /* Handle std::int32_t / std::size_t if prefix is std:: */
            if (strncmp(qname, "std::", 5U) == 0) {
                bt = cc_builtin_type_by_name(&p->u->pp.arena, qname + 5U, quals);
            } else {
                bt = cc_builtin_type_by_name(&p->u->pp.arena, qname, quals);
            }
            if (!bt) {
                bt = cc_lookup_named_type(p->u, qname);
            }
            if (!bt) {
                /* Treat unknown identifier in type position as opaque typedef/struct */
                utility_sym_id_t tid = UTILITY_SYM_INVALID;
                (void)utility_intern_cstr(&p->u->pp.intern, qname, &tid);
                bt = ccc_c89_type_record_new(&p->u->pp.arena, C89_TY_STRUCT, tid);
            }
            base = bt;
            saw_base = 1;
            break;
        }
        break;
    }

    if (!base && saw_base) {
        ccc_c89_type_kind_t k = C89_TY_INT;
        if (is_short) k = is_unsigned ? C89_TY_USHORT : C89_TY_SHORT;
        else if (long_count >= 1) k = is_unsigned ? C89_TY_ULONG : C89_TY_LONG;
        else k = is_unsigned ? C89_TY_UINT : C89_TY_INT;
        base = ccc_c89_type_prim(&p->u->pp.arena, k, quals);
        if (raw_buf[0] == '\0') {
            if (is_unsigned && long_count >= 1) cc_copy_str(raw_buf, sizeof(raw_buf), "unsigned long", 13U);
            else if (long_count >= 1) cc_copy_str(raw_buf, sizeof(raw_buf), "long", 4U);
            else if (is_unsigned) cc_copy_str(raw_buf, sizeof(raw_buf), "unsigned int", 12U);
            else cc_copy_str(raw_buf, sizeof(raw_buf), "int", 3U);
        }
    }

    if (base && quals != C89_QUAL_NONE && (base->quals & quals) != quals) {
        base = ccc_c89_type_with_quals(&p->u->pp.arena, base, base->quals | quals);
    }

    /* Trailing const before pointers */
    while (cc_match_ident(p, "const")) {
        if (base) {
            base = ccc_c89_type_with_quals(&p->u->pp.arena, base, base->quals | C89_QUAL_CONST);
        }
        if (out_is_const) *out_is_const = 1;
    }

    /* Pointer stars */
    while (cc_match_punct(p, "*")) {
        utility_u32_t pq = C89_QUAL_NONE;
        if (out_is_ptr) *out_is_ptr = 1;
        while (cc_match_ident(p, "const") || cc_match_ident(p, "volatile")) {
            pq |= C89_QUAL_CONST;
        }
        if (base) {
            base = ccc_c89_type_ptr(&p->u->pp.arena, base, pq);
        }
        cc_append_str(raw_buf, sizeof(raw_buf), "*");
    }

    if (out_raw && out_raw_cap > 0U) {
        cc_copy_str(out_raw, out_raw_cap, raw_buf, strlen(raw_buf));
    }
    return base;
}

static void cc_skip_balanced_block(cc_parser_t *p) {
    int depth = 0;
    if (!cc_match_punct(p, "{")) {
        return;
    }
    depth = 1;
    while (depth > 0) {
        const ccc_pp_tok_t *t = cc_next(p);
        if (!t) break;
        if (t->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(t->text, "{")) depth++;
        else if (t->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(t->text, "}")) depth--;
    }
}

static void cc_register_record(cc_parser_t *p, utility_cc_record_t *rec) {
    rec->next = NULL;
    if (!p->u->records) {
        p->u->records = rec;
        p->u->records_tail = rec;
    } else {
        p->u->records_tail->next = rec;
        p->u->records_tail = rec;
    }
    p->u->record_count++;
}

static void cc_register_func(cc_parser_t *p, utility_cc_func_t *fn) {
    fn->next = NULL;
    if (!p->u->funcs) {
        p->u->funcs = fn;
        p->u->funcs_tail = fn;
    } else {
        p->u->funcs_tail->next = fn;
        p->u->funcs_tail = fn;
    }
    p->u->func_count++;
}

static void cc_register_typedef(cc_parser_t *p, const char *name, ccc_c89_type_t *ty, utility_u32_t kind) {
    utility_cc_typedef_t *td = (utility_cc_typedef_t *)cc_arena_zalloc(
        &p->u->pp.arena, sizeof(utility_cc_typedef_t));
    if (!td) return;
    memset(td, 0, sizeof(*td));
    cc_copy_str(td->name, sizeof(td->name), name, strlen(name));
    td->c89_type = ty;
    td->val_kind = kind;
    if (!p->u->typedefs) {
        p->u->typedefs = td;
        p->u->typedefs_tail = td;
    } else {
        p->u->typedefs_tail->next = td;
        p->u->typedefs_tail = td;
    }
    p->u->typedef_count++;
}

/* Parse parameter list inside '(' ... ')' */
static int cc_parse_param_list(cc_parser_t *p, utility_cc_func_t *fn) {
    if (!cc_match_punct(p, "(")) {
        return 0;
    }
    if (cc_match_punct(p, ")")) {
        return 1;
    }
    /* Check single (void) */
    {
        const ccc_pp_tok_t *t0 = cc_peek(p);
        const ccc_pp_tok_t *t1 = cc_peek_n(p, 1U);
        if (t0 && t1 && t0->kind == PP_TOK_IDENT && cc_slice_eq_cstr(t0->text, "void") &&
            t1->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(t1->text, ")")) {
            (void)cc_next(p);
            (void)cc_next(p);
            return 1;
        }
    }
    while (p->pos < p->count) {
        const ccc_pp_tok_t *t = cc_peek(p);
        utility_cc_param_t *pm;
        ccc_c89_type_t *pty;
        char raw[128];
        int is_c = 0;
        int is_ptr = 0;

        if (!t) break;
        if (t->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(t->text, ")")) {
            p->pos++;
            return 1;
        }
        if (t->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(t->text, "...")) {
            fn->is_variadic = 1;
            p->pos++;
            (void)cc_match_punct(p, ")");
            return 1;
        }
        if (fn->param_count >= UTILITY_CC_MAX_PARAMS) {
            cc_emit_err(p, 5110U, t->line, t->col, "too many function parameters (>16)");
            return 0;
        }
        pm = &fn->params[fn->param_count];
        memset(pm, 0, sizeof(*pm));
        pty = cc_parse_type_spec(p, raw, sizeof(raw), &is_c, &is_ptr);
        if (!pty) {
            cc_emit_err(p, 5111U, t->line, t->col, "invalid parameter type in declaration");
            return 0;
        }
        pm->c89_type = pty;
        cc_copy_str(pm->type_str, sizeof(pm->type_str), raw, strlen(raw));
        pm->val_kind = utility_cc_classify_type(pty, raw);
        pm->is_const = is_c;
        pm->is_ptr = is_ptr;

        /* Optional parameter name */
        t = cc_peek(p);
        if (t && t->kind == PP_TOK_IDENT) {
            cc_copy_str(pm->name, sizeof(pm->name), t->text.data, t->text.len);
            p->pos++;
        } else {
            pm->name[0] = 'a';
            pm->name[1] = (char)('0' + (fn->param_count % 10U));
            pm->name[2] = '\0';
        }
        /* Optional default value `= expr` (skip) */
        if (cc_match_punct(p, "=")) {
            while (p->pos < p->count) {
                const ccc_pp_tok_t *dt = cc_peek(p);
                if (!dt || (dt->kind == PP_TOK_PUNCT &&
                    (cc_slice_eq_cstr(dt->text, ",") || cc_slice_eq_cstr(dt->text, ")")))) {
                    break;
                }
                p->pos++;
            }
        }
        fn->param_count++;
        if (cc_match_punct(p, ",")) {
            continue;
        }
        if (cc_match_punct(p, ")")) {
            return 1;
        }
        break;
    }
    return 0;
}

static void cc_parse_post_func_qualifiers(cc_parser_t *p, utility_cc_func_t *fn) {
    for (;;) {
        if (cc_match_ident(p, "const")) {
            fn->is_const_method = 1;
            continue;
        }
        if (cc_match_ident(p, "noexcept")) {
            fn->is_noexcept = 1;
            if (cc_match_punct(p, "(")) {
                const ccc_pp_tok_t *t = cc_peek(p);
                if (t && t->kind == PP_TOK_IDENT && cc_slice_eq_cstr(t->text, "false")) {
                    fn->is_noexcept = 0;
                }
                while (p->pos < p->count) {
                    const ccc_pp_tok_t *nt = cc_next(p);
                    if (!nt || (nt->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(nt->text, ")"))) break;
                }
            }
            continue;
        }
        break;
    }
    if (cc_peek(p) && cc_peek(p)->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(cc_peek(p)->text, "{")) {
        cc_skip_balanced_block(p);
    } else {
        (void)cc_match_punct(p, ";");
    }
}

/* Parse struct / union / class body */
static void cc_parse_record_decl(cc_parser_t *p, int is_class, int is_union, int is_typedef) {
    const ccc_pp_tok_t *t;
    char simple_name[96];
    char qname[UTILITY_CC_MAX_NAME];
    utility_sym_id_t tag_id = UTILITY_SYM_INVALID;
    utility_cc_record_t *rec;
    ccc_c89_type_t *recty;
    ccc_c89_field_t *fhead = NULL;
    ccc_c89_field_t *ftail = NULL;
    size_t fcount = 0U;
    utility_u32_t start_line = 0U;
    utility_u32_t start_col = 0U;

    simple_name[0] = '\0';
    t = cc_peek(p);
    if (t) {
        start_line = t->line;
        start_col = t->col;
    }
    if (t && t->kind == PP_TOK_IDENT) {
        cc_copy_str(simple_name, sizeof(simple_name), t->text.data, t->text.len);
        p->pos++;
    }

    /* Check inheritance list (reject multiple inheritance cleanly [NEG-G02]) */
    if (cc_match_punct(p, ":")) {
        int base_count = 0;
        while (p->pos < p->count) {
            const ccc_pp_tok_t *bt = cc_peek(p);
            if (!bt) break;
            if (bt->kind == PP_TOK_PUNCT && (cc_slice_eq_cstr(bt->text, "{") || cc_slice_eq_cstr(bt->text, ";"))) {
                break;
            }
            if (bt->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(bt->text, ",")) {
                base_count++;
                if (base_count >= 1) {
                    cc_emit_err(p, 5106U, bt->line, bt->col,
                        "forbidden C++ bloat [NEG-G02]: multiple inheritance is not permitted across FFI");
                    return;
                }
            }
            p->pos++;
        }
    }

    rec = (utility_cc_record_t *)cc_arena_zalloc(&p->u->pp.arena, sizeof(utility_cc_record_t));
    if (!rec) return;
    memset(rec, 0, sizeof(*rec));
    rec->is_union = is_union;
    rec->is_class = is_class;
    rec->line = start_line;
    rec->col = start_col;

    if (simple_name[0] != '\0') {
        cc_copy_str(rec->simple_name, sizeof(rec->simple_name), simple_name, strlen(simple_name));
        cc_qualify_name(p, NULL, simple_name, qname, sizeof(qname));
        cc_copy_str(rec->qualified_name, sizeof(rec->qualified_name), qname, strlen(qname));
        (void)utility_intern_cstr(&p->u->pp.intern, simple_name, &tag_id);
    }

    recty = ccc_c89_type_record_new(&p->u->pp.arena,
        is_union ? C89_TY_UNION : C89_TY_STRUCT, tag_id);
    rec->c89_type = recty;

    /* Forward declaration: `class Handle;` or `struct Ctx;` */
    if (cc_match_punct(p, ";")) {
        rec->is_opaque = 1;
        cc_register_record(p, rec);
        return;
    }

    if (!cc_match_punct(p, "{")) {
        /* Might be `struct Foo x;` or typedef alias */
        if (is_typedef && simple_name[0] != '\0') {
            const ccc_pp_tok_t *alias = cc_peek(p);
            if (alias && alias->kind == PP_TOK_IDENT) {
                char aname[96];
                cc_copy_str(aname, sizeof(aname), alias->text.data, alias->text.len);
                p->pos++;
                rec->is_opaque = 1;
                cc_register_record(p, rec);
                cc_register_typedef(p, aname, recty, UTILITY_GLUE_VAL_STRUCT);
                (void)cc_match_punct(p, ";");
            }
        }
        return;
    }

    /* Parse body: data fields and simple non-virtual methods */
    while (p->pos < p->count) {
        const ccc_pp_tok_t *mt = cc_peek(p);
        const ccc_pp_tok_t *mt1;
        ccc_c89_type_t *mty;
        char raw[128];
        int is_c = 0;
        int is_ptr = 0;

        if (!mt) {
            cc_emit_err(p, 5112U, start_line, start_col, "unterminated struct/class body");
            return;
        }
        if (mt->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(mt->text, "}")) {
            p->pos++;
            break;
        }
        /* Access specifiers: public: / private: / protected: */
        if (mt->kind == PP_TOK_IDENT &&
            (cc_slice_eq_cstr(mt->text, "public") ||
             cc_slice_eq_cstr(mt->text, "private") ||
             cc_slice_eq_cstr(mt->text, "protected"))) {
            p->pos++;
            (void)cc_match_punct(p, ":");
            continue;
        }
        /* Skip constructors/destructors cleanly */
        if ((mt->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(mt->text, "~")) ||
            (mt->kind == PP_TOK_IDENT && simple_name[0] != '\0' && cc_slice_eq_cstr(mt->text, simple_name) &&
             cc_peek_n(p, 1U) && cc_peek_n(p, 1U)->kind == PP_TOK_PUNCT &&
             cc_slice_eq_cstr(cc_peek_n(p, 1U)->text, "("))) {
            while (p->pos < p->count) {
                const ccc_pp_tok_t *sk = cc_peek(p);
                if (!sk) break;
                if (sk->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(sk->text, "{")) {
                    cc_skip_balanced_block(p);
                    break;
                }
                if (sk->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(sk->text, ";")) {
                    p->pos++;
                    break;
                }
                p->pos++;
            }
            continue;
        }

        mty = cc_parse_type_spec(p, raw, sizeof(raw), &is_c, &is_ptr);
        if (!mty) {
            p->pos++;
            continue;
        }
        mt = cc_peek(p);
        if (!mt || mt->kind != PP_TOK_IDENT) {
            /* Unnamed bitfield or stray punctuation */
            while (p->pos < p->count) {
                const ccc_pp_tok_t *sk = cc_next(p);
                if (!sk || (sk->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(sk->text, ";"))) break;
            }
            continue;
        }
        mt1 = cc_peek_n(p, 1U);
        if (mt1 && mt1->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(mt1->text, "(")) {
            /* Class method declaration */
            utility_cc_func_t *fn = (utility_cc_func_t *)cc_arena_zalloc(
                &p->u->pp.arena, sizeof(utility_cc_func_t));
            if (!fn) return;
            memset(fn, 0, sizeof(*fn));
            cc_copy_str(fn->class_name, sizeof(fn->class_name), rec->qualified_name, strlen(rec->qualified_name));
            cc_copy_str(fn->method_name, sizeof(fn->method_name), mt->text.data, mt->text.len);
            cc_qualify_name(p, simple_name, fn->method_name, fn->qualified_name, sizeof(fn->qualified_name));
            cc_flatten_symbol(fn->qualified_name, fn->c_symbol, sizeof(fn->c_symbol));
            cc_copy_str(fn->ret_type_str, sizeof(fn->ret_type_str), raw, strlen(raw));
            fn->ret_c89_type = mty;
            fn->ret_kind = utility_cc_classify_type(mty, raw);
            fn->is_method = 1;
            fn->is_extern_c = 0;
            fn->line = mt->line;
            fn->col = mt->col;
            p->pos++; /* consume method name */
            if (cc_parse_param_list(p, fn)) {
                cc_parse_post_func_qualifiers(p, fn);
                cc_register_func(p, fn);
            }
        } else {
            /* Data field */
            ccc_c89_field_t *fld = (ccc_c89_field_t *)cc_arena_zalloc(
                &p->u->pp.arena, sizeof(ccc_c89_field_t));
            utility_sym_id_t fid = UTILITY_SYM_INVALID;
            ccc_c89_type_t *fty = mty;

            if (!fld) return;
            memset(fld, 0, sizeof(*fld));
            (void)utility_intern_slice(&p->u->pp.intern, mt->text, &fid);
            fld->name_id = fid;
            p->pos++; /* consume field name */

            /* Array dimension [N] */
            if (cc_match_punct(p, "[")) {
                const ccc_pp_tok_t *nt = cc_peek(p);
                utility_i64_t alen = 0;
                if (nt && nt->kind == PP_TOK_PP_NUMBER && cc_parse_int_lit(nt->text, &alen) && alen > 0) {
                    p->pos++;
                    fty = ccc_c89_type_array(&p->u->pp.arena, fty, (size_t)alen, 1);
                }
                (void)cc_match_punct(p, "]");
            }
            /* Bitfield : W */
            if (cc_match_punct(p, ":")) {
                const ccc_pp_tok_t *wt = cc_peek(p);
                utility_i64_t bw = 0;
                if (wt && wt->kind == PP_TOK_PP_NUMBER && cc_parse_int_lit(wt->text, &bw) && bw >= 0) {
                    p->pos++;
                    fld->is_bitfield = 1;
                    fld->bit_width = (utility_u32_t)bw;
                }
            }
            fld->type = fty;
            if (!fhead) { fhead = fld; ftail = fld; }
            else { ftail->next = fld; ftail = fld; }
            fcount++;
            (void)cc_match_punct(p, ";");
        }
    }

    recty->fields = fhead;
    recty->field_count = fcount;
    (void)ccc_c89_type_layout_record(recty);

    if (is_typedef) {
        const ccc_pp_tok_t *alias = cc_peek(p);
        if (alias && alias->kind == PP_TOK_IDENT) {
            char aname[96];
            cc_copy_str(aname, sizeof(aname), alias->text.data, alias->text.len);
            p->pos++;
            if (rec->simple_name[0] == '\0') {
                cc_copy_str(rec->simple_name, sizeof(rec->simple_name), aname, strlen(aname));
                cc_qualify_name(p, NULL, aname, qname, sizeof(qname));
                cc_copy_str(rec->qualified_name, sizeof(rec->qualified_name), qname, strlen(qname));
            }
            cc_register_typedef(p, aname, recty, is_union ? UTILITY_GLUE_VAL_UNION : UTILITY_GLUE_VAL_STRUCT);
        }
    }
    (void)cc_match_punct(p, ";");
    cc_register_record(p, rec);
}

/* Parse enum / enum class */
static void cc_parse_enum_decl(cc_parser_t *p, int is_typedef) {
    utility_cc_enum_t *en;
    const ccc_pp_tok_t *t;
    char simple[96];
    char qname[UTILITY_CC_MAX_NAME];
    utility_i64_t next_val = 0;
    utility_cc_enum_val_t *vhead = NULL;
    utility_cc_enum_val_t *vtail = NULL;

    en = (utility_cc_enum_t *)cc_arena_zalloc(&p->u->pp.arena, sizeof(utility_cc_enum_t));
    if (!en) return;
    memset(en, 0, sizeof(*en));
    en->underlying_kind = UTILITY_GLUE_VAL_I32;
    en->size = 4U;
    simple[0] = '\0';

    if (cc_match_ident(p, "class") || cc_match_ident(p, "struct")) {
        en->is_enum_class = 1;
    }
    t = cc_peek(p);
    if (t && t->kind == PP_TOK_IDENT) {
        cc_copy_str(simple, sizeof(simple), t->text.data, t->text.len);
        p->pos++;
    }
    /* Optional underlying type `: uint32_t` */
    if (cc_match_punct(p, ":")) {
        char raw[128];
        ccc_c89_type_t *ut = cc_parse_type_spec(p, raw, sizeof(raw), NULL, NULL);
        if (ut) {
            en->underlying_kind = utility_cc_classify_type(ut, raw);
            en->size = ut->size > 0U ? ut->size : 4U;
        }
    }
    if (simple[0] != '\0') {
        cc_qualify_name(p, NULL, simple, qname, sizeof(qname));
        cc_copy_str(en->qualified_name, sizeof(en->qualified_name), qname, strlen(qname));
    }
    if (cc_match_punct(p, "{")) {
        while (p->pos < p->count) {
            const ccc_pp_tok_t *et = cc_peek(p);
            utility_cc_enum_val_t *ev;
            if (!et) break;
            if (et->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(et->text, "}")) {
                p->pos++;
                break;
            }
            if (et->kind != PP_TOK_IDENT) {
                p->pos++;
                continue;
            }
            ev = (utility_cc_enum_val_t *)cc_arena_zalloc(&p->u->pp.arena, sizeof(utility_cc_enum_val_t));
            if (!ev) return;
            memset(ev, 0, sizeof(*ev));
            cc_copy_str(ev->name, sizeof(ev->name), et->text.data, et->text.len);
            p->pos++;
            if (cc_match_punct(p, "=")) {
                int neg = 0;
                const ccc_pp_tok_t *vt;
                utility_i64_t parsed = 0;
                if (cc_match_punct(p, "-")) neg = 1;
                vt = cc_peek(p);
                if (vt && vt->kind == PP_TOK_PP_NUMBER && cc_parse_int_lit(vt->text, &parsed)) {
                    next_val = neg ? -parsed : parsed;
                    p->pos++;
                }
            }
            ev->value = next_val;
            next_val++;
            if (!vhead) { vhead = ev; vtail = ev; }
            else { vtail->next = ev; vtail = ev; }
            en->value_count++;
            (void)cc_match_punct(p, ",");
        }
    }
    en->values = vhead;
    if (is_typedef) {
        const ccc_pp_tok_t *alias = cc_peek(p);
        if (alias && alias->kind == PP_TOK_IDENT) {
            char aname[96];
            ccc_c89_type_t *ety = ccc_c89_type_prim(&p->u->pp.arena, C89_TY_ENUM, C89_QUAL_NONE);
            cc_copy_str(aname, sizeof(aname), alias->text.data, alias->text.len);
            p->pos++;
            if (en->qualified_name[0] == '\0') {
                cc_qualify_name(p, NULL, aname, en->qualified_name, sizeof(en->qualified_name));
            }
            cc_register_typedef(p, aname, ety, en->underlying_kind);
        }
    }
    (void)cc_match_punct(p, ";");
    if (!p->u->enums) { p->u->enums = en; p->u->enums_tail = en; }
    else { p->u->enums_tail->next = en; p->u->enums_tail = en; }
    p->u->enum_count++;
}

static void cc_parse_top_level(cc_parser_t *p, int stop_on_rbrace);

static void cc_parse_top_level(cc_parser_t *p, int stop_on_rbrace) {
    while (p->pos < p->count && !p->had_error) {
        const ccc_pp_tok_t *t = cc_peek(p);
        if (!t) break;
        if (t->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(t->text, "}")) {
            if (stop_on_rbrace) {
                p->pos++;
                return;
            }
            cc_emit_err(p, 5115U, t->line, t->col, "unexpected closing brace '}'");
            return;
        }
        if (t->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(t->text, ";")) {
            p->pos++;
            continue;
        }

        /* extern "C" { ... } or extern "C" <decl> */
        if (t->kind == PP_TOK_IDENT && cc_slice_eq_cstr(t->text, "extern")) {
            const ccc_pp_tok_t *t1 = cc_peek_n(p, 1U);
            if (t1 && t1->kind == PP_TOK_STR_LIT && cc_slice_eq_cstr(t1->text, "\"C\"")) {
                (void)cc_next(p);
                (void)cc_next(p);
                if (cc_match_punct(p, "{")) {
                    p->extern_c_depth++;
                    cc_parse_top_level(p, 1);
                    p->extern_c_depth--;
                    continue;
                } else {
                    /* Single extern "C" declaration */
                    p->extern_c_depth++;
                    {
                        const ccc_pp_tok_t *ft;
                        char raw[128];
                        int is_c = 0, is_ptr = 0;
                        ccc_c89_type_t *rty = cc_parse_type_spec(p, raw, sizeof(raw), &is_c, &is_ptr);
                        ft = cc_peek(p);
                        if (rty && ft && ft->kind == PP_TOK_IDENT) {
                            utility_cc_func_t *fn = (utility_cc_func_t *)cc_arena_zalloc(
                                &p->u->pp.arena, sizeof(utility_cc_func_t));
                            if (fn) {
                                memset(fn, 0, sizeof(*fn));
                                cc_copy_str(fn->qualified_name, sizeof(fn->qualified_name), ft->text.data, ft->text.len);
                                cc_copy_str(fn->c_symbol, sizeof(fn->c_symbol), ft->text.data, ft->text.len);
                                cc_copy_str(fn->ret_type_str, sizeof(fn->ret_type_str), raw, strlen(raw));
                                fn->ret_c89_type = rty;
                                fn->ret_kind = utility_cc_classify_type(rty, raw);
                                fn->is_extern_c = 1;
                                fn->line = ft->line;
                                fn->col = ft->col;
                                p->pos++;
                                if (cc_parse_param_list(p, fn)) {
                                    cc_parse_post_func_qualifiers(p, fn);
                                    cc_register_func(p, fn);
                                }
                            }
                        }
                    }
                    p->extern_c_depth--;
                    continue;
                }
            }
        }

        /* namespace A::B { ... } */
        if (t->kind == PP_TOK_IDENT && cc_slice_eq_cstr(t->text, "namespace")) {
            size_t pushed = 0U;
            p->pos++;
            for (;;) {
                const ccc_pp_tok_t *nt = cc_peek(p);
                if (nt && nt->kind == PP_TOK_IDENT) {
                    if (p->ns_depth < UTILITY_CC_MAX_NS) {
                        cc_copy_str(p->ns_stack[p->ns_depth], sizeof(p->ns_stack[0]), nt->text.data, nt->text.len);
                        p->ns_depth++;
                        pushed++;
                    }
                    p->pos++;
                }
                if (!cc_consume_colons(p)) break;
            }
            if (!cc_match_punct(p, "{")) {
                cc_emit_err(p, 5116U, t->line, t->col, "expected '{' after namespace declaration");
                return;
            }
            cc_parse_top_level(p, 1);
            p->ns_depth -= pushed;
            continue;
        }

        /* typedef */
        if (t->kind == PP_TOK_IDENT && cc_slice_eq_cstr(t->text, "typedef")) {
            const ccc_pp_tok_t *nt;
            p->pos++;
            nt = cc_peek(p);
            if (nt && nt->kind == PP_TOK_IDENT && cc_slice_eq_cstr(nt->text, "struct")) {
                p->pos++;
                cc_parse_record_decl(p, 0, 0, 1);
                continue;
            }
            if (nt && nt->kind == PP_TOK_IDENT && cc_slice_eq_cstr(nt->text, "union")) {
                p->pos++;
                cc_parse_record_decl(p, 0, 1, 1);
                continue;
            }
            if (nt && nt->kind == PP_TOK_IDENT && cc_slice_eq_cstr(nt->text, "enum")) {
                p->pos++;
                cc_parse_enum_decl(p, 1);
                continue;
            }
            {
                char raw[128];
                ccc_c89_type_t *ty = cc_parse_type_spec(p, raw, sizeof(raw), NULL, NULL);
                const ccc_pp_tok_t *alias = cc_peek(p);
                if (ty && alias && alias->kind == PP_TOK_IDENT) {
                    char aname[96];
                    cc_copy_str(aname, sizeof(aname), alias->text.data, alias->text.len);
                    p->pos++;
                    cc_register_typedef(p, aname, ty, utility_cc_classify_type(ty, raw));
                }
                while (p->pos < p->count) {
                    const ccc_pp_tok_t *sk = cc_next(p);
                    if (!sk || (sk->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(sk->text, ";"))) break;
                }
            }
            continue;
        }

        /* struct / union / class / enum */
        if (t->kind == PP_TOK_IDENT && cc_slice_eq_cstr(t->text, "struct")) {
            p->pos++;
            cc_parse_record_decl(p, 0, 0, 0);
            continue;
        }
        if (t->kind == PP_TOK_IDENT && cc_slice_eq_cstr(t->text, "union")) {
            p->pos++;
            cc_parse_record_decl(p, 0, 1, 0);
            continue;
        }
        if (t->kind == PP_TOK_IDENT && cc_slice_eq_cstr(t->text, "class")) {
            p->pos++;
            cc_parse_record_decl(p, 1, 0, 0);
            continue;
        }
        if (t->kind == PP_TOK_IDENT && cc_slice_eq_cstr(t->text, "enum")) {
            p->pos++;
            cc_parse_enum_decl(p, 0);
            continue;
        }

        /* Function declaration or variable */
        {
            char raw[128];
            int is_c = 0, is_ptr = 0;
            ccc_c89_type_t *rty = cc_parse_type_spec(p, raw, sizeof(raw), &is_c, &is_ptr);
            const ccc_pp_tok_t *nt = cc_peek(p);
            const ccc_pp_tok_t *nt1;

            if (!rty || !nt || nt->kind != PP_TOK_IDENT) {
                /* Recover safely on malformed tokens */
                if (!rty) {
                    cc_emit_err(p, 5117U, t->line, t->col, "unexpected token in C/C++ header declaration");
                }
                p->pos++;
                continue;
            }
            nt1 = cc_peek_n(p, 1U);
            if (nt1 && nt1->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(nt1->text, "(")) {
                utility_cc_func_t *fn = (utility_cc_func_t *)cc_arena_zalloc(
                    &p->u->pp.arena, sizeof(utility_cc_func_t));
                char leaf[96];
                if (!fn) return;
                memset(fn, 0, sizeof(*fn));
                cc_copy_str(leaf, sizeof(leaf), nt->text.data, nt->text.len);
                if (p->extern_c_depth > 0) {
                    cc_copy_str(fn->qualified_name, sizeof(fn->qualified_name), leaf, strlen(leaf));
                    cc_copy_str(fn->c_symbol, sizeof(fn->c_symbol), leaf, strlen(leaf));
                    fn->is_extern_c = 1;
                } else {
                    cc_qualify_name(p, NULL, leaf, fn->qualified_name, sizeof(fn->qualified_name));
                    cc_flatten_symbol(fn->qualified_name, fn->c_symbol, sizeof(fn->c_symbol));
                    fn->is_extern_c = (p->ns_depth == 0U) ? 1 : 0;
                }
                cc_copy_str(fn->ret_type_str, sizeof(fn->ret_type_str), raw, strlen(raw));
                fn->ret_c89_type = rty;
                fn->ret_kind = utility_cc_classify_type(rty, raw);
                fn->line = nt->line;
                fn->col = nt->col;
                p->pos++;
                if (cc_parse_param_list(p, fn)) {
                    cc_parse_post_func_qualifiers(p, fn);
                    cc_register_func(p, fn);
                } else {
                    cc_emit_err(p, 5118U, nt->line, nt->col, "malformed parameter list in function declaration");
                }
            } else {
                /* Global variable / constant declaration — skip to ';' */
                while (p->pos < p->count) {
                    const ccc_pp_tok_t *sk = cc_next(p);
                    if (!sk || (sk->kind == PP_TOK_PUNCT && cc_slice_eq_cstr(sk->text, ";"))) break;
                }
            }
        }
    }
}

utility_error_t utility_cc_unit_init(utility_cc_unit_t *u, const ccc_pp_cfg_t *pp_cfg) {
    utility_error_t err;
    if (!u) return UTILITY_ERROR_NULL_POINTER;
    memset(u, 0, sizeof(*u));
    err = ccc_pp_init(&u->pp, pp_cfg);
    if (err != UTILITY_SUCCESS) return err;
    u->initialized = 1;
    return UTILITY_SUCCESS;
}

void utility_cc_unit_destroy(utility_cc_unit_t *u) {
    if (!u || !u->initialized) return;
    ccc_pp_destroy(&u->pp);
    memset(u, 0, sizeof(*u));
}

utility_error_t utility_cc_parse_mem(
    utility_cc_unit_t *u,
    const char *src,
    size_t src_len,
    const char *filename
) {
    utility_error_t err;
    cc_parser_t p;
    utility_slice_t sl;

    if (!u || !u->initialized || !src) return UTILITY_ERROR_NULL_POINTER;
    (void)utility_intern_cstr(&u->pp.intern, filename ? filename : "<memory>", &u->file_id);
    sl.data = src;
    sl.len = src_len;
    err = ccc_pp_run_mem(&u->pp, filename ? filename : "<memory>", sl);
    if (err != UTILITY_SUCCESS) return err;

    memset(&p, 0, sizeof(p));
    p.u = u;
    p.toks = u->pp.output.items;
    p.count = u->pp.output.count;
    p.pos = 0U;

    cc_scan_forbidden_tokens(&p);
    if (p.had_error || utility_diag_bag_has_errors(&u->pp.diag)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    cc_parse_top_level(&p, 0);
    if (p.had_error || utility_diag_bag_has_errors(&u->pp.diag)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    return UTILITY_SUCCESS;
}

utility_error_t utility_cc_parse_file(utility_cc_unit_t *u, const char *path) {
    utility_error_t err;
    cc_parser_t p;

    if (!u || !u->initialized || !path) return UTILITY_ERROR_NULL_POINTER;
    (void)utility_intern_cstr(&u->pp.intern, path, &u->file_id);
    err = ccc_pp_run_file(&u->pp, path);
    if (err != UTILITY_SUCCESS) return err;

    memset(&p, 0, sizeof(p));
    p.u = u;
    p.toks = u->pp.output.items;
    p.count = u->pp.output.count;
    p.pos = 0U;

    cc_scan_forbidden_tokens(&p);
    if (p.had_error || utility_diag_bag_has_errors(&u->pp.diag)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    cc_parse_top_level(&p, 0);
    if (p.had_error || utility_diag_bag_has_errors(&u->pp.diag)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    return UTILITY_SUCCESS;
}

const utility_cc_func_t *utility_cc_find_func(const utility_cc_unit_t *u, const char *name) {
    const utility_cc_func_t *f;
    if (!u || !name) return NULL;
    for (f = u->funcs; f != NULL; f = f->next) {
        if (strcmp(f->qualified_name, name) == 0 || strcmp(f->c_symbol, name) == 0) {
            return f;
        }
    }
    return NULL;
}

const utility_cc_record_t *utility_cc_find_record(const utility_cc_unit_t *u, const char *name) {
    const utility_cc_record_t *r;
    if (!u || !name) return NULL;
    for (r = u->records; r != NULL; r = r->next) {
        if (strcmp(r->qualified_name, name) == 0 || strcmp(r->simple_name, name) == 0) {
            return r;
        }
    }
    return NULL;
}

const utility_cc_enum_t *utility_cc_find_enum(const utility_cc_unit_t *u, const char *name) {
    const utility_cc_enum_t *e;
    if (!u || !name) return NULL;
    for (e = u->enums; e != NULL; e = e->next) {
        if (strcmp(e->qualified_name, name) == 0) {
            return e;
        }
    }
    return NULL;
}
