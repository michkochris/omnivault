/******************************************************************************
- Filename:    utility_glue_spec_parser.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Declarative `.glue` Contract Parser & Unified Glue IR
               Builder for `ccc_glue`.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_glue_spec_parser.h"
#include <string.h>

static int gl_is_space(unsigned char c) {
    return (c == ' ' || c == '\t' || c == '\r' || c == '\n');
}

static int gl_is_ident(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == ':';
}

static void gl_copy(char *dst, size_t cap, const char *src, size_t len) {
    size_t n;
    if (!dst || cap == 0U) return;
    if (!src) { dst[0] = '\0'; return; }
    n = (len >= cap) ? (cap - 1U) : len;
    if (n > 0U) memcpy(dst, src, n);
    dst[n] = '\0';
}

static void gl_trim(const char *s, size_t len, const char **out_p, size_t *out_n) {
    size_t a = 0U;
    size_t b = len;
    while (a < b && gl_is_space((unsigned char)s[a])) a++;
    while (b > a && gl_is_space((unsigned char)s[b - 1U])) b--;
    *out_p = s + a;
    *out_n = b - a;
}

static int gl_parse_u64(const char *s, size_t len, utility_u64_t *out) {
    size_t i = 0U;
    utility_u64_t v = 0U;
    int base = 10;
    if (!s || len == 0U || !out) return 0;
    if (len > 2U && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        i = 2U;
    }
    while (i < len) {
        unsigned char c = (unsigned char)s[i];
        unsigned int d;
        if (c == 'u' || c == 'U' || c == 'l' || c == 'L') break;
        if (base == 16) {
            if (c >= '0' && c <= '9') d = (unsigned int)(c - '0');
            else if (c >= 'a' && c <= 'f') d = (unsigned int)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') d = (unsigned int)(c - 'A' + 10);
            else return 0;
        } else {
            if (c < '0' || c > '9') return 0;
            d = (unsigned int)(c - '0');
        }
        v = v * (utility_u64_t)base + (utility_u64_t)d;
        i++;
    }
    *out = v;
    return 1;
}

static int gl_contains_token(const char *line, size_t len, const char *needle) {
    size_t nlen = strlen(needle);
    size_t i;
    if (nlen == 0U || len < nlen) return 0;
    for (i = 0U; i + nlen <= len; i++) {
        if (memcmp(line + i, needle, nlen) == 0) {
            /* If needle starts/ends with ident char, require word boundaries */
            int ok_l = (i == 0U) || !gl_is_ident((unsigned char)needle[0]) || !gl_is_ident((unsigned char)line[i - 1U]);
            int ok_r = (i + nlen == len) || !gl_is_ident((unsigned char)needle[nlen - 1U]) || !gl_is_ident((unsigned char)line[i + nlen]);
            if (ok_l && ok_r) return 1;
        }
    }
    return 0;
}

static void gl_emit_err(
    utility_diag_bag_t *diag,
    utility_sym_id_t file_id,
    utility_u32_t code,
    utility_u32_t line,
    const char *msg
) {
    if (!diag) return;
    (void)utility_diag_bag_emit(
        diag,
        UTILITY_DIAG_SEV_ERROR,
        code,
        file_id,
        line,
        1U,
        1U,
        UTILITY_DIAG_NO_PARENT,
        msg,
        NULL
    );
}

static int gl_check_forbidden_line(
    const char *line,
    size_t len,
    utility_u32_t lineno,
    utility_sym_id_t file_id,
    utility_diag_bag_t *diag
) {
    static const char *const perl5_banned[] = {
        "dTHX", "pTHX", "pTHX_", "aTHX", "aTHX_", "dSP", "ST(", "SV *", "SV*", "croak(", "XSUB.h"
    };
    static const char *const py_eval_banned[] = {
        "PyObject", "Py_INCREF", "Py_DECREF", "cdef", ".pyx", "cython", "eval"
    };
    size_t i;

    for (i = 0U; i < sizeof(perl5_banned) / sizeof(perl5_banned[0]); i++) {
        if (gl_contains_token(line, len, perl5_banned[i])) {
            gl_emit_err(diag, file_id, 5201U, lineno,
                "forbidden legacy Perl 5 XS construct [NEG-G03] in .glue spec");
            return 1;
        }
    }
    for (i = 0U; i < sizeof(py_eval_banned) / sizeof(py_eval_banned[0]); i++) {
        if (gl_contains_token(line, len, py_eval_banned[i])) {
            gl_emit_err(diag, file_id, 5202U, lineno,
                "forbidden Python/Cython or executable eval construct [NEG-G04] in .glue spec");
            return 1;
        }
    }
    return 0;
}

