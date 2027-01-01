/******************************************************************************
- Filename:    utility_preproc_macros.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room ANSI C89 Macro Table & Prosser Hide-Set
               (Blue-Painting) Expansion Engine.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_preproc_macros.h"

int ccc_pp_hs_contains(const ccc_pp_hideset_node_t *hs, utility_sym_id_t id) {
    while (hs) {
        if (hs->macro_id == id) return 1;
        hs = hs->next;
    }
    return 0;
}

ccc_pp_hideset_node_t *ccc_pp_hs_add(
    utility_arena_t *arena,
    ccc_pp_hideset_node_t *hs,
    utility_sym_id_t id
) {
    void *mem = NULL;
    ccc_pp_hideset_node_t *n;
    if (!arena || id == UTILITY_SYM_INVALID) return hs;
    if (ccc_pp_hs_contains(hs, id)) return hs;
    if (utility_arena_alloc(arena, sizeof(ccc_pp_hideset_node_t), &mem) != UTILITY_SUCCESS) {
        return hs;
    }
    n = (ccc_pp_hideset_node_t *)mem;
    n->macro_id = id;
    n->next = hs;
    return n;
}

ccc_pp_hideset_node_t *ccc_pp_hs_union(
    utility_arena_t *arena,
    ccc_pp_hideset_node_t *a,
    ccc_pp_hideset_node_t *b
) {
    ccc_pp_hideset_node_t *res = a;
    while (b) {
        res = ccc_pp_hs_add(arena, res, b->macro_id);
        b = b->next;
    }
    return res;
}

ccc_pp_hideset_node_t *ccc_pp_hs_intersect(
    utility_arena_t *arena,
    ccc_pp_hideset_node_t *a,
    ccc_pp_hideset_node_t *b
) {
    ccc_pp_hideset_node_t *res = NULL;
    while (a) {
        if (ccc_pp_hs_contains(b, a->macro_id)) {
            res = ccc_pp_hs_add(arena, res, a->macro_id);
        }
        a = a->next;
    }
    return res;
}

static size_t pp_hash_sym(utility_sym_id_t id, size_t cap) {
    utility_u32_t x = (utility_u32_t)id;
    x ^= x >> 16;
    x *= (utility_u32_t)0x7FEB352DUL;
    x ^= x >> 15;
    return (size_t)(x & (utility_u32_t)(cap - 1U));
}

static utility_error_t pp_macros_grow(ccc_pp_macro_table_t *mt) {
    size_t new_cap = (mt->slot_cap == 0U) ? 128U : (mt->slot_cap * 2U);
    ccc_pp_macro_t **new_slots;
    size_t i;

    new_slots = (ccc_pp_macro_t **)calloc(new_cap, sizeof(ccc_pp_macro_t *));
    if (!new_slots) return UTILITY_ERROR_MEMORY_ALLOCATION;

    for (i = 0U; i < mt->slot_cap; i++) {
        ccc_pp_macro_t *m = mt->slots[i];
        if (m && m->name_id != UTILITY_SYM_INVALID) {
            size_t idx = pp_hash_sym(m->name_id, new_cap);
            while (new_slots[idx] != NULL) {
                idx = (idx + 1U) & (new_cap - 1U);
            }
            new_slots[idx] = m;
        }
    }
    free(mt->slots);
    mt->slots = new_slots;
    mt->slot_cap = new_cap;
    return UTILITY_SUCCESS;
}

utility_error_t ccc_pp_macros_init(
    ccc_pp_macro_table_t *mt,
    utility_arena_t *arena,
    utility_intern_t *intern,
    utility_diag_bag_t *diag,
    utility_u32_t pp_flags,
    const char *date_override,
    const char *time_override
) {
    utility_error_t rc;
    if (!mt || !arena || !intern) return UTILITY_ERROR_NULL_POINTER;
    memset(mt, 0, sizeof(*mt));
    mt->arena = arena;
    mt->intern = intern;
    mt->diag = diag;
    mt->pp_flags = pp_flags;
    mt->max_macro_depth = CCC_PP_MAX_MACRO_DEPTH;
    mt->max_token_budget = CCC_PP_DEFAULT_TOKEN_BUDGET;

    rc = pp_macros_grow(mt);
    if (rc != UTILITY_SUCCESS) return rc;

    rc = utility_intern_cstr(intern, "__FILE__", &mt->id_file);
    if (rc != UTILITY_SUCCESS) return rc;
    rc = utility_intern_cstr(intern, "__LINE__", &mt->id_line);
    if (rc != UTILITY_SUCCESS) return rc;
    rc = utility_intern_cstr(intern, "__DATE__", &mt->id_date);
    if (rc != UTILITY_SUCCESS) return rc;
    rc = utility_intern_cstr(intern, "__TIME__", &mt->id_time);
    if (rc != UTILITY_SUCCESS) return rc;
    rc = utility_intern_cstr(intern, "__STDC__", &mt->id_stdc);
    if (rc != UTILITY_SUCCESS) return rc;
    rc = utility_intern_cstr(intern, "defined", &mt->id_defined);
    if (rc != UTILITY_SUCCESS) return rc;

    if (date_override && date_override[0] != '\0') {
        (void)utility_defensive_secure_strcpy(mt->date_str, sizeof(mt->date_str), date_override);
    } else {
        (void)utility_defensive_secure_strcpy(mt->date_str, sizeof(mt->date_str), "Dec 31 2026");
    }
    if (time_override && time_override[0] != '\0') {
        (void)utility_defensive_secure_strcpy(mt->time_str, sizeof(mt->time_str), time_override);
    } else {
        (void)utility_defensive_secure_strcpy(mt->time_str, sizeof(mt->time_str), "00:00:00");
    }

    return UTILITY_SUCCESS;
}

void ccc_pp_macros_destroy(ccc_pp_macro_table_t *mt) {
    if (!mt) return;
    if (mt->slots) {
        free(mt->slots);
        mt->slots = NULL;
    }
    mt->slot_cap = 0U;
    mt->count = 0U;
}

int ccc_pp_macros_is_protected(const ccc_pp_macro_table_t *mt, utility_sym_id_t id) {
    if (!mt || id == UTILITY_SYM_INVALID) return 0;
    return (id == mt->id_file || id == mt->id_line || id == mt->id_date ||
            id == mt->id_time || id == mt->id_stdc || id == mt->id_defined);
}

const ccc_pp_macro_t *ccc_pp_macros_find(const ccc_pp_macro_table_t *mt, utility_sym_id_t id) {
    size_t idx;
    size_t start;
    if (!mt || !mt->slots || mt->slot_cap == 0U || id == UTILITY_SYM_INVALID) return NULL;
    idx = pp_hash_sym(id, mt->slot_cap);
    start = idx;
    for (;;) {
        ccc_pp_macro_t *m = mt->slots[idx];
        if (!m) return NULL;
        if (m->name_id == id) return m;
        idx = (idx + 1U) & (mt->slot_cap - 1U);
        if (idx == start) return NULL;
    }
}

static int pp_macros_identical(const ccc_pp_macro_t *a, const ccc_pp_macro_t *b) {
    size_t i;
    if (a->is_func_like != b->is_func_like) return 0;
    if (a->param_count != b->param_count) return 0;
    if (a->body_count != b->body_count) return 0;
    for (i = 0U; i < a->param_count; i++) {
        if (a->params[i] != b->params[i]) return 0;
    }
    for (i = 0U; i < a->body_count; i++) {
        if (a->body[i].kind != b->body[i].kind) return 0;
        if (!utility_slice_eq(a->body[i].text, b->body[i].text)) return 0;
        if (i > 0U) {
            int sp_a = (a->body[i].flags & CCC_PP_TOK_FLAG_HAS_SPACE) ? 1 : 0;
            int sp_b = (b->body[i].flags & CCC_PP_TOK_FLAG_HAS_SPACE) ? 1 : 0;
            if (sp_a != sp_b) return 0;
        }
    }
    return 1;
}

static int pp_tok_is_punct_cstr(const ccc_pp_tok_t *t, const char *s) {
    return (t->kind == PP_TOK_PUNCT && utility_slice_eq_cstr(t->text, s));
}

utility_error_t ccc_pp_macros_define(ccc_pp_macro_table_t *mt, const ccc_pp_macro_t *macro) {
    size_t idx;
    size_t i;
    size_t j;
    void *mem = NULL;
    ccc_pp_macro_t *stored;
    utility_error_t rc;

    if (!mt || !macro || macro->name_id == UTILITY_SYM_INVALID) {
        return UTILITY_ERROR_NULL_POINTER;
    }

    if (ccc_pp_macros_is_protected(mt, macro->name_id)) {
        if (mt->diag) {
            (void)utility_diag_bag_emit(
                mt->diag, UTILITY_DIAG_SEV_ERROR, 1101U,
                macro->def_file_id, macro->def_line, macro->def_col, 1U,
                UTILITY_DIAG_NO_PARENT,
                "cannot redefine predefined macro or 'defined'", NULL
            );
        }
        return UTILITY_ERROR_INVALID_INPUT;
    }

    /* Check duplicate parameters */
    for (i = 0U; i < macro->param_count; i++) {
        for (j = i + 1U; j < macro->param_count; j++) {
            if (macro->params[i] == macro->params[j]) {
                if (mt->diag) {
                    (void)utility_diag_bag_emit(
                        mt->diag, UTILITY_DIAG_SEV_ERROR, 1102U,
                        macro->def_file_id, macro->def_line, macro->def_col, 1U,
                        UTILITY_DIAG_NO_PARENT,
                        "duplicate macro parameter name", NULL
                    );
                }
                return UTILITY_ERROR_INVALID_INPUT;
            }
        }
    }

    /* Check leading or trailing ## */
    if (macro->body_count > 0U) {
        if (pp_tok_is_punct_cstr(&macro->body[0], "##") ||
            pp_tok_is_punct_cstr(&macro->body[macro->body_count - 1U], "##")) {
            if (mt->diag) {
                (void)utility_diag_bag_emit(
                    mt->diag, UTILITY_DIAG_SEV_ERROR, 1103U,
                    macro->def_file_id, macro->def_line, macro->def_col, 2U,
                    UTILITY_DIAG_NO_PARENT,
                    "'##' cannot appear at either end of a macro expansion", NULL
                );
            }
            return UTILITY_ERROR_INVALID_INPUT;
        }
    }

    /* Check '#' in function-like macro must be followed by a parameter */
    if (macro->is_func_like) {
        for (i = 0U; i < macro->body_count; i++) {
            if (pp_tok_is_punct_cstr(&macro->body[i], "#")) {
                int found_param = 0;
                if (i + 1U < macro->body_count && macro->body[i + 1U].kind == PP_TOK_IDENT) {
                    for (j = 0U; j < macro->param_count; j++) {
                        if (macro->params[j] == macro->body[i + 1U].sym_id) {
                            found_param = 1;
                            break;
                        }
                    }
                }
                if (!found_param) {
                    if (mt->diag) {
                        (void)utility_diag_bag_emit(
                            mt->diag, UTILITY_DIAG_SEV_ERROR, 1104U,
                            macro->def_file_id, macro->def_line, macro->def_col, 1U,
                            UTILITY_DIAG_NO_PARENT,
                            "'#' is not followed by a macro parameter", NULL
                        );
                    }
                    return UTILITY_ERROR_INVALID_INPUT;
                }
            }
        }
    }

    if ((mt->count + 1U) * 2U >= mt->slot_cap) {
        rc = pp_macros_grow(mt);
        if (rc != UTILITY_SUCCESS) return rc;
    }

    /* Check existing definition */
    {
        const ccc_pp_macro_t *existing = ccc_pp_macros_find(mt, macro->name_id);
        if (existing) {
            if (pp_macros_identical(existing, macro)) {
                return UTILITY_SUCCESS;
            }
            if (mt->diag) {
                (void)utility_diag_bag_emit(
                    mt->diag, UTILITY_DIAG_SEV_ERROR, 1105U,
                    macro->def_file_id, macro->def_line, macro->def_col, 1U,
                    UTILITY_DIAG_NO_PARENT,
                    "non-identical macro redefinition without #undef", NULL
                );
            }
            return UTILITY_ERROR_INVALID_INPUT;
        }
    }

    /* Copy macro record into arena */
    rc = utility_arena_alloc(mt->arena, sizeof(ccc_pp_macro_t), &mem);
    if (rc != UTILITY_SUCCESS) return rc;
    stored = (ccc_pp_macro_t *)mem;
    *stored = *macro;
    stored->params = NULL;
    stored->body = NULL;

    if (macro->param_count > 0U) {
        rc = utility_arena_alloc(mt->arena, macro->param_count * sizeof(utility_sym_id_t), &mem);
        if (rc != UTILITY_SUCCESS) return rc;
        stored->params = (utility_sym_id_t *)mem;
        memcpy(stored->params, macro->params, macro->param_count * sizeof(utility_sym_id_t));
    }
    if (macro->body_count > 0U) {
        rc = utility_arena_alloc(mt->arena, macro->body_count * sizeof(ccc_pp_tok_t), &mem);
        if (rc != UTILITY_SUCCESS) return rc;
        stored->body = (ccc_pp_tok_t *)mem;
        for (i = 0U; i < macro->body_count; i++) {
            stored->body[i] = macro->body[i];
            if (macro->body[i].text.len > 0U) {
                rc = utility_arena_dup_slice(mt->arena, macro->body[i].text, &stored->body[i].text);
                if (rc != UTILITY_SUCCESS) return rc;
            }
        }
    }

    idx = pp_hash_sym(macro->name_id, mt->slot_cap);
    while (mt->slots[idx] != NULL && mt->slots[idx]->name_id != UTILITY_SYM_INVALID) {
        idx = (idx + 1U) & (mt->slot_cap - 1U);
    }
    mt->slots[idx] = stored;
    mt->count++;
    return UTILITY_SUCCESS;
}

