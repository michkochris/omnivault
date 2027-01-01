/******************************************************************************
- Filename:    utility_xs_typemap.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room Declarative Tier 3 XS Typemap Engine (Zero eval).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utility_xs_typemap.h"

#define CCC_XS_TMAP_MAX_FILE ((size_t)(1U * 1024U * 1024U))

static int tm_is_hspace(unsigned char c) {
    return (c == ' ' || c == '\t' || c == '\r') ? 1 : 0;
}

static int tm_is_ident_char(unsigned char c) {
    return ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_') ? 1 : 0;
}

static int tm_is_digit(unsigned char c) {
    return (c >= '0' && c <= '9') ? 1 : 0;
}

static int tm_hex_val(unsigned char c) {
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    return -1;
}

utility_u64_t ccc_xs_typemap_hash_tag(const char *name) {
    utility_u64_t h = (utility_u64_t)1469598103934665603UL;
    size_t i;
    if (name == NULL) return 1UL;
    for (i = 0U; name[i] != '\0'; i++) {
        h ^= (utility_u64_t)(unsigned char)name[i];
        h *= (utility_u64_t)1099511628211UL;
    }
    if (h == 0UL) h = 1UL;
    return h;
}

void ccc_xs_typemap_init(ccc_xs_typemap_t *tm) {
    if (tm == NULL) return;
    memset(tm, 0, sizeof(*tm));
}

utility_error_t ccc_xs_typemap_add(
    ccc_xs_typemap_t *tm,
    const char *c_name,
    ccc_xs_tmap_kind_t kind,
    utility_u64_t opaque_tag
) {
    size_t i;
    ccc_xs_tmap_entry_t *e;

    if (tm == NULL || c_name == NULL || c_name[0] == '\0' || kind == CCC_XS_TK_INVALID) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    for (i = 0U; i < tm->count; i++) {
        if (strcmp(tm->entries[i].c_name, c_name) == 0) {
            tm->entries[i].kind = kind;
            tm->entries[i].opaque_tag = (kind == CCC_XS_TK_OPAQUE && opaque_tag == 0UL)
                ? ccc_xs_typemap_hash_tag(c_name) : opaque_tag;
            return UTILITY_SUCCESS;
        }
    }
    if (tm->count >= CCC_XS_TMAP_MAX_ENTRIES) {
        return UTILITY_ERROR_SIZE_LIMIT;
    }
    e = &tm->entries[tm->count++];
    (void)utility_defensive_secure_strcpy(e->c_name, sizeof(e->c_name), c_name);
    e->kind = kind;
    e->opaque_tag = (kind == CCC_XS_TK_OPAQUE && opaque_tag == 0UL)
        ? ccc_xs_typemap_hash_tag(c_name) : opaque_tag;
    return UTILITY_SUCCESS;
}

static int tm_contains_substr(const char *line, size_t len, const char *needle) {
    size_t nlen = strlen(needle);
    size_t i;
    if (nlen == 0U || len < nlen) return 0;
    for (i = 0U; i + nlen <= len; i++) {
        if (memcmp(line + i, needle, nlen) == 0) return 1;
    }
    return 0;
}

static int tm_parse_u64(const char *s, size_t len, utility_u64_t *out) {
    size_t i = 0U;
    utility_u64_t val = 0UL;

    if (len == 0U) return 0;
    if (len > 2U && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        i = 2U;
        while (i < len) {
            int hv = tm_hex_val((unsigned char)s[i]);
            if (hv < 0) return 0;
            val = (val << 4) | (utility_u64_t)hv;
            i++;
        }
    } else {
        while (i < len) {
            if (!tm_is_digit((unsigned char)s[i])) return 0;
            val = val * 10UL + (utility_u64_t)(s[i] - '0');
            i++;
        }
    }
    *out = val;
    return 1;
}

static ccc_xs_tmap_kind_t tm_parse_kind(const char *s, size_t len) {
    if (len == 3U && memcmp(s, "I64", 3U) == 0) return CCC_XS_TK_I64;
    if (len == 3U && memcmp(s, "U64", 3U) == 0) return CCC_XS_TK_U64;
    if (len == 3U && memcmp(s, "F64", 3U) == 0) return CCC_XS_TK_F64;
    if (len == 5U && memcmp(s, "SLICE", 5U) == 0) return CCC_XS_TK_SLICE;
    if (len == 4U && memcmp(s, "CSTR", 4U) == 0) return CCC_XS_TK_CSTR;
    if (len == 6U && memcmp(s, "OPAQUE", 6U) == 0) return CCC_XS_TK_OPAQUE;
    return CCC_XS_TK_INVALID;
}

utility_error_t ccc_xs_typemap_load_mem(
    ccc_xs_typemap_t *tm,
    const char *src,
    size_t len,
    const char *filename,
    utility_intern_t *intern,
    utility_diag_bag_t *diag
) {
    size_t pos = 0U;
    utility_u32_t line_no = 1U;
    utility_sym_id_t fid = UTILITY_SYM_INVALID;
    int had_err = 0;

    if (tm == NULL || (src == NULL && len > 0U)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (intern != NULL && filename != NULL) {
        (void)utility_intern_cstr(intern, filename, &fid);
    }

    while (pos < len) {
        size_t lstart = pos;
        size_t lend;
        size_t a;
        size_t b;
        const char *lptr;
        size_t llen;
        size_t arrow = (size_t)-1;
        size_t i;

        while (pos < len && src[pos] != '\n') pos++;
        lend = pos;
        if (pos < len && src[pos] == '\n') pos++;

        a = lstart;
        b = lend;
        while (a < b && tm_is_hspace((unsigned char)src[a])) a++;
        while (b > a && tm_is_hspace((unsigned char)src[b - 1U])) b--;
        lptr = src + a;
        llen = b - a;

        if (llen == 0U || lptr[0] == '#') {
            line_no++;
            continue;
        }

        /* [NEG-04] Hard rejection of executable Perl typemap syntax */
        if (tm_contains_substr(lptr, llen, "$arg") ||
            tm_contains_substr(lptr, llen, "$var") ||
            tm_contains_substr(lptr, llen, "$type") ||
            tm_contains_substr(lptr, llen, "eval") ||
            tm_contains_substr(lptr, llen, "SvPV") ||
            tm_contains_substr(lptr, llen, "sv_set") ||
            tm_contains_substr(lptr, llen, "TYPEMAP") ||
            tm_contains_substr(lptr, llen, "INPUT") ||
            tm_contains_substr(lptr, llen, "OUTPUT") ||
            tm_contains_substr(lptr, llen, "{") ||
            tm_contains_substr(lptr, llen, "}") ||
            tm_contains_substr(lptr, llen, ";") ||
            tm_contains_substr(lptr, llen, "$")) {
            if (diag != NULL) {
                (void)utility_diag_bag_emit(
                    diag, UTILITY_DIAG_SEV_ERROR, 3401U, fid, line_no, 1U, (utility_u32_t)llen,
                    UTILITY_DIAG_NO_PARENT,
                    "[NEG-04] executable/legacy Perl typemap expression rejected; use declarative '<type> -> <KIND> [tag]'",
                    NULL
                );
            }
            had_err = 1;
            line_no++;
            continue;
        }

        /* Find '->' separator */
        for (i = 0U; i + 1U < llen; i++) {
            if (lptr[i] == '-' && lptr[i + 1U] == '>') {
                arrow = i;
                break;
            }
        }
        if (arrow == (size_t)-1) {
            if (diag != NULL) {
                (void)utility_diag_bag_emit(
                    diag, UTILITY_DIAG_SEV_ERROR, 3402U, fid, line_no, 1U, (utility_u32_t)llen,
                    UTILITY_DIAG_NO_PARENT,
                    "invalid declarative .typemap line (expected '<c_typedef> -> <I64|U64|F64|SLICE|CSTR|OPAQUE> [tag]')",
                    NULL
                );
            }
            had_err = 1;
            line_no++;
            continue;
        }

        {
            size_t lhs_end = arrow;
            size_t rhs_pos = arrow + 2U;
            size_t kstart;
            size_t kend;
            char cname[128];
            ccc_xs_tmap_kind_t kind;
            utility_u64_t tag = 0UL;

            while (lhs_end > 0U && tm_is_hspace((unsigned char)lptr[lhs_end - 1U])) lhs_end--;
            if (lhs_end == 0U || lhs_end >= sizeof(cname)) {
                had_err = 1;
                if (diag != NULL) {
                    (void)utility_diag_bag_emit(
                        diag, UTILITY_DIAG_SEV_ERROR, 3403U, fid, line_no, 1U, 1U,
                        UTILITY_DIAG_NO_PARENT, "invalid C type name in .typemap", NULL
                    );
                }
                line_no++;
                continue;
            }
            memcpy(cname, lptr, lhs_end);
            cname[lhs_end] = '\0';

            while (rhs_pos < llen && tm_is_hspace((unsigned char)lptr[rhs_pos])) rhs_pos++;
            kstart = rhs_pos;
            while (rhs_pos < llen && tm_is_ident_char((unsigned char)lptr[rhs_pos])) rhs_pos++;
            kend = rhs_pos;
            kind = tm_parse_kind(lptr + kstart, kend - kstart);
            if (kind == CCC_XS_TK_INVALID) {
                had_err = 1;
                if (diag != NULL) {
                    (void)utility_diag_bag_emit(
                        diag, UTILITY_DIAG_SEV_ERROR, 3404U, fid, line_no, (utility_u32_t)(kstart + 1U),
                        (utility_u32_t)(kend - kstart), UTILITY_DIAG_NO_PARENT,
                        "unknown Tier 3 typemap kind (expected I64|U64|F64|SLICE|CSTR|OPAQUE)", NULL
                    );
                }
                line_no++;
                continue;
            }

            while (rhs_pos < llen && tm_is_hspace((unsigned char)lptr[rhs_pos])) rhs_pos++;
            if (rhs_pos < llen && lptr[rhs_pos] != '#') {
                size_t tstart = rhs_pos;
                size_t tend;
                while (rhs_pos < llen && !tm_is_hspace((unsigned char)lptr[rhs_pos]) && lptr[rhs_pos] != '#') {
                    rhs_pos++;
                }
                tend = rhs_pos;
                if (!tm_parse_u64(lptr + tstart, tend - tstart, &tag)) {
                    had_err = 1;
                    if (diag != NULL) {
                        (void)utility_diag_bag_emit(
                            diag, UTILITY_DIAG_SEV_ERROR, 3405U, fid, line_no, (utility_u32_t)(tstart + 1U),
                            (utility_u32_t)(tend - tstart), UTILITY_DIAG_NO_PARENT,
                            "invalid opaque tag integer in .typemap", NULL
                        );
                    }
                    line_no++;
                    continue;
                }
            }

            if (ccc_xs_typemap_add(tm, cname, kind, tag) != UTILITY_SUCCESS) {
                had_err = 1;
            }
        }
        line_no++;
    }

    return had_err ? UTILITY_ERROR_INVALID_INPUT : UTILITY_SUCCESS;
}