utility_error_t utility_glue_spec_parse(
    const char *src,
    size_t src_len,
    const char *filename,
    utility_glue_spec_t *out_spec,
    utility_diag_bag_t *diag,
    utility_intern_t *intern
) {
    size_t pos = 0U;
    utility_u32_t lineno = 0U;
    utility_sym_id_t file_id = UTILITY_SYM_INVALID;
    int had_err = 0;

    if (!src || !out_spec) return UTILITY_ERROR_NULL_POINTER;
    memset(out_spec, 0, sizeof(*out_spec));
    if (intern) {
        (void)utility_intern_cstr(intern, filename ? filename : "<spec.glue>", &file_id);
    }

    while (pos < src_len) {
        size_t line_start = pos;
        size_t line_end;
        const char *tline;
        size_t tlen;
        const char *eq;
        const char *kptr;
        size_t klen;
        const char *vptr;
        size_t vlen;

        lineno++;
        while (pos < src_len && src[pos] != '\n') pos++;
        line_end = pos;
        if (pos < src_len && src[pos] == '\n') pos++;

        gl_trim(src + line_start, line_end - line_start, &tline, &tlen);
        if (tlen == 0U || tline[0] == '#') continue;
        if (tlen >= 2U && tline[0] == '/' && tline[1] == '/') continue;

        if (gl_check_forbidden_line(tline, tlen, lineno, file_id, diag)) {
            had_err = 1;
            continue;
        }

        eq = (const char *)memchr(tline, '=', tlen);
        if (!eq) {
            gl_emit_err(diag, file_id, 5203U, lineno, "expected KEY = VALUE directive in .glue spec");
            had_err = 1;
            continue;
        }

        gl_trim(tline, (size_t)(eq - tline), &kptr, &klen);
        gl_trim(eq + 1, tlen - (size_t)(eq - tline) - 1U, &vptr, &vlen);

        if (klen == 11U && memcmp(kptr, "GLUE_MODULE", 11U) == 0) {
            gl_copy(out_spec->module_name, sizeof(out_spec->module_name), vptr, vlen);
        } else if (klen == 6U && memcmp(kptr, "HEADER", 6U) == 0) {
            if (vlen >= 2U && vptr[0] == '"' && vptr[vlen - 1U] == '"') {
                vptr++; vlen -= 2U;
            }
            if (out_spec->header_count < UTILITY_GLUE_MAX_HEADERS) {
                gl_copy(out_spec->headers[out_spec->header_count], sizeof(out_spec->headers[0]), vptr, vlen);
                out_spec->header_count++;
            }
        } else if (klen == 10U && memcmp(kptr, "CPP_HEADER", 10U) == 0) {
            if (vlen >= 2U && vptr[0] == '"' && vptr[vlen - 1U] == '"') {
                vptr++; vlen -= 2U;
            }
            if (out_spec->cpp_header_count < UTILITY_GLUE_MAX_HEADERS) {
                gl_copy(out_spec->cpp_headers[out_spec->cpp_header_count], sizeof(out_spec->cpp_headers[0]), vptr, vlen);
                out_spec->cpp_header_count++;
            }
        } else if (klen == 6U && memcmp(kptr, "TARGET", 6U) == 0) {
            size_t i = 0U;
            while (i < vlen) {
                size_t seg_start = i;
                const char *sp;
                size_t sl;
                while (i < vlen && vptr[i] != ',') i++;
                gl_trim(vptr + seg_start, i - seg_start, &sp, &sl);
                if (i < vlen && vptr[i] == ',') i++;
                if (sl == 5U && memcmp(sp, "perlz", 5U) == 0) out_spec->targets |= UTILITY_GLUE_TARGET_PERLZ;
                else if (sl == 4U && memcmp(sp, "luaz", 4U) == 0) out_spec->targets |= UTILITY_GLUE_TARGET_LUAZ;
                else if (sl == 8U && memcmp(sp, "cc_guard", 8U) == 0) out_spec->targets |= UTILITY_GLUE_TARGET_CC_GUARD;
                else if (sl == 10U && memcmp(sp, "struct_ffi", 10U) == 0) out_spec->targets |= UTILITY_GLUE_TARGET_STRUCT_FFI;
                else if (sl > 0U) {
                    gl_emit_err(diag, file_id, 5204U, lineno, "unsupported TARGET in .glue spec (allowed: perlz, luaz, cc_guard, struct_ffi)");
                    had_err = 1;
                }
            }
        } else if (klen == 6U && memcmp(kptr, "OPAQUE", 6U) == 0) {
            /* OPAQUE = demo_ctx_t TAG = 0x44454D4F00000001ULL */
            const char *tag_eq = (const char *)memchr(vptr, '=', vlen);
            if (!tag_eq) {
                gl_emit_err(diag, file_id, 5205U, lineno, "OPAQUE directive requires 'TAG = <u64>'");
                had_err = 1;
            } else if (out_spec->opaque_count < UTILITY_GLUE_MAX_OPAQUES) {
                const char *tp;
                size_t tl;
                const char *gp;
                size_t gl;
                size_t sp_i = 0U;
                utility_u64_t tagv = 0U;
                gl_trim(vptr, (size_t)(tag_eq - vptr), &tp, &tl);
                /* Strip trailing TAG keyword */
                while (sp_i < tl && !gl_is_space((unsigned char)tp[sp_i])) sp_i++;
                gl_trim(tag_eq + 1, vlen - (size_t)(tag_eq - vptr) - 1U, &gp, &gl);
                if (!gl_parse_u64(gp, gl, &tagv) || tagv == 0U) {
                    gl_emit_err(diag, file_id, 5206U, lineno, "invalid non-zero 64-bit TAG in OPAQUE directive");
                    had_err = 1;
                } else {
                    gl_copy(out_spec->opaques[out_spec->opaque_count].type_name,
                            sizeof(out_spec->opaques[0].type_name), tp, sp_i);
                    out_spec->opaques[out_spec->opaque_count].tag = tagv;
                    out_spec->opaque_count++;
                }
            }
        } else if (klen == 10U && memcmp(kptr, "SLICE_PAIR", 10U) == 0) {
            /* SLICE_PAIR = demo_hash(data_ptr, data_len) */
            const char *lp = (const char *)memchr(vptr, '(', vlen);
            const char *rp = (const char *)memchr(vptr, ')', vlen);
            const char *cm;
            if (!lp || !rp || rp <= lp) {
                gl_emit_err(diag, file_id, 5207U, lineno, "SLICE_PAIR requires fn(ptr_param, len_param)");
                had_err = 1;
            } else if (out_spec->slice_pair_count < UTILITY_GLUE_MAX_SLICE_PAIRS) {
                cm = (const char *)memchr(lp + 1, ',', (size_t)(rp - lp - 1));
                if (!cm) {
                    gl_emit_err(diag, file_id, 5208U, lineno, "SLICE_PAIR requires comma-separated (ptr, len)");
                    had_err = 1;
                } else {
                    const char *fp, *pp, *np;
                    size_t fl, pl, nl;
                    utility_glue_slice_pair_t *sp_rec = &out_spec->slice_pairs[out_spec->slice_pair_count];
                    gl_trim(vptr, (size_t)(lp - vptr), &fp, &fl);
                    gl_trim(lp + 1, (size_t)(cm - lp - 1), &pp, &pl);
                    gl_trim(cm + 1, (size_t)(rp - cm - 1), &np, &nl);
                    gl_copy(sp_rec->fn_name, sizeof(sp_rec->fn_name), fp, fl);
                    gl_copy(sp_rec->ptr_param, sizeof(sp_rec->ptr_param), pp, pl);
                    gl_copy(sp_rec->len_param, sizeof(sp_rec->len_param), np, nl);
                    out_spec->slice_pair_count++;
                }
            }
        } else if (klen == 10U && memcmp(kptr, "CSTR_NONUL", 10U) == 0) {
            /* CSTR_NONUL = demo_open(path_cstr) */
            const char *lp = (const char *)memchr(vptr, '(', vlen);
            const char *rp = (const char *)memchr(vptr, ')', vlen);
            if (!lp || !rp || rp <= lp) {
                gl_emit_err(diag, file_id, 5209U, lineno, "CSTR_NONUL requires fn(param_name)");
                had_err = 1;
            } else if (out_spec->cstr_nonul_count < UTILITY_GLUE_MAX_NONUL) {
                const char *fp, *pp;
                size_t fl, pl;
                utility_glue_cstr_nonul_t *cn = &out_spec->cstr_nonuls[out_spec->cstr_nonul_count];
                gl_trim(vptr, (size_t)(lp - vptr), &fp, &fl);
                gl_trim(lp + 1, (size_t)(rp - lp - 1), &pp, &pl);
                gl_copy(cn->fn_name, sizeof(cn->fn_name), fp, fl);
                gl_copy(cn->param_name, sizeof(cn->param_name), pp, pl);
                out_spec->cstr_nonul_count++;
            }
        } else if (klen == 4U && memcmp(kptr, "BIND", 4U) == 0) {
            size_t i = 0U;
            while (i < vlen) {
                size_t seg_start = i;
                const char *bp;
                size_t bl;
                while (i < vlen && vptr[i] != ',') i++;
                gl_trim(vptr + seg_start, i - seg_start, &bp, &bl);
                if (i < vlen && vptr[i] == ',') i++;
                if (bl > 0U && out_spec->bind_count < UTILITY_GLUE_MAX_BINDS) {
                    gl_copy(out_spec->binds[out_spec->bind_count], sizeof(out_spec->binds[0]), bp, bl);
                    out_spec->bind_count++;
                }
            }
        } else {
            gl_emit_err(diag, file_id, 5210U, lineno, "unknown directive in .glue spec");
            had_err = 1;
        }
    }

    if (!had_err && out_spec->module_name[0] == '\0') {
        gl_emit_err(diag, file_id, 5211U, 1U, "missing GLUE_MODULE directive in .glue spec");
        had_err = 1;
    }
    return had_err ? UTILITY_ERROR_INVALID_INPUT : UTILITY_SUCCESS;
}