utility_error_t ccc_pp_macros_undef(
    ccc_pp_macro_table_t *mt,
    utility_sym_id_t name_id,
    utility_sym_id_t file_id,
    utility_u32_t line,
    utility_u32_t col
) {
    size_t idx;
    size_t start;
    if (!mt || name_id == UTILITY_SYM_INVALID) return UTILITY_ERROR_NULL_POINTER;
    if (ccc_pp_macros_is_protected(mt, name_id)) {
        if (mt->diag) {
            (void)utility_diag_bag_emit(
                mt->diag, UTILITY_DIAG_SEV_ERROR, 1106U,
                file_id, line, col, 1U, UTILITY_DIAG_NO_PARENT,
                "cannot #undef predefined macro or 'defined'", NULL
            );
        }
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (!mt->slots || mt->slot_cap == 0U) return UTILITY_SUCCESS;
    idx = pp_hash_sym(name_id, mt->slot_cap);
    start = idx;
    for (;;) {
        ccc_pp_macro_t *m = mt->slots[idx];
        if (!m) return UTILITY_SUCCESS;
        if (m->name_id == name_id) {
            /* Tombstone: clear name_id so linear probing remains intact */
            void *mem = NULL;
            if (utility_arena_alloc(mt->arena, sizeof(ccc_pp_macro_t), &mem) == UTILITY_SUCCESS) {
                ccc_pp_macro_t *tomb = (ccc_pp_macro_t *)mem;
                memset(tomb, 0, sizeof(*tomb));
                tomb->name_id = UTILITY_SYM_INVALID;
                mt->slots[idx] = tomb;
            } else {
                m->name_id = UTILITY_SYM_INVALID;
            }
            if (mt->count > 0U) mt->count--;
            return UTILITY_SUCCESS;
        }
        idx = (idx + 1U) & (mt->slot_cap - 1U);
        if (idx == start) return UTILITY_SUCCESS;
    }
}

/* ============================================================================
 * Prosser Hide-Set Expansion Helpers
 * ============================================================================ */

static int pp_find_param_idx(const ccc_pp_macro_t *m, utility_sym_id_t id) {
    size_t i;
    if (!m || id == UTILITY_SYM_INVALID) return -1;
    for (i = 0U; i < m->param_count; i++) {
        if (m->params[i] == id) return (int)i;
    }
    return -1;
}

/* Stringify raw unexpanded argument tokens according to ANSI C89 3.8.3.2 */
static utility_error_t pp_stringify_arg(
    ccc_pp_macro_table_t *mt,
    const ccc_pp_tok_t *arg_toks,
    size_t arg_len,
    const ccc_pp_tok_t *origin,
    ccc_pp_tok_t *out_tok
) {
    size_t cap = 16U;
    size_t i;
    size_t pos = 0U;
    char *buf;
    void *mem = NULL;
    utility_error_t rc;

    for (i = 0U; i < arg_len; i++) {
        cap += arg_toks[i].text.len * 2U + 2U;
    }
    rc = utility_arena_alloc(mt->arena, cap + 4U, &mem);
    if (rc != UTILITY_SUCCESS) return rc;
    buf = (char *)mem;

    buf[pos++] = '"';
    for (i = 0U; i < arg_len; i++) {
        const ccc_pp_tok_t *t = &arg_toks[i];
        int is_lit;
        size_t k;
        if (i > 0U && (t->flags & CCC_PP_TOK_FLAG_HAS_SPACE) != 0U) {
            if (pos > 1U && buf[pos - 1U] != ' ') {
                buf[pos++] = ' ';
            }
        }
        is_lit = (t->kind == PP_TOK_STR_LIT || t->kind == PP_TOK_CHAR_CONST);
        for (k = 0U; k < t->text.len; k++) {
            char ch = t->text.data[k];
            if (is_lit && (ch == '\\' || ch == '"')) {
                buf[pos++] = '\\';
            }
            buf[pos++] = ch;
        }
    }
    /* Strip trailing space if any */
    while (pos > 1U && buf[pos - 1U] == ' ') {
        pos--;
    }
    buf[pos++] = '"';
    buf[pos] = '\0';

    memset(out_tok, 0, sizeof(*out_tok));
    out_tok->kind = PP_TOK_STR_LIT;
    out_tok->text.data = buf;
    out_tok->text.len = pos;
    out_tok->sym_id = UTILITY_SYM_INVALID;
    out_tok->file_id = origin->file_id;
    out_tok->line = origin->line;
    out_tok->col = origin->col;
    return UTILITY_SUCCESS;
}

/* Paste two tokens via ## */
static utility_error_t pp_paste_two(
    ccc_pp_macro_table_t *mt,
    const ccc_pp_tok_t *lhs,
    const ccc_pp_tok_t *rhs,
    ccc_pp_tok_t *out_tok
) {
    char *buf;
    void *mem = NULL;
    size_t total_len;
    utility_slice_t pasted;
    utility_error_t rc;

    if ((lhs->flags & CCC_PP_TOK_FLAG_PLACEMKR) != 0U) {
        *out_tok = *rhs;
        return UTILITY_SUCCESS;
    }
    if ((rhs->flags & CCC_PP_TOK_FLAG_PLACEMKR) != 0U) {
        *out_tok = *lhs;
        return UTILITY_SUCCESS;
    }

    total_len = lhs->text.len + rhs->text.len;
    rc = utility_arena_alloc(mt->arena, total_len + 1U, &mem);
    if (rc != UTILITY_SUCCESS) return rc;
    buf = (char *)mem;
    if (lhs->text.len > 0U) memcpy(buf, lhs->text.data, lhs->text.len);
    if (rhs->text.len > 0U) memcpy(buf + lhs->text.len, rhs->text.data, rhs->text.len);
    buf[total_len] = '\0';

    pasted.data = buf;
    pasted.len = total_len;

    rc = ccc_pp_lex_single_pasted(mt->arena, mt->intern, pasted, mt->pp_flags, out_tok);
    if (rc != UTILITY_SUCCESS) {
        if (mt->diag) {
            (void)utility_diag_bag_emit(
                mt->diag, UTILITY_DIAG_SEV_ERROR, 1107U,
                lhs->file_id, lhs->line, lhs->col, 2U,
                UTILITY_DIAG_NO_PARENT,
                "pasting tokens with '##' does not produce a valid preprocessing token", NULL
            );
        }
        return UTILITY_ERROR_INVALID_INPUT;
    }
    out_tok->flags = (lhs->flags & (CCC_PP_TOK_FLAG_HAS_SPACE | CCC_PP_TOK_FLAG_BOL));
    out_tok->file_id = lhs->file_id;
    out_tok->line = lhs->line;
    out_tok->col = lhs->col;
    out_tok->hideset = ccc_pp_hs_intersect(mt->arena, lhs->hideset, rhs->hideset);
    return UTILITY_SUCCESS;
}

static utility_error_t pp_expand_predefined(
    ccc_pp_macro_table_t *mt,
    const ccc_pp_tok_t *tok,
    utility_sym_id_t cur_file_id,
    utility_u32_t cur_line_override,
    ccc_pp_tok_t *out_tok
) {
    char tmp[64];
    void *mem = NULL;
    utility_error_t rc;
    utility_u32_t line_no = (cur_line_override > 0U) ? cur_line_override : tok->line;

    *out_tok = *tok;
    out_tok->sym_id = UTILITY_SYM_INVALID;
    out_tok->hideset = NULL;

    if (tok->sym_id == mt->id_stdc) {
        out_tok->kind = PP_TOK_PP_NUMBER;
        out_tok->text = utility_slice_from_cstr("1");
        return UTILITY_SUCCESS;
    }
    if (tok->sym_id == mt->id_line) {
        size_t len;
        (void)utility_secure_snprintf(tmp, sizeof(tmp), "%lu", (unsigned long)line_no);
        len = strlen(tmp);
        rc = utility_arena_alloc(mt->arena, len + 1U, &mem);
        if (rc != UTILITY_SUCCESS) return rc;
        memcpy(mem, tmp, len + 1U);
        out_tok->kind = PP_TOK_PP_NUMBER;
        out_tok->text.data = (const char *)mem;
        out_tok->text.len = len;
        return UTILITY_SUCCESS;
    }
    if (tok->sym_id == mt->id_date || tok->sym_id == mt->id_time) {
        const char *s = (tok->sym_id == mt->id_date) ? mt->date_str : mt->time_str;
        size_t slen = strlen(s);
        char *buf;
        rc = utility_arena_alloc(mt->arena, slen + 3U, &mem);
        if (rc != UTILITY_SUCCESS) return rc;
        buf = (char *)mem;
        buf[0] = '"';
        memcpy(buf + 1U, s, slen);
        buf[slen + 1U] = '"';
        buf[slen + 2U] = '\0';
        out_tok->kind = PP_TOK_STR_LIT;
        out_tok->text.data = buf;
        out_tok->text.len = slen + 2U;
        return UTILITY_SUCCESS;
    }
    if (tok->sym_id == mt->id_file) {
        utility_sym_id_t fid = (cur_file_id != UTILITY_SYM_INVALID) ? cur_file_id : tok->file_id;
        const char *fname = utility_intern_cstr_by_id(mt->intern, fid);
        size_t flen;
        size_t k;
        size_t pos = 0U;
        char *buf;
        if (!fname) fname = "<input>";
        flen = strlen(fname);
        rc = utility_arena_alloc(mt->arena, flen * 2U + 3U, &mem);
        if (rc != UTILITY_SUCCESS) return rc;
        buf = (char *)mem;
        buf[pos++] = '"';
        for (k = 0U; k < flen; k++) {
            if (fname[k] == '\\' || fname[k] == '"') buf[pos++] = '\\';
            buf[pos++] = fname[k];
        }
        buf[pos++] = '"';
        buf[pos] = '\0';
        out_tok->kind = PP_TOK_STR_LIT;
        out_tok->text.data = buf;
        out_tok->text.len = pos;
        return UTILITY_SUCCESS;
    }
    return UTILITY_ERROR_INVALID_INPUT;
}

/* Internal recursive expander with depth cap */
static utility_error_t pp_expand_impl(
    ccc_pp_macro_table_t *mt,
    const ccc_pp_tok_t *in_tokens,
    size_t in_count,
    utility_sym_id_t cur_file_id,
    utility_u32_t cur_line_override,
    int in_if_expr,
    utility_u32_t depth,
    ccc_pp_tokvec_t *out_tokens
);

/* Reverse stack worklist for Prosser pushback rescanning */
static utility_error_t pp_work_push_rev(
    ccc_pp_tokvec_t *work,
    const ccc_pp_tok_t *src,
    size_t count
) {
    size_t i;
    utility_error_t rc;
    if (count == 0U) return UTILITY_SUCCESS;
    rc = ccc_pp_tokvec_reserve(work, work->count + count);
    if (rc != UTILITY_SUCCESS) return rc;
    for (i = count; i > 0U; i--) {
        work->items[work->count++] = src[i - 1U];
    }
    return UTILITY_SUCCESS;
}

static utility_error_t pp_expand_impl(
    ccc_pp_macro_table_t *mt,
    const ccc_pp_tok_t *in_tokens,
    size_t in_count,
    utility_sym_id_t cur_file_id,
    utility_u32_t cur_line_override,
    int in_if_expr,
    utility_u32_t depth,
    ccc_pp_tokvec_t *out_tokens
) {
    ccc_pp_tokvec_t work;
    utility_error_t rc = UTILITY_SUCCESS;

    if (depth > mt->max_macro_depth) {
        if (mt->diag) {
            (void)utility_diag_bag_emit(
                mt->diag, UTILITY_DIAG_SEV_ERROR, 1108U,
                cur_file_id, cur_line_override, 1U, 1U,
                UTILITY_DIAG_NO_PARENT,
                "macro expansion depth limit exceeded", NULL
            );
        }
        return UTILITY_ERR_SEC_BOMB_CAP;
    }

    ccc_pp_tokvec_init(&work);
    rc = pp_work_push_rev(&work, in_tokens, in_count);
    if (rc != UTILITY_SUCCESS) {
        ccc_pp_tokvec_destroy(&work);
        return rc;
    }

    while (work.count > 0U) {
        ccc_pp_tok_t tok = work.items[--work.count];
        const ccc_pp_macro_t *m;

        /* Skip placemarkers */
        if ((tok.flags & CCC_PP_TOK_FLAG_PLACEMKR) != 0U) {
            continue;
        }

        /* Enforce total emitted token budget */
        if (mt->emitted_tokens >= mt->max_token_budget) {
            if (mt->diag) {
                (void)utility_diag_bag_emit(
                    mt->diag, UTILITY_DIAG_SEV_ERROR, 1109U,
                    tok.file_id, tok.line, tok.col, 1U,
                    UTILITY_DIAG_NO_PARENT,
                    "preprocessor token expansion budget exceeded", NULL
                );
            }
            ccc_pp_tokvec_destroy(&work);
            return UTILITY_ERR_SEC_BOMB_CAP;
        }

        /* Non-identifier or painted blue -> emit as-is */
        if (tok.kind != PP_TOK_IDENT || (tok.flags & CCC_PP_TOK_FLAG_BLUE) != 0U) {
            rc = ccc_pp_tokvec_push(out_tokens, &tok);
            if (rc != UTILITY_SUCCESS) break;
            mt->emitted_tokens++;
            continue;
        }

        /* Predefined C89 macros */
        if (tok.sym_id == mt->id_file || tok.sym_id == mt->id_line ||
            tok.sym_id == mt->id_date || tok.sym_id == mt->id_time ||
            tok.sym_id == mt->id_stdc) {
            ccc_pp_tok_t pre;
            rc = pp_expand_predefined(mt, &tok, cur_file_id, cur_line_override, &pre);
            if (rc != UTILITY_SUCCESS) break;
            rc = ccc_pp_tokvec_push(out_tokens, &pre);
            if (rc != UTILITY_SUCCESS) break;
            mt->emitted_tokens++;
            continue;
        }

        /* Check if in hide-set -> paint blue and emit */
        if (ccc_pp_hs_contains(tok.hideset, tok.sym_id)) {
            tok.flags |= CCC_PP_TOK_FLAG_BLUE;
            rc = ccc_pp_tokvec_push(out_tokens, &tok);
            if (rc != UTILITY_SUCCESS) break;
            mt->emitted_tokens++;
            continue;
        }

        m = ccc_pp_macros_find(mt, tok.sym_id);
        if (!m) {
            /* In #if, warn/reject if macro expansion generated 'defined' */
            if (in_if_expr && tok.sym_id == mt->id_defined && tok.hideset != NULL) {
                if (mt->diag) {
                    (void)utility_diag_bag_emit(
                        mt->diag, UTILITY_DIAG_SEV_ERROR, 1110U,
                        tok.file_id, tok.line, tok.col, 7U,
                        UTILITY_DIAG_NO_PARENT,
                        "macro expansion producing 'defined' is undefined in C89", NULL
                    );
                }
                rc = UTILITY_ERROR_INVALID_INPUT;
                break;
            }
            rc = ccc_pp_tokvec_push(out_tokens, &tok);
            if (rc != UTILITY_SUCCESS) break;
            mt->emitted_tokens++;
            continue;
        }

        /* Object-like macro */
        if (!m->is_func_like) {
            ccc_pp_tokvec_t sub;
            ccc_pp_hideset_node_t *hs_out = ccc_pp_hs_add(mt->arena, tok.hideset, m->name_id);
            size_t bi = 0U;

            if (depth + 1U > mt->max_macro_depth) {
                if (mt->diag) {
                    (void)utility_diag_bag_emit(
                        mt->diag, UTILITY_DIAG_SEV_ERROR, 1108U,
                        tok.file_id, tok.line, tok.col, 1U,
                        UTILITY_DIAG_NO_PARENT,
                        "macro expansion depth limit exceeded", NULL
                    );
                }
                rc = UTILITY_ERR_SEC_BOMB_CAP;
                break;
            }

            ccc_pp_tokvec_init(&sub);
            while (bi < m->body_count) {
                if (bi + 1U < m->body_count && pp_tok_is_punct_cstr(&m->body[bi + 1U], "##")) {
                    ccc_pp_tok_t acc = m->body[bi];
                    acc.file_id = tok.file_id;
                    acc.line = tok.line;
                    acc.col = tok.col;
                    bi += 2U;
                    while (bi < m->body_count) {
                        ccc_pp_tok_t rhs = m->body[bi];
                        ccc_pp_tok_t pasted;
                        rhs.file_id = tok.file_id;
                        rhs.line = tok.line;
                        rhs.col = tok.col;
                        rc = pp_paste_two(mt, &acc, &rhs, &pasted);
                        if (rc != UTILITY_SUCCESS) break;
                        acc = pasted;
                        bi++;
                        if (bi < m->body_count && pp_tok_is_punct_cstr(&m->body[bi], "##")) {
                            bi++;
                        } else {
                            break;
                        }
                    }
                    if (rc != UTILITY_SUCCESS) break;
                    rc = ccc_pp_tokvec_push(&sub, &acc);
                    if (rc != UTILITY_SUCCESS) break;
                } else {
                    ccc_pp_tok_t t = m->body[bi];
                    t.file_id = tok.file_id;
                    t.line = tok.line;
                    t.col = tok.col;
                    rc = ccc_pp_tokvec_push(&sub, &t);
                    if (rc != UTILITY_SUCCESS) break;
                    bi++;
                }
            }
            if (rc != UTILITY_SUCCESS) {
                ccc_pp_tokvec_destroy(&sub);
                break;
            }
            if (sub.count > 0U) {
                size_t k;
                sub.items[0].flags = (sub.items[0].flags & (~CCC_PP_TOK_FLAG_HAS_SPACE)) |
                                     (tok.flags & (CCC_PP_TOK_FLAG_HAS_SPACE | CCC_PP_TOK_FLAG_BOL));
                for (k = 0U; k < sub.count; k++) {
                    sub.items[k].hideset = ccc_pp_hs_union(mt->arena, sub.items[k].hideset, hs_out);
                }
                if (mt->emitted_tokens + sub.count > mt->max_token_budget) {
                    if (mt->diag) {
                        (void)utility_diag_bag_emit(
                            mt->diag, UTILITY_DIAG_SEV_ERROR, 1109U,
                            tok.file_id, tok.line, tok.col, 1U,
                            UTILITY_DIAG_NO_PARENT,
                            "preprocessor token expansion budget exceeded", NULL
                        );
                    }
                    ccc_pp_tokvec_destroy(&sub);
                    rc = UTILITY_ERR_SEC_BOMB_CAP;
                    break;
                }
                mt->emitted_tokens++;
                rc = pp_work_push_rev(&work, sub.items, sub.count);
            }
            ccc_pp_tokvec_destroy(&sub);
            if (rc != UTILITY_SUCCESS) break;
            continue;
        }

        /* Function-like macro: check next non-newline token is '(' */
        {
            ccc_pp_tokvec_t skipped_nl;
            int found_lparen = 0;
            ccc_pp_tokvec_init(&skipped_nl);

            while (work.count > 0U && work.items[work.count - 1U].kind == PP_TOK_NEWLINE) {
                rc = ccc_pp_tokvec_push(&skipped_nl, &work.items[work.count - 1U]);
                if (rc != UTILITY_SUCCESS) break;
                work.count--;
            }
            if (rc != UTILITY_SUCCESS) {
                ccc_pp_tokvec_destroy(&skipped_nl);
                break;
            }
            if (work.count > 0U && pp_tok_is_punct_cstr(&work.items[work.count - 1U], "(")) {
                found_lparen = 1;
            }

            if (!found_lparen) {
                /* Restore skipped newlines and emit identifier untouched */
                while (skipped_nl.count > 0U) {
                    rc = ccc_pp_tokvec_push(&work, &skipped_nl.items[--skipped_nl.count]);
                    if (rc != UTILITY_SUCCESS) break;
                }
                ccc_pp_tokvec_destroy(&skipped_nl);
                if (rc != UTILITY_SUCCESS) break;
                rc = ccc_pp_tokvec_push(out_tokens, &tok);
                if (rc != UTILITY_SUCCESS) break;
                mt->emitted_tokens++;
                continue;
            }
            ccc_pp_tokvec_destroy(&skipped_nl);

            /* Consume '(' */
            work.count--;

            /* Collect arguments respecting nested (...) */
            {
                ccc_pp_tokvec_t *args = NULL;
                size_t arg_cap = (m->param_count > 0U) ? m->param_count + 4U : 4U;
                size_t arg_count = 0U;
                int paren_depth = 1;
                int got_rparen = 0;
                ccc_pp_tok_t rparen_tok;
                size_t ai;

                memset(&rparen_tok, 0, sizeof(rparen_tok));
                args = (ccc_pp_tokvec_t *)calloc(arg_cap, sizeof(ccc_pp_tokvec_t));
                if (!args) {
                    rc = UTILITY_ERROR_MEMORY_ALLOCATION;
                    break;
                }
                arg_count = 1U;
                ccc_pp_tokvec_init(&args[0]);

                while (work.count > 0U) {
                    ccc_pp_tok_t cur = work.items[--work.count];
                    if (cur.kind == PP_TOK_EOF) {
                        break;
                    }
                    if (cur.kind == PP_TOK_NEWLINE) {
                        /* Newline inside macro args acts like a space */
                        if (work.count > 0U) {
                            work.items[work.count - 1U].flags |= CCC_PP_TOK_FLAG_HAS_SPACE;
                        }
                        continue;
                    }
                    if (pp_tok_is_punct_cstr(&cur, "(")) {
                        paren_depth++;
                    } else if (pp_tok_is_punct_cstr(&cur, ")")) {
                        paren_depth--;
                        if (paren_depth == 0) {
                            rparen_tok = cur;
                            got_rparen = 1;
                            break;
                        }
                    } else if (paren_depth == 1 && pp_tok_is_punct_cstr(&cur, ",")) {
                        if (arg_count >= arg_cap) {
                            ccc_pp_tokvec_t *na = (ccc_pp_tokvec_t *)realloc(
                                args, (arg_cap * 2U) * sizeof(ccc_pp_tokvec_t)
                            );
                            if (!na) {
                                rc = UTILITY_ERROR_MEMORY_ALLOCATION;
                                break;
                            }
                            args = na;
                            arg_cap *= 2U;
                        }
                        ccc_pp_tokvec_init(&args[arg_count]);
                        arg_count++;
                        continue;
                    }
                    if (args[arg_count - 1U].count == 0U) {
                        cur.flags &= (~CCC_PP_TOK_FLAG_HAS_SPACE);
                    }
                    rc = ccc_pp_tokvec_push(&args[arg_count - 1U], &cur);
                    if (rc != UTILITY_SUCCESS) break;
                }

                if (rc == UTILITY_SUCCESS && !got_rparen) {
                    if (mt->diag) {
                        (void)utility_diag_bag_emit(
                            mt->diag, UTILITY_DIAG_SEV_ERROR, 1111U,
                            tok.file_id, tok.line, tok.col, 1U,
                            UTILITY_DIAG_NO_PARENT,
                            "unterminated macro argument list", NULL
                        );
                    }
                    rc = UTILITY_ERROR_INVALID_INPUT;
                }

                /* Handle 0-param macro call F() */
                if (rc == UTILITY_SUCCESS) {
                    if (m->param_count == 0U && arg_count == 1U && args[0].count == 0U) {
                        arg_count = 0U;
                    }
                    if (arg_count != m->param_count) {
                        if (mt->diag) {
                            (void)utility_diag_bag_emit(
                                mt->diag, UTILITY_DIAG_SEV_ERROR, 1112U,
                                tok.file_id, tok.line, tok.col, 1U,
                                UTILITY_DIAG_NO_PARENT,
                                "macro invocation argument count mismatch", NULL
                            );
                        }
                        rc = UTILITY_ERROR_INVALID_INPUT;
                    }
                }

                /* Substitute replacement list */
                if (rc == UTILITY_SUCCESS) {
                    ccc_pp_tokvec_t sub;
                    ccc_pp_hideset_node_t *hs_out;
                    size_t bi = 0U;

                    hs_out = ccc_pp_hs_add(
                        mt->arena,
                        ccc_pp_hs_intersect(mt->arena, tok.hideset, rparen_tok.hideset),
                        m->name_id
                    );

                    ccc_pp_tokvec_init(&sub);
                    while (bi < m->body_count && rc == UTILITY_SUCCESS) {
                        /* Stringification: # param */
                        if (pp_tok_is_punct_cstr(&m->body[bi], "#") && bi + 1U < m->body_count) {
                            int pi = pp_find_param_idx(m, m->body[bi + 1U].sym_id);
                            ccc_pp_tok_t str_tok;
                            if (pi < 0) {
                                rc = UTILITY_ERROR_INVALID_INPUT;
                                break;
                            }
                            rc = pp_stringify_arg(mt, args[pi].items, args[pi].count, &tok, &str_tok);
                            if (rc != UTILITY_SUCCESS) break;
                            str_tok.flags |= (m->body[bi].flags & CCC_PP_TOK_FLAG_HAS_SPACE);
                            rc = ccc_pp_tokvec_push(&sub, &str_tok);
                            bi += 2U;
                            continue;
                        }

                        /* Token pasting operator ## */
                        if (pp_tok_is_punct_cstr(&m->body[bi], "##") && bi + 1U < m->body_count) {
                            ccc_pp_tok_t lhs_tok;
                            ccc_pp_tokvec_t rhs_raw;
                            int pi;
                            ccc_pp_tok_t pasted;

                            ccc_pp_tokvec_init(&rhs_raw);
                            if (sub.count == 0U) {
                                memset(&lhs_tok, 0, sizeof(lhs_tok));
                                lhs_tok.flags = CCC_PP_TOK_FLAG_PLACEMKR;
                            } else {
                                lhs_tok = sub.items[--sub.count];
                            }

                            /* Right operand of ##: raw unexpanded if parameter */
                            bi++;
                            if (m->body[bi].kind == PP_TOK_IDENT &&
                                (pi = pp_find_param_idx(m, m->body[bi].sym_id)) >= 0) {
                                if (args[pi].count == 0U) {
                                    ccc_pp_tok_t pm;
                                    memset(&pm, 0, sizeof(pm));
                                    pm.flags = CCC_PP_TOK_FLAG_PLACEMKR;
                                    rc = ccc_pp_tokvec_push(&rhs_raw, &pm);
                                } else {
                                    size_t k;
                                    for (k = 0U; k < args[pi].count; k++) {
                                        rc = ccc_pp_tokvec_push(&rhs_raw, &args[pi].items[k]);
                                        if (rc != UTILITY_SUCCESS) break;
                                    }
                                }
                            } else {
                                ccc_pp_tok_t rt = m->body[bi];
                                rt.file_id = tok.file_id;
                                rt.line = tok.line;
                                rt.col = tok.col;
                                rc = ccc_pp_tokvec_push(&rhs_raw, &rt);
                            }

                            if (rc == UTILITY_SUCCESS && rhs_raw.count > 0U) {
                                size_t k;
                                rc = pp_paste_two(mt, &lhs_tok, &rhs_raw.items[0], &pasted);
                                if (rc == UTILITY_SUCCESS) {
                                    rc = ccc_pp_tokvec_push(&sub, &pasted);
                                }
                                for (k = 1U; k < rhs_raw.count && rc == UTILITY_SUCCESS; k++) {
                                    rc = ccc_pp_tokvec_push(&sub, &rhs_raw.items[k]);
                                }
                            }
                            ccc_pp_tokvec_destroy(&rhs_raw);
                            bi++;
                            continue;
                        }

                        /* Parameter occurrence */
                        if (m->body[bi].kind == PP_TOK_IDENT) {
                            int pi = pp_find_param_idx(m, m->body[bi].sym_id);
                            if (pi >= 0) {
                                int followed_by_paste = (bi + 1U < m->body_count &&
                                                         pp_tok_is_punct_cstr(&m->body[bi + 1U], "##"));
                                if (followed_by_paste) {
                                    /* Raw unexpanded argument for LHS of ## */
                                    if (args[pi].count == 0U) {
                                        ccc_pp_tok_t pm;
                                        memset(&pm, 0, sizeof(pm));
                                        pm.flags = CCC_PP_TOK_FLAG_PLACEMKR |
                                                   (m->body[bi].flags & CCC_PP_TOK_FLAG_HAS_SPACE);
                                        rc = ccc_pp_tokvec_push(&sub, &pm);
                                    } else {
                                        size_t k;
                                        for (k = 0U; k < args[pi].count && rc == UTILITY_SUCCESS; k++) {
                                            ccc_pp_tok_t t = args[pi].items[k];
                                            if (k == 0U) {
                                                t.flags = (t.flags & (~CCC_PP_TOK_FLAG_HAS_SPACE)) |
                                                          (m->body[bi].flags & CCC_PP_TOK_FLAG_HAS_SPACE);
                                            }
                                            rc = ccc_pp_tokvec_push(&sub, &t);
                                        }
                                    }
                                } else {
                                    /* Fully macro-expand argument before substitution */
                                    ccc_pp_tokvec_t exp_arg;
                                    size_t k;
                                    ccc_pp_tokvec_init(&exp_arg);
                                    rc = pp_expand_impl(
                                        mt,
                                        args[pi].items,
                                        args[pi].count,
                                        cur_file_id,
                                        cur_line_override,
                                        in_if_expr,
                                        depth + 1U,
                                        &exp_arg
                                    );
                                    for (k = 0U; k < exp_arg.count && rc == UTILITY_SUCCESS; k++) {
                                        ccc_pp_tok_t t = exp_arg.items[k];
                                        if (k == 0U) {
                                            t.flags = (t.flags & (~CCC_PP_TOK_FLAG_HAS_SPACE)) |
                                                      (m->body[bi].flags & CCC_PP_TOK_FLAG_HAS_SPACE);
                                        }
                                        rc = ccc_pp_tokvec_push(&sub, &t);
                                    }
                                    ccc_pp_tokvec_destroy(&exp_arg);
                                }
                                bi++;
                                continue;
                            }
                        }

                        /* Ordinary body token */
                        {
                            ccc_pp_tok_t t = m->body[bi];
                            t.file_id = tok.file_id;
                            t.line = tok.line;
                            t.col = tok.col;
                            rc = ccc_pp_tokvec_push(&sub, &t);
                            bi++;
                        }
                    }

                    if (rc == UTILITY_SUCCESS && sub.count > 0U) {
                        size_t k;
                        /* Strip placemarkers before pushback */
                        ccc_pp_tokvec_t clean;
                        ccc_pp_tokvec_init(&clean);
                        for (k = 0U; k < sub.count && rc == UTILITY_SUCCESS; k++) {
                            if ((sub.items[k].flags & CCC_PP_TOK_FLAG_PLACEMKR) == 0U) {
                                ccc_pp_tok_t t = sub.items[k];
                                t.hideset = ccc_pp_hs_union(mt->arena, t.hideset, hs_out);
                                rc = ccc_pp_tokvec_push(&clean, &t);
                            }
                        }
                        if (rc == UTILITY_SUCCESS && clean.count > 0U) {
                            clean.items[0].flags =
                                (clean.items[0].flags & (~CCC_PP_TOK_FLAG_HAS_SPACE)) |
                                (tok.flags & (CCC_PP_TOK_FLAG_HAS_SPACE | CCC_PP_TOK_FLAG_BOL));
                            if (mt->emitted_tokens + clean.count > mt->max_token_budget) {
                                if (mt->diag) {
                                    (void)utility_diag_bag_emit(
                                        mt->diag, UTILITY_DIAG_SEV_ERROR, 1109U,
                                        tok.file_id, tok.line, tok.col, 1U,
                                        UTILITY_DIAG_NO_PARENT,
                                        "preprocessor token expansion budget exceeded", NULL
                                    );
                                }
                                rc = UTILITY_ERR_SEC_BOMB_CAP;
                            } else {
                                mt->emitted_tokens++;
                                rc = pp_work_push_rev(&work, clean.items, clean.count);
                            }
                        }
                        ccc_pp_tokvec_destroy(&clean);
                    }
                    ccc_pp_tokvec_destroy(&sub);
                }

                for (ai = 0U; ai < arg_cap; ai++) {
                    ccc_pp_tokvec_destroy(&args[ai]);
                }
                free(args);
                if (rc != UTILITY_SUCCESS) break;
            }
        }
    }

    ccc_pp_tokvec_destroy(&work);
    return rc;
}

utility_error_t ccc_pp_macros_expand_stream(
    ccc_pp_macro_table_t *mt,
    const ccc_pp_tok_t *in_tokens,
    size_t in_count,
    utility_sym_id_t cur_file_id,
    utility_u32_t cur_line_override,
    int in_if_expr,
    ccc_pp_tokvec_t *out_tokens
) {
    if (!mt || !out_tokens) return UTILITY_ERROR_NULL_POINTER;
    if (in_count == 0U) return UTILITY_SUCCESS;
    return pp_expand_impl(
        mt,
        in_tokens,
        in_count,
        cur_file_id,
        cur_line_override,
        in_if_expr,
        0U,
        out_tokens
    );
}