utility_error_t ccc_xs_typemap_load_file(
    ccc_xs_typemap_t *tm,
    const char *path,
    utility_intern_t *intern,
    utility_diag_bag_t *diag
) {
    FILE *fp;
    long sz;
    char *buf;
    size_t got;
    utility_error_t rc;

    if (tm == NULL || path == NULL) return UTILITY_ERROR_INVALID_INPUT;
    fp = fopen(path, "rb");
    if (fp == NULL) return UTILITY_ERR_NOT_FOUND;
    if (fseek(fp, 0L, SEEK_END) != 0) {
        fclose(fp);
        return UTILITY_ERROR;
    }
    sz = ftell(fp);
    if (sz < 0L || (size_t)sz > CCC_XS_TMAP_MAX_FILE) {
        fclose(fp);
        return UTILITY_ERROR_SIZE_LIMIT;
    }
    rewind(fp);
    buf = (char *)malloc((size_t)sz + 1U);
    if (buf == NULL) {
        fclose(fp);
        return UTILITY_ERROR_MEMORY_ALLOCATION;
    }
    got = ((size_t)sz > 0U) ? fread(buf, 1U, (size_t)sz, fp) : 0U;
    fclose(fp);
    buf[got] = '\0';

    rc = ccc_xs_typemap_load_mem(tm, buf, got, path, intern, diag);
    free(buf);
    return rc;
}