utility_u64_t utility_glue_lookup_opaque_tag(const utility_glue_spec_t *spec, const char *type_name) {
    utility_u32_t i;
    char clean[96];
    size_t len;

    if (!spec || !type_name) return 0U;
    /* Strip trailing '*' if present */
    len = strlen(type_name);
    while (len > 0U && (type_name[len - 1U] == '*' || type_name[len - 1U] == ' ')) {
        len--;
    }
    gl_copy(clean, sizeof(clean), type_name, len);
    for (i = 0U; i < spec->opaque_count; i++) {
        const char *q = spec->opaques[i].type_name;
        const char *leaf = q;
        const char *scan = q;
        if (strcmp(q, clean) == 0) {
            return spec->opaques[i].tag;
        }
        while (*scan != '\0') {
            if (scan[0] == ':' && scan[1] == ':') {
                leaf = scan + 2;
                scan += 2;
                continue;
            }
            scan++;
        }
        if (leaf != q && strcmp(leaf, clean) == 0) {
            return spec->opaques[i].tag;
        }
    }
    return 0U;
}

static const utility_glue_slice_pair_t *gl_find_slice_pair(
    const utility_glue_spec_t *spec,
    const char *fn_name,
    const char *ptr_param
) {
    utility_u32_t i;
    for (i = 0U; i < spec->slice_pair_count; i++) {
        if (strcmp(spec->slice_pairs[i].fn_name, fn_name) == 0 &&
            strcmp(spec->slice_pairs[i].ptr_param, ptr_param) == 0) {
            return &spec->slice_pairs[i];
        }
    }
    return NULL;
}

static int gl_is_slice_len_param(
    const utility_glue_spec_t *spec,
    const char *fn_name,
    const char *param_name
) {
    utility_u32_t i;
    for (i = 0U; i < spec->slice_pair_count; i++) {
        if (strcmp(spec->slice_pairs[i].fn_name, fn_name) == 0 &&
            strcmp(spec->slice_pairs[i].len_param, param_name) == 0) {
            return 1;
        }
    }
    return 0;
}

static int gl_is_cstr_nonul(
    const utility_glue_spec_t *spec,
    const char *fn_name,
    const char *param_name
) {
    utility_u32_t i;
    for (i = 0U; i < spec->cstr_nonul_count; i++) {
        if (strcmp(spec->cstr_nonuls[i].fn_name, fn_name) == 0 &&
            strcmp(spec->cstr_nonuls[i].param_name, param_name) == 0) {
            return 1;
        }
    }
    return 0;
}

static void gl_leaf_name(const char *qualified, char *out, size_t cap) {
    const char *last = qualified;
    const char *p = qualified;
    while (p && *p) {
        if (p[0] == ':' && p[1] == ':') {
            last = p + 2;
            p += 2;
        } else {
            p++;
        }
    }
    gl_copy(out, cap, last ? last : "", last ? strlen(last) : 0U);
}