static const ccc_xs_tmap_entry_t *tm_find(const ccc_xs_typemap_t *tm, const char *name) {
    size_t i;
    if (tm == NULL || name == NULL || name[0] == '\0') return NULL;
    for (i = 0U; i < tm->count; i++) {
        if (strcmp(tm->entries[i].c_name, name) == 0) {
            return &tm->entries[i];
        }
    }
    return NULL;
}

static const char *tm_sym_cstr(const utility_intern_t *intern, utility_sym_id_t id) {
    utility_slice_t sl;
    if (intern == NULL || id == UTILITY_SYM_INVALID) return NULL;
    if (utility_intern_get(intern, id, &sl) != UTILITY_SUCCESS) return NULL;
    return sl.data;
}

utility_error_t ccc_xs_typemap_resolve(
    const ccc_xs_typemap_t *tm,
    const utility_intern_t *intern,
    const ccc_c89_type_t *ty,
    int is_return,
    ccc_xs_resolved_type_t *out
) {
    const char *td_name;
    const ccc_xs_tmap_entry_t *ent = NULL;

    if (ty == NULL || out == NULL) return UTILITY_ERROR_INVALID_INPUT;
    memset(out, 0, sizeof(*out));
    ccc_c89_type_format(intern, ty, out->c_type_str, sizeof(out->c_type_str));

    /* Check custom typemap match by typedef name first */
    td_name = tm_sym_cstr(intern, ty->typedef_id);
    if (td_name != NULL) {
        ent = tm_find(tm, td_name);
        if (ent != NULL) {
            out->kind = ent->kind;
            out->opaque_tag = ent->opaque_tag;
            (void)utility_defensive_secure_strcpy(out->c_type_str, sizeof(out->c_type_str), td_name);
            return UTILITY_SUCCESS;
        }
    }

    /* Check built-in utility_slice_t (struct or typedef) */
    if (ty->kind == C89_TY_STRUCT) {
        const char *tag_name = tm_sym_cstr(intern, ty->tag_id);
        if ((td_name != NULL && strcmp(td_name, "utility_slice_t") == 0) ||
            (tag_name != NULL && (strcmp(tag_name, "utility_slice_s") == 0 || strcmp(tag_name, "utility_slice") == 0))) {
            out->kind = CCC_XS_TK_SLICE;
            (void)utility_defensive_secure_strcpy(out->c_type_str, sizeof(out->c_type_str), "utility_slice_t");
            return UTILITY_SUCCESS;
        }
    }

    switch (ty->kind) {
        case C89_TY_VOID:
            if (!is_return) return UTILITY_ERROR_INVALID_INPUT;
            out->kind = CCC_XS_TK_VOID;
            return UTILITY_SUCCESS;

        case C89_TY_SCHAR:
        case C89_TY_CHAR:
            out->kind = CCC_XS_TK_I64;
            out->needs_range_check = 1;
            out->min_i64 = -128;
            out->max_i64 = 127;
            return UTILITY_SUCCESS;

        case C89_TY_SHORT:
            out->kind = CCC_XS_TK_I64;
            out->needs_range_check = 1;
            out->min_i64 = -32768;
            out->max_i64 = 32767;
            return UTILITY_SUCCESS;

        case C89_TY_INT:
        case C89_TY_ENUM:
            out->kind = CCC_XS_TK_I64;
            out->needs_range_check = 1;
            out->min_i64 = -2147483647L - 1L;
            out->max_i64 = 2147483647L;
            return UTILITY_SUCCESS;

        case C89_TY_LONG:
            out->kind = CCC_XS_TK_I64;
            out->needs_range_check = 0;
            return UTILITY_SUCCESS;

        case C89_TY_UCHAR:
            out->kind = CCC_XS_TK_U64;
            out->needs_range_check = 1;
            out->max_u64 = 255UL;
            return UTILITY_SUCCESS;

        case C89_TY_USHORT:
            out->kind = CCC_XS_TK_U64;
            out->needs_range_check = 1;
            out->max_u64 = 65535UL;
            return UTILITY_SUCCESS;

        case C89_TY_UINT:
            out->kind = CCC_XS_TK_U64;
            out->needs_range_check = 1;
            out->max_u64 = 4294967295UL;
            return UTILITY_SUCCESS;

        case C89_TY_ULONG:
            out->kind = CCC_XS_TK_U64;
            out->needs_range_check = 0;
            return UTILITY_SUCCESS;

        case C89_TY_FLOAT:
        case C89_TY_DOUBLE:
        case C89_TY_LDOUBLE:
            out->kind = CCC_XS_TK_F64;
            return UTILITY_SUCCESS;

        case C89_TY_PTR:
            if (ty->base != NULL) {
                /* const char * or char * -> CSTR (embedded-NUL checked at runtime) */
                if (ty->base->kind == C89_TY_CHAR) {
                    out->kind = CCC_XS_TK_CSTR;
                    if ((ty->base->quals & C89_QUAL_CONST) != 0U) {
                        (void)utility_defensive_secure_strcpy(out->c_type_str, sizeof(out->c_type_str), "const char *");
                    } else {
                        (void)utility_defensive_secure_strcpy(out->c_type_str, sizeof(out->c_type_str), "char *");
                    }
                    return UTILITY_SUCCESS;
                }
                /* Check pointer-to-typedef / pointer-to-struct opaque handle */
                {
                    const char *base_td = tm_sym_cstr(intern, ty->base->typedef_id);
                    const char *base_tag = tm_sym_cstr(intern, ty->base->tag_id);
                    char ptr_name[128];

                    if (base_td != NULL) {
                        (void)snprintf(ptr_name, sizeof(ptr_name), "%s *", base_td);
                        ent = tm_find(tm, ptr_name);
                        if (ent == NULL) ent = tm_find(tm, base_td);
                        if (ent != NULL && ent->kind == CCC_XS_TK_OPAQUE) {
                            out->kind = CCC_XS_TK_OPAQUE;
                            out->opaque_tag = ent->opaque_tag;
                            (void)utility_defensive_secure_strcpy(out->c_type_str, sizeof(out->c_type_str), ptr_name);
                            return UTILITY_SUCCESS;
                        }
                    }
                    if (base_tag != NULL) {
                        (void)snprintf(ptr_name, sizeof(ptr_name), "struct %s *", base_tag);
                        ent = tm_find(tm, ptr_name);
                        if (ent == NULL) ent = tm_find(tm, base_tag);
                        if (ent != NULL && ent->kind == CCC_XS_TK_OPAQUE) {
                            out->kind = CCC_XS_TK_OPAQUE;
                            out->opaque_tag = ent->opaque_tag;
                            (void)utility_defensive_secure_strcpy(out->c_type_str, sizeof(out->c_type_str), ptr_name);
                            return UTILITY_SUCCESS;
                        }
                    }
                    /* Also allow registered opaque pointer for any struct/typedef pointer if explicitly named or auto-tagged */
                    if (ty->base->kind == C89_TY_STRUCT && (base_td != NULL || base_tag != NULL)) {
                        const char *key = (base_td != NULL) ? base_td : base_tag;
                        out->kind = CCC_XS_TK_OPAQUE;
                        out->opaque_tag = ccc_xs_typemap_hash_tag(key);
                        if (base_td != NULL) {
                            (void)snprintf(out->c_type_str, sizeof(out->c_type_str), "%s *", base_td);
                        } else {
                            (void)snprintf(out->c_type_str, sizeof(out->c_type_str), "struct %s *", base_tag);
                        }
                        return UTILITY_SUCCESS;
                    }
                }
            }
            return UTILITY_ERROR_INVALID_INPUT;

        default:
            return UTILITY_ERROR_INVALID_INPUT;
    }
}