utility_error_t utility_glue_ir_init(utility_glue_ir_t *ir, const ccc_pp_cfg_t *pp_cfg) {
    utility_error_t err;
    if (!ir) return UTILITY_ERROR_NULL_POINTER;
    memset(ir, 0, sizeof(*ir));
    err = utility_cc_unit_init(&ir->cc, pp_cfg);
    if (err != UTILITY_SUCCESS) return err;
    ir->initialized = 1;
    return UTILITY_SUCCESS;
}

void utility_glue_ir_destroy(utility_glue_ir_t *ir) {
    if (!ir || !ir->initialized) return;
    utility_cc_unit_destroy(&ir->cc);
    memset(ir, 0, sizeof(*ir));
}

utility_error_t utility_glue_ir_build(
    utility_glue_ir_t *ir,
    const char *spec_src,
    size_t spec_len,
    const char *spec_filename,
    const char *const *extra_header_srcs,
    const char *const *extra_header_names,
    size_t extra_header_count
) {
    utility_error_t err;
    size_t i;
    utility_u32_t bi;

    if (!ir || !ir->initialized || !spec_src) return UTILITY_ERROR_NULL_POINTER;

    err = utility_glue_spec_parse(
        spec_src, spec_len, spec_filename, &ir->spec, &ir->cc.pp.diag, &ir->cc.pp.intern);
    if (err != UTILITY_SUCCESS) return err;

    /* Parse any in-memory headers provided by caller */
    for (i = 0U; i < extra_header_count; i++) {
        if (extra_header_srcs && extra_header_srcs[i]) {
            const char *hname = (extra_header_names && extra_header_names[i]) ? extra_header_names[i] : "<header>";
            err = utility_cc_parse_mem(&ir->cc, extra_header_srcs[i], strlen(extra_header_srcs[i]), hname);
            if (err != UTILITY_SUCCESS) return err;
        }
    }

    /* If no in-memory headers were passed, parse disk headers referenced by .glue */
    if (extra_header_count == 0U) {
        for (i = 0U; i < (size_t)ir->spec.header_count; i++) {
            err = utility_cc_parse_file(&ir->cc, ir->spec.headers[i]);
            if (err != UTILITY_SUCCESS) return err;
        }
        for (i = 0U; i < (size_t)ir->spec.cpp_header_count; i++) {
            err = utility_cc_parse_file(&ir->cc, ir->spec.cpp_headers[i]);
            if (err != UTILITY_SUCCESS) return err;
        }
    }

    /* Lower BIND entries into unified IR */
    ir->func_count = 0U;
    for (bi = 0U; bi < ir->spec.bind_count; bi++) {
        const char *bname = ir->spec.binds[bi];
        const utility_cc_func_t *cf = utility_cc_find_func(&ir->cc, bname);
        utility_glue_ir_fn_t *gf;
        utility_u32_t pi;

        if (!cf) {
            gl_emit_err(&ir->cc.pp.diag, ir->cc.file_id, 5212U, 1U,
                "BIND symbol not found in parsed C/C++ headers");
            return UTILITY_ERROR_INVALID_INPUT;
        }
        gf = &ir->funcs[ir->func_count];
        memset(gf, 0, sizeof(*gf));
        gl_leaf_name(cf->qualified_name, gf->exposed_name, sizeof(gf->exposed_name));
        gl_copy(gf->cpp_qualified, sizeof(gf->cpp_qualified), cf->qualified_name, strlen(cf->qualified_name));
        gl_copy(gf->class_name, sizeof(gf->class_name), cf->class_name, strlen(cf->class_name));
        gl_copy(gf->method_name, sizeof(gf->method_name), cf->method_name, strlen(cf->method_name));
        gl_copy(gf->ret_type_str, sizeof(gf->ret_type_str), cf->ret_type_str, strlen(cf->ret_type_str));
        gf->ret_kind = cf->ret_kind;
        gf->ret_opaque_tag = utility_glue_lookup_opaque_tag(&ir->spec, cf->ret_type_str);
        if (gf->ret_opaque_tag != 0U) {
            gf->ret_kind = UTILITY_GLUE_VAL_OPAQUE;
        }
        gf->is_method = cf->is_method;
        gf->is_cpp_guarded = (!cf->is_extern_c || cf->is_method) ? 1 : 0;

        if (gf->is_cpp_guarded) {
            char shim_name[UTILITY_CC_MAX_NAME];
            shim_name[0] = '\0';
            gl_copy(shim_name, sizeof(shim_name), "cc_glue_", 8U);
            {
                size_t cur = strlen(shim_name);
                gl_copy(shim_name + cur, sizeof(shim_name) - cur, cf->c_symbol, strlen(cf->c_symbol));
            }
            gl_copy(gf->c_target, sizeof(gf->c_target), shim_name, strlen(shim_name));
        } else {
            gl_copy(gf->c_target, sizeof(gf->c_target), cf->c_symbol, strlen(cf->c_symbol));
        }

        /* If method, prepend opaque handle parameter */
        if (cf->is_method) {
            utility_glue_ir_param_t *hp = &gf->params[gf->param_count++];
            memset(hp, 0, sizeof(*hp));
            gl_copy(hp->name, sizeof(hp->name), "self_handle", 11U);
            gl_copy(hp->c_type_str, sizeof(hp->c_type_str), "void *", 6U);
            hp->kind = UTILITY_GLUE_VAL_OPAQUE;
            hp->opaque_tag = utility_glue_lookup_opaque_tag(&ir->spec, cf->class_name);
            if (hp->opaque_tag == 0U) {
                /* Also check simple leaf class name */
                char cls_leaf[96];
                gl_leaf_name(cf->class_name, cls_leaf, sizeof(cls_leaf));
                hp->opaque_tag = utility_glue_lookup_opaque_tag(&ir->spec, cls_leaf);
            }
        }

        for (pi = 0U; pi < cf->param_count; pi++) {
            const utility_cc_param_t *cp = &cf->params[pi];
            const utility_glue_slice_pair_t *sp_match;
            utility_glue_ir_param_t *gp;

            if (gl_is_slice_len_param(&ir->spec, bname, cp->name) ||
                gl_is_slice_len_param(&ir->spec, cf->c_symbol, cp->name)) {
                continue; /* folded into preceding slice pair */
            }
            if (gf->param_count >= UTILITY_CC_MAX_PARAMS) break;
            gp = &gf->params[gf->param_count++];
            memset(gp, 0, sizeof(*gp));
            gl_copy(gp->name, sizeof(gp->name), cp->name, strlen(cp->name));
            gl_copy(gp->c_type_str, sizeof(gp->c_type_str), cp->type_str, strlen(cp->type_str));
            gp->kind = cp->val_kind;
            gp->opaque_tag = utility_glue_lookup_opaque_tag(&ir->spec, cp->type_str);
            if (gp->opaque_tag != 0U) {
                gp->kind = UTILITY_GLUE_VAL_OPAQUE;
            }
            sp_match = gl_find_slice_pair(&ir->spec, bname, cp->name);
            if (!sp_match) sp_match = gl_find_slice_pair(&ir->spec, cf->c_symbol, cp->name);
            if (sp_match) {
                gp->kind = UTILITY_GLUE_VAL_SLICE;
                gp->is_slice_pair = 1;
                gl_copy(gp->pair_len_param, sizeof(gp->pair_len_param),
                        sp_match->len_param, strlen(sp_match->len_param));
                gf->has_slice_pair = 1;
            }
            if (gl_is_cstr_nonul(&ir->spec, bname, cp->name) ||
                gl_is_cstr_nonul(&ir->spec, cf->c_symbol, cp->name)) {
                gp->kind = UTILITY_GLUE_VAL_CSTR;
                gp->require_nonul = 1;
            }
        }
        ir->func_count++;
    }
    return UTILITY_SUCCESS;
}
