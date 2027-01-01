/******************************************************************************
- Filename:    utility_c89_parser.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room ANSI C89 Frontend Parser, Scoped Typedef
               Resolver, Arena AST Builder, Semantic Validator, Constant
               Folder, Declaration Harvester, and ccc_c CLI.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_c89_parser.h"

/* ============================================================================
 * Cursor & Diagnostic Helpers
 * ============================================================================ */

static const ccc_c89_tok_t *p_cur(const ccc_c89_ctx_t *ctx) {
    if (ctx->pos < ctx->toks.count) return &ctx->toks.items[ctx->pos];
    return &ctx->toks.items[ctx->toks.count - 1U];
}

static const ccc_c89_tok_t *p_peek(const ccc_c89_ctx_t *ctx, size_t delta) {
    if (ctx->pos + delta < ctx->toks.count) return &ctx->toks.items[ctx->pos + delta];
    return &ctx->toks.items[ctx->toks.count - 1U];
}

static int p_at_eof(const ccc_c89_ctx_t *ctx) {
    return p_cur(ctx)->kind == C89_TOK_EOF;
}

static int p_is_punct(const ccc_c89_ctx_t *ctx, const char *s) {
    const ccc_c89_tok_t *t = p_cur(ctx);
    return (t->kind == C89_TOK_PUNCT && utility_slice_eq_cstr(t->text, s));
}

static int p_match_punct(ccc_c89_ctx_t *ctx, const char *s) {
    if (p_is_punct(ctx, s)) {
        ctx->pos++;
        return 1;
    }
    return 0;
}

static int p_match_kw(ccc_c89_ctx_t *ctx, ccc_c89_tok_kind_t kw) {
    if (p_cur(ctx)->kind == kw) {
        ctx->pos++;
        return 1;
    }
    return 0;
}

static void p_err(ccc_c89_ctx_t *ctx, const ccc_c89_tok_t *tok, const char *msg) {
    const ccc_c89_tok_t *t = tok ? tok : p_cur(ctx);
    ctx->had_error = 1;
    if (ctx->diag) {
        (void)utility_diag_bag_emit(
            ctx->diag, UTILITY_DIAG_SEV_ERROR, 2100U,
            t->file_id, t->line, t->col,
            (t->text.len > 0U) ? (utility_u32_t)t->text.len : 1U,
            UTILITY_DIAG_NO_PARENT, msg, NULL
        );
    }
}

static int p_expect_punct(ccc_c89_ctx_t *ctx, const char *s) {
    if (p_match_punct(ctx, s)) return 1;
    p_err(ctx, NULL, "unexpected token (expected punctuator)");
    return 0;
}

static ccc_c89_ast_t *p_new_ast(ccc_c89_ctx_t *ctx, ccc_c89_ast_kind_t kind, const ccc_c89_tok_t *tok) {
    void *mem = NULL;
    ccc_c89_ast_t *n;
    if (utility_arena_calloc(ctx->arena, 1U, sizeof(ccc_c89_ast_t), &mem) != UTILITY_SUCCESS) {
        ctx->had_error = 1;
        return NULL;
    }
    n = (ccc_c89_ast_t *)mem;
    n->kind = kind;
    if (tok) {
        n->line = tok->line;
        n->col = tok->col;
    }
    return n;
}

int ccc_c89_is_typedef_name(const ccc_c89_ctx_t *ctx, utility_sym_id_t sym_id) {
    utility_sym_entry_t ent;
    if (!ctx || sym_id == UTILITY_SYM_INVALID) return 0;
    if (utility_symtab_lookup(&ctx->symtab, sym_id, UTILITY_SYM_NS_ORDINARY, &ent)) {
        return (ent.kind == C89_SYM_TYPEDEF) ? 1 : 0;
    }
    return 0;
}

static int p_starts_type_spec(const ccc_c89_ctx_t *ctx, size_t offset) {
    const ccc_c89_tok_t *t = p_peek(ctx, offset);
    switch (t->kind) {
        case C89_KW_VOID: case C89_KW_CHAR: case C89_KW_SHORT: case C89_KW_INT:
        case C89_KW_LONG: case C89_KW_FLOAT: case C89_KW_DOUBLE: case C89_KW_SIGNED:
        case C89_KW_UNSIGNED: case C89_KW_STRUCT: case C89_KW_UNION: case C89_KW_ENUM:
        case C89_KW_CONST: case C89_KW_VOLATILE:
            return 1;
        case C89_TOK_IDENT:
            return ccc_c89_is_typedef_name(ctx, t->sym_id);
        default:
            return 0;
    }
}

static int p_starts_decl(const ccc_c89_ctx_t *ctx) {
    const ccc_c89_tok_t *t = p_cur(ctx);
    switch (t->kind) {
        case C89_KW_TYPEDEF: case C89_KW_EXTERN: case C89_KW_STATIC:
        case C89_KW_AUTO: case C89_KW_REGISTER:
            return 1;
        default:
            break;
    }
    if (t->kind == C89_TOK_IDENT) {
        /* A label `T:` is NOT a declaration even if T is a typedef! */
        const ccc_c89_tok_t *n = p_peek(ctx, 1U);
        if (n->kind == C89_TOK_PUNCT && utility_slice_eq_cstr(n->text, ":")) {
            return 0;
        }
        return ccc_c89_is_typedef_name(ctx, t->sym_id);
    }
    return p_starts_type_spec(ctx, 0U);
}

/* Forward declarations */
static ccc_c89_type_t *p_parse_decl_specs(ccc_c89_ctx_t *ctx, ccc_c89_sc_t *out_sc);
static ccc_c89_type_t *p_parse_declarator(ccc_c89_ctx_t *ctx, ccc_c89_type_t *base,
                                          int allow_abstract, int allow_ident,
                                          utility_sym_id_t *out_name,
                                          utility_u32_t *out_line, utility_u32_t *out_col);
static ccc_c89_type_t *p_parse_type_name(ccc_c89_ctx_t *ctx);
static ccc_c89_ast_t  *p_parse_expr(ccc_c89_ctx_t *ctx);
static ccc_c89_ast_t  *p_parse_assign_expr(ccc_c89_ctx_t *ctx);
static ccc_c89_ast_t  *p_parse_cond_expr(ccc_c89_ctx_t *ctx);
static ccc_c89_ast_t  *p_parse_stmt(ccc_c89_ctx_t *ctx);
static ccc_c89_ast_t  *p_parse_compound_stmt(ccc_c89_ctx_t *ctx, int push_scope);
static ccc_c89_ast_t  *p_parse_initializer(ccc_c89_ctx_t *ctx);

/* ============================================================================
 * Expressions (Full 15-Level C89 Precedence + ICE Folding + Semantic Checks)
 * ============================================================================ */

static int p_eval_ice(ccc_c89_ctx_t *ctx, ccc_c89_ast_t *e, utility_i64_t *out_val) {
    if (!e || !e->is_ice) {
        p_err(ctx, NULL, "expression is not an integer constant expression");
        return 0;
    }
    if (out_val) *out_val = e->ice_i64;
    return 1;
}

static ccc_c89_ast_t *p_parse_primary(ccc_c89_ctx_t *ctx) {
    const ccc_c89_tok_t *t = p_cur(ctx);
    ccc_c89_ast_t *n;

    if (t->kind == C89_TOK_INT_LIT || t->kind == C89_TOK_CHAR_LIT) {
        ccc_c89_type_kind_t tk = C89_TY_INT;
        ctx->pos++;
        n = p_new_ast(ctx, C89_AST_INT_LIT, t);
        if (!n) return NULL;
        if (t->int_rank == C89_INT_UINT) tk = C89_TY_UINT;
        else if (t->int_rank == C89_INT_LONG) tk = C89_TY_LONG;
        else if (t->int_rank == C89_INT_ULONG) tk = C89_TY_ULONG;
        n->type = ccc_c89_type_prim(ctx->arena, tk, C89_QUAL_NONE);
        n->is_ice = 1;
        n->ice_u64 = t->uval;
        n->ice_i64 = (utility_i64_t)t->uval;
        n->ice_unsigned = (tk == C89_TY_UINT || tk == C89_TY_ULONG) ? 1 : 0;
        return n;
    }

    if (t->kind == C89_TOK_FLOAT_LIT) {
        ccc_c89_type_kind_t tk = C89_TY_DOUBLE;
        ctx->pos++;
        n = p_new_ast(ctx, C89_AST_FLOAT_LIT, t);
        if (!n) return NULL;
        if (t->flt_rank == C89_FLT_FLOAT) tk = C89_TY_FLOAT;
        else if (t->flt_rank == C89_FLT_LDOUBLE) tk = C89_TY_LDOUBLE;
        n->type = ccc_c89_type_prim(ctx->arena, tk, C89_QUAL_NONE);
        n->fval = t->fval;
        return n;
    }

    if (t->kind == C89_TOK_STR_LIT) {
        ccc_c89_type_t *ch = ccc_c89_type_prim(ctx->arena, C89_TY_CHAR, C89_QUAL_NONE);
        ctx->pos++;
        n = p_new_ast(ctx, C89_AST_STR_LIT, t);
        if (!n) return NULL;
        n->op = t->text;
        n->type = ccc_c89_type_array(ctx->arena, ch, t->text.len + 1U, 1);
        n->is_lvalue = 1;
        return n;
    }

    if (t->kind == C89_TOK_IDENT) {
        utility_sym_entry_t ent;
        ctx->pos++;
        n = p_new_ast(ctx, C89_AST_IDENT, t);
        if (!n) return NULL;
        n->name_id = t->sym_id;
        if (utility_symtab_lookup(&ctx->symtab, t->sym_id, UTILITY_SYM_NS_ORDINARY, &ent)) {
            if (ent.kind == C89_SYM_ENUMVAL) {
                n->type = ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
                n->is_ice = 1;
                n->ice_u64 = ent.aux_u64;
                n->ice_i64 = (utility_i64_t)ent.aux_u64;
                n->ice_unsigned = 0;
                n->is_lvalue = 0;
            } else {
                n->type = (ccc_c89_type_t *)ent.user_ptr;
                n->is_lvalue = (n->type && n->type->kind != C89_TY_FUNC && n->type->kind != C89_TY_ARRAY) ? 1 : 0;
            }
        } else {
            /* C89 allows implicit int function calls; otherwise report undeclared identifier */
            if (!p_is_punct(ctx, "(") && !ctx->header_tolerant) {
                p_err(ctx, t, "undeclared identifier");
            }
            n->type = ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
            n->is_lvalue = 1;
        }
        return n;
    }

    if (p_match_punct(ctx, "(")) {
        n = p_parse_expr(ctx);
        (void)p_expect_punct(ctx, ")");
        return n;
    }

    p_err(ctx, t, "expected primary expression");
    if (!p_at_eof(ctx)) ctx->pos++;
    return p_new_ast(ctx, C89_AST_INT_LIT, t);
}

static ccc_c89_ast_t *p_parse_postfix(ccc_c89_ctx_t *ctx) {
    ccc_c89_ast_t *e = p_parse_primary(ctx);
    while (!p_at_eof(ctx) && !ctx->had_error) {
        const ccc_c89_tok_t *t = p_cur(ctx);
        if (p_match_punct(ctx, "[")) {
            ccc_c89_ast_t *idx = p_parse_expr(ctx);
            ccc_c89_ast_t *n = p_new_ast(ctx, C89_AST_INDEX, t);
            ccc_c89_type_t *et = e ? ccc_c89_type_decay(ctx->arena, e->type) : NULL;
            (void)p_expect_punct(ctx, "]");
            if (!n) return e;
            n->a = e;
            n->b = idx;
            if (et && et->kind == C89_TY_PTR && et->base) {
                n->type = et->base;
            } else if (idx && idx->type && idx->type->kind == C89_TY_PTR && idx->type->base) {
                n->type = idx->type->base;
            } else {
                n->type = ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
            }
            n->is_lvalue = (n->type && n->type->kind != C89_TY_ARRAY && n->type->kind != C89_TY_FUNC) ? 1 : 0;
            e = n;
        } else if (p_match_punct(ctx, "(")) {
            ccc_c89_ast_t *n = p_new_ast(ctx, C89_AST_CALL, t);
            ccc_c89_ast_t *head = NULL;
            ccc_c89_ast_t *tail = NULL;
            size_t argc = 0U;
            if (!p_is_punct(ctx, ")")) {
                for (;;) {
                    ccc_c89_ast_t *arg = p_parse_assign_expr(ctx);
                    if (arg) {
                        if (!head) head = arg; else tail->next = arg;
                        tail = arg;
                        argc++;
                    }
                    if (!p_match_punct(ctx, ",")) break;
                }
            }
            (void)p_expect_punct(ctx, ")");
            if (!n) return e;
            n->a = e;
            n->b = head;
            {
                ccc_c89_type_t *ft = e ? e->type : NULL;
                if (ft && ft->kind == C89_TY_PTR && ft->base && ft->base->kind == C89_TY_FUNC) {
                    ft = ft->base;
                }
                if (ft && ft->kind == C89_TY_FUNC) {
                    if (!ft->is_knr) {
                        if (argc < ft->param_count || (!ft->is_variadic && argc > ft->param_count)) {
                            p_err(ctx, t, "function call argument count mismatch");
                        }
                    }
                    n->type = ft->base ? ft->base : ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
                } else {
                    n->type = ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
                }
            }
            n->is_lvalue = 0;
            e = n;
        } else if (p_is_punct(ctx, ".") || p_is_punct(ctx, "->")) {
            int is_arrow = p_is_punct(ctx, "->");
            const ccc_c89_tok_t *mt;
            ccc_c89_ast_t *n;
            ccc_c89_type_t *rec = NULL;
            ctx->pos++;
            mt = p_cur(ctx);
            if (mt->kind != C89_TOK_IDENT) {
                p_err(ctx, mt, "expected member name");
                break;
            }
            ctx->pos++;
            n = p_new_ast(ctx, C89_AST_MEMBER, t);
            if (!n) return e;
            n->a = e;
            n->op = t->text;
            n->name_id = mt->sym_id;
            if (e && e->type) {
                rec = is_arrow ? ((e->type->kind == C89_TY_PTR) ? e->type->base : NULL) : e->type;
            }
            if (rec && (rec->kind == C89_TY_STRUCT || rec->kind == C89_TY_UNION)) {
                const ccc_c89_field_t *fld = ccc_c89_type_find_field(rec, mt->sym_id);
                if (!fld) {
                    p_err(ctx, mt, "struct/union has no such member");
                    n->type = ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
                } else {
                    n->type = fld->type;
                    if ((rec->quals & C89_QUAL_CONST) != 0U) {
                        n->type = ccc_c89_type_with_quals(ctx->arena, n->type, C89_QUAL_CONST);
                    }
                }
            } else {
                p_err(ctx, t, "member access on non-struct/union type");
                n->type = ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
            }
            n->is_lvalue = (is_arrow || (e && e->is_lvalue)) ? 1 : 0;
            if (n->type && n->type->kind == C89_TY_ARRAY) n->is_lvalue = 0;
            e = n;
        } else if (p_is_punct(ctx, "++") || p_is_punct(ctx, "--")) {
            ccc_c89_ast_t *n = p_new_ast(ctx, C89_AST_UNARY, t);
            ctx->pos++;
            if (e && (!e->is_lvalue || (e->type && (e->type->quals & C89_QUAL_CONST) != 0U))) {
                p_err(ctx, t, "cannot modify non-lvalue or const-qualified operand");
            }
            if (!n) return e;
            n->op = t->text;
            n->a = e;
            n->type = e ? e->type : ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
            n->is_lvalue = 0;
            e = n;
        } else {
            break;
        }
    }
    return e;
}

static ccc_c89_ast_t *p_parse_cast(ccc_c89_ctx_t *ctx);

static ccc_c89_ast_t *p_parse_unary(ccc_c89_ctx_t *ctx) {
    const ccc_c89_tok_t *t = p_cur(ctx);
    ccc_c89_ast_t *n;

    if (ctx->expr_depth > 256U) {
        p_err(ctx, t, "expression nesting depth exceeded");
        return p_new_ast(ctx, C89_AST_INT_LIT, t);
    }
    ctx->expr_depth++;

    if (p_match_kw(ctx, C89_KW_SIZEOF)) {
        ccc_c89_type_t *ty = NULL;
        n = p_new_ast(ctx, C89_AST_SIZEOF, t);
        if (p_is_punct(ctx, "(") && p_starts_type_spec(ctx, 1U)) {
            ctx->pos++;
            ty = p_parse_type_name(ctx);
            (void)p_expect_punct(ctx, ")");
        } else {
            ccc_c89_ast_t *sub = p_parse_unary(ctx);
            ty = sub ? sub->type : NULL;
            if (n) n->a = sub;
        }
        if (!ty || !ty->is_complete) {
            p_err(ctx, t, "invalid application of 'sizeof' to incomplete type");
        }
        if (n) {
            n->type = ccc_c89_type_prim(ctx->arena, C89_TY_ULONG, C89_QUAL_NONE);
            n->is_ice = 1;
            n->ice_u64 = ty ? (utility_u64_t)ty->size : 0U;
            n->ice_i64 = (utility_i64_t)n->ice_u64;
            n->ice_unsigned = 1;
        }
        ctx->expr_depth--;
        return n;
    }

    if (p_is_punct(ctx, "++") || p_is_punct(ctx, "--")) {
        ccc_c89_ast_t *sub;
        ctx->pos++;
        sub = p_parse_unary(ctx);
        if (sub && (!sub->is_lvalue || (sub->type && (sub->type->quals & C89_QUAL_CONST) != 0U))) {
            p_err(ctx, t, "cannot modify non-lvalue or const-qualified operand");
        }
        n = p_new_ast(ctx, C89_AST_UNARY, t);
        if (n) {
            n->op = t->text;
            n->a = sub;
            n->type = sub ? sub->type : ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
        }
        ctx->expr_depth--;
        return n;
    }

    if (p_is_punct(ctx, "&") || p_is_punct(ctx, "*") || p_is_punct(ctx, "+") ||
        p_is_punct(ctx, "-") || p_is_punct(ctx, "~") || p_is_punct(ctx, "!")) {
        ccc_c89_ast_t *sub;
        char opch = t->text.data[0];
        ctx->pos++;
        sub = p_parse_cast(ctx);
        n = p_new_ast(ctx, C89_AST_UNARY, t);
        if (n) {
            n->op = t->text;
            n->a = sub;
            if (opch == '&') {
                n->type = ccc_c89_type_ptr(ctx->arena, sub ? sub->type : NULL, C89_QUAL_NONE);
            } else if (opch == '*') {
                ccc_c89_type_t *dt = sub ? ccc_c89_type_decay(ctx->arena, sub->type) : NULL;
                if (dt && dt->kind == C89_TY_PTR && dt->base) {
                    n->type = dt->base;
                    n->is_lvalue = (n->type->kind != C89_TY_ARRAY && n->type->kind != C89_TY_FUNC) ? 1 : 0;
                } else {
                    p_err(ctx, t, "cannot dereference non-pointer type");
                    n->type = ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
                }
            } else if (opch == '!') {
                n->type = ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
                if (sub && sub->is_ice) {
                    n->is_ice = 1;
                    n->ice_u64 = (sub->ice_u64 == 0U) ? 1U : 0U;
                    n->ice_i64 = (utility_i64_t)n->ice_u64;
                }
            } else {
                ccc_c89_type_t *pt = sub ? ccc_c89_type_promote_int(ctx->arena, sub->type) : NULL;
                n->type = pt ? pt : ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
                if (sub && sub->is_ice) {
                    n->is_ice = 1;
                    n->ice_unsigned = ccc_c89_type_is_unsigned(n->type);
                    if (opch == '+') n->ice_u64 = sub->ice_u64;
                    else if (opch == '-') n->ice_u64 = (utility_u64_t)(0U - sub->ice_u64);
                    else if (opch == '~') n->ice_u64 = ~sub->ice_u64;
                    n->ice_i64 = (utility_i64_t)n->ice_u64;
                }
            }
        }
        ctx->expr_depth--;
        return n;
    }

    n = p_parse_postfix(ctx);
    ctx->expr_depth--;
    return n;
}

static ccc_c89_ast_t *p_parse_cast(ccc_c89_ctx_t *ctx) {
    if (p_is_punct(ctx, "(") && p_starts_type_spec(ctx, 1U)) {
        const ccc_c89_tok_t *t = p_cur(ctx);
        ccc_c89_type_t *ty;
        ccc_c89_ast_t *sub;
        ccc_c89_ast_t *n;
        ctx->pos++;
        ty = p_parse_type_name(ctx);
        (void)p_expect_punct(ctx, ")");
        sub = p_parse_cast(ctx);
        n = p_new_ast(ctx, C89_AST_CAST, t);
        if (n) {
            n->type = ty ? ty : ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
            n->a = sub;
            if (sub && sub->is_ice && ccc_c89_type_is_integer(n->type)) {
                n->is_ice = 1;
                n->ice_u64 = sub->ice_u64;
                n->ice_i64 = sub->ice_i64;
                n->ice_unsigned = ccc_c89_type_is_unsigned(n->type);
            }
        }
        return n;
    }
    return p_parse_unary(ctx);
}

static int p_binop_prec(const ccc_c89_tok_t *t) {
    if (t->kind != C89_TOK_PUNCT) return -1;
    if (utility_slice_eq_cstr(t->text, "||")) return 3;
    if (utility_slice_eq_cstr(t->text, "&&")) return 4;
    if (utility_slice_eq_cstr(t->text, "|"))  return 5;
    if (utility_slice_eq_cstr(t->text, "^"))  return 6;
    if (utility_slice_eq_cstr(t->text, "&"))  return 7;
    if (utility_slice_eq_cstr(t->text, "==") || utility_slice_eq_cstr(t->text, "!=")) return 8;
    if (utility_slice_eq_cstr(t->text, "<")  || utility_slice_eq_cstr(t->text, "<=") ||
        utility_slice_eq_cstr(t->text, ">")  || utility_slice_eq_cstr(t->text, ">=")) return 9;
    if (utility_slice_eq_cstr(t->text, "<<") || utility_slice_eq_cstr(t->text, ">>")) return 10;
    if (utility_slice_eq_cstr(t->text, "+")  || utility_slice_eq_cstr(t->text, "-"))  return 11;
    if (utility_slice_eq_cstr(t->text, "*")  || utility_slice_eq_cstr(t->text, "/")  ||
        utility_slice_eq_cstr(t->text, "%"))  return 12;
    return -1;
}

static void p_fold_binary(ccc_c89_ctx_t *ctx, ccc_c89_ast_t *n, const ccc_c89_tok_t *op) {
    ccc_c89_ast_t *a = n->a;
    ccc_c89_ast_t *b = n->b;
    ccc_c89_type_t *ta = a ? ccc_c89_type_decay(ctx->arena, a->type) : NULL;
    ccc_c89_type_t *tb = b ? ccc_c89_type_decay(ctx->arena, b->type) : NULL;

    /* Pointer arithmetic & pointer subtraction */
    if (utility_slice_eq_cstr(op->text, "+") || utility_slice_eq_cstr(op->text, "-")) {
        if (ta && ta->kind == C89_TY_PTR && tb && tb->kind == C89_TY_PTR &&
            utility_slice_eq_cstr(op->text, "-")) {
            if (!ta->base || !ta->base->is_complete) {
                p_err(ctx, op, "pointer arithmetic on incomplete type");
            }
            n->type = ccc_c89_type_prim(ctx->arena, C89_TY_LONG, C89_QUAL_NONE);
            return;
        }
        if (ta && ta->kind == C89_TY_PTR) {
            if (!ta->base || !ta->base->is_complete) {
                p_err(ctx, op, "pointer arithmetic on incomplete type");
            }
            n->type = ta;
            return;
        }
        if (tb && tb->kind == C89_TY_PTR && utility_slice_eq_cstr(op->text, "+")) {
            if (!tb->base || !tb->base->is_complete) {
                p_err(ctx, op, "pointer arithmetic on incomplete type");
            }
            n->type = tb;
            return;
        }
    }

    if (utility_slice_eq_cstr(op->text, "&&") || utility_slice_eq_cstr(op->text, "||") ||
        utility_slice_eq_cstr(op->text, "==") || utility_slice_eq_cstr(op->text, "!=") ||
        utility_slice_eq_cstr(op->text, "<")  || utility_slice_eq_cstr(op->text, "<=") ||
        utility_slice_eq_cstr(op->text, ">")  || utility_slice_eq_cstr(op->text, ">=")) {
        n->type = ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
    } else if (utility_slice_eq_cstr(op->text, "<<") || utility_slice_eq_cstr(op->text, ">>")) {
        n->type = ta ? ccc_c89_type_promote_int(ctx->arena, ta) :
                       ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
    } else if (ta && tb && ccc_c89_type_is_arith(ta) && ccc_c89_type_is_arith(tb)) {
        n->type = ccc_c89_type_usual_arith(ctx->arena, ta, tb);
    } else {
        n->type = ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
    }

    if (a && b && a->is_ice && b->is_ice) {
        int uns = (a->ice_unsigned || b->ice_unsigned) ? 1 : 0;
        utility_u64_t ua = a->ice_u64;
        utility_u64_t ub = b->ice_u64;
        utility_i64_t sa = a->ice_i64;
        utility_i64_t sb = b->ice_i64;
        utility_u64_t r = 0U;
        int ok = 1;

        if (utility_slice_eq_cstr(op->text, "+")) r = ua + ub;
        else if (utility_slice_eq_cstr(op->text, "-")) r = ua - ub;
        else if (utility_slice_eq_cstr(op->text, "*")) r = ua * ub;
        else if (utility_slice_eq_cstr(op->text, "/")) {
            if (ub == 0U) ok = 0;
            else r = uns ? (ua / ub) : (utility_u64_t)(sa / sb);
        } else if (utility_slice_eq_cstr(op->text, "%")) {
            if (ub == 0U) ok = 0;
            else r = uns ? (ua % ub) : (utility_u64_t)(sa % sb);
        } else if (utility_slice_eq_cstr(op->text, "<<")) r = ua << (ub & 63U);
        else if (utility_slice_eq_cstr(op->text, ">>")) r = uns ? (ua >> (ub & 63U)) : (utility_u64_t)(sa >> (ub & 63U));
        else if (utility_slice_eq_cstr(op->text, "&")) r = ua & ub;
        else if (utility_slice_eq_cstr(op->text, "|")) r = ua | ub;
        else if (utility_slice_eq_cstr(op->text, "^")) r = ua ^ ub;
        else if (utility_slice_eq_cstr(op->text, "==")) { r = (ua == ub) ? 1U : 0U; uns = 0; }
        else if (utility_slice_eq_cstr(op->text, "!=")) { r = (ua != ub) ? 1U : 0U; uns = 0; }
        else if (utility_slice_eq_cstr(op->text, "<"))  { r = (uns ? (ua < ub) : (sa < sb)) ? 1U : 0U; uns = 0; }
        else if (utility_slice_eq_cstr(op->text, "<=")) { r = (uns ? (ua <= ub) : (sa <= sb)) ? 1U : 0U; uns = 0; }
        else if (utility_slice_eq_cstr(op->text, ">"))  { r = (uns ? (ua > ub) : (sa > sb)) ? 1U : 0U; uns = 0; }
        else if (utility_slice_eq_cstr(op->text, ">=")) { r = (uns ? (ua >= ub) : (sa >= sb)) ? 1U : 0U; uns = 0; }
        else if (utility_slice_eq_cstr(op->text, "&&")) { r = (ua != 0U && ub != 0U) ? 1U : 0U; uns = 0; }
        else if (utility_slice_eq_cstr(op->text, "||")) { r = (ua != 0U || ub != 0U) ? 1U : 0U; uns = 0; }
        else ok = 0;

        if (ok) {
            n->is_ice = 1;
            n->ice_u64 = r;
            n->ice_i64 = (utility_i64_t)r;
            n->ice_unsigned = uns;
        }
    }
}

static ccc_c89_ast_t *p_parse_bin_rhs(ccc_c89_ctx_t *ctx, int min_prec, ccc_c89_ast_t *lhs) {
    while (!p_at_eof(ctx) && !ctx->had_error) {
        const ccc_c89_tok_t *op = p_cur(ctx);
        int prec = p_binop_prec(op);
        ccc_c89_ast_t *rhs;
        ccc_c89_ast_t *n;

        if (prec < min_prec) break;
        ctx->pos++;
        rhs = p_parse_cast(ctx);
        while (!p_at_eof(ctx)) {
            int next_prec = p_binop_prec(p_cur(ctx));
            if (next_prec > prec) {
                rhs = p_parse_bin_rhs(ctx, next_prec, rhs);
            } else {
                break;
            }
        }
        n = p_new_ast(ctx, C89_AST_BINARY, op);
        if (!n) return lhs;
        n->op = op->text;
        n->a = lhs;
        n->b = rhs;
        p_fold_binary(ctx, n, op);
        lhs = n;
    }
    return lhs;
}

static ccc_c89_ast_t *p_parse_cond_expr(ccc_c89_ctx_t *ctx) {
    ccc_c89_ast_t *cond = p_parse_bin_rhs(ctx, 3, p_parse_cast(ctx));
    if (p_is_punct(ctx, "?")) {
        const ccc_c89_tok_t *t = p_cur(ctx);
        ccc_c89_ast_t *then_e;
        ccc_c89_ast_t *else_e;
        ccc_c89_ast_t *n;
        ctx->pos++;
        then_e = p_parse_expr(ctx);
        (void)p_expect_punct(ctx, ":");
        else_e = p_parse_cond_expr(ctx);
        n = p_new_ast(ctx, C89_AST_TERNARY, t);
        if (!n) return cond;
        n->a = cond;
        n->b = then_e;
        n->c = else_e;
        if (then_e && else_e && then_e->type && else_e->type &&
            ccc_c89_type_is_arith(then_e->type) && ccc_c89_type_is_arith(else_e->type)) {
            n->type = ccc_c89_type_usual_arith(ctx->arena, then_e->type, else_e->type);
        } else if (then_e && then_e->type) {
            n->type = ccc_c89_type_decay(ctx->arena, then_e->type);
        } else {
            n->type = ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
        }
        if (cond && cond->is_ice && then_e && else_e && then_e->is_ice && else_e->is_ice) {
            ccc_c89_ast_t *chosen = (cond->ice_u64 != 0U) ? then_e : else_e;
            n->is_ice = 1;
            n->ice_u64 = chosen->ice_u64;
            n->ice_i64 = chosen->ice_i64;
            n->ice_unsigned = chosen->ice_unsigned;
        }
        return n;
    }
    return cond;
}

static int p_is_assign_op(const ccc_c89_tok_t *t) {
    if (t->kind != C89_TOK_PUNCT) return 0;
    return utility_slice_eq_cstr(t->text, "=")   || utility_slice_eq_cstr(t->text, "+=")  ||
           utility_slice_eq_cstr(t->text, "-=")  || utility_slice_eq_cstr(t->text, "*=")  ||
           utility_slice_eq_cstr(t->text, "/=")  || utility_slice_eq_cstr(t->text, "%=")  ||
           utility_slice_eq_cstr(t->text, "<<=") || utility_slice_eq_cstr(t->text, ">>=") ||
           utility_slice_eq_cstr(t->text, "&=")  || utility_slice_eq_cstr(t->text, "^=")  ||
           utility_slice_eq_cstr(t->text, "|=");
}

static ccc_c89_ast_t *p_parse_assign_expr(ccc_c89_ctx_t *ctx) {
    ccc_c89_ast_t *lhs = p_parse_cond_expr(ctx);
    if (p_is_assign_op(p_cur(ctx))) {
        const ccc_c89_tok_t *op = p_cur(ctx);
        ccc_c89_ast_t *rhs;
        ccc_c89_ast_t *n;
        ctx->pos++;
        if (lhs && (!lhs->is_lvalue || (lhs->type && (lhs->type->quals & C89_QUAL_CONST) != 0U))) {
            p_err(ctx, op, "assignment to non-lvalue or const-qualified object");
        }
        rhs = p_parse_assign_expr(ctx);
        n = p_new_ast(ctx, C89_AST_BINARY, op);
        if (!n) return lhs;
        n->op = op->text;
        n->a = lhs;
        n->b = rhs;
        n->type = lhs ? lhs->type : ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
        return n;
    }
    return lhs;
}

static ccc_c89_ast_t *p_parse_expr(ccc_c89_ctx_t *ctx) {
    ccc_c89_ast_t *lhs = p_parse_assign_expr(ctx);
    while (p_is_punct(ctx, ",")) {
        const ccc_c89_tok_t *op = p_cur(ctx);
        ccc_c89_ast_t *rhs;
        ccc_c89_ast_t *n;
        ctx->pos++;
        rhs = p_parse_assign_expr(ctx);
        n = p_new_ast(ctx, C89_AST_BINARY, op);
        if (!n) return lhs;
        n->op = op->text;
        n->a = lhs;
        n->b = rhs;
        n->type = rhs ? rhs->type : ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
        lhs = n;
    }
    return lhs;
}

/* ============================================================================
 * Declarations, Specifiers, Structs/Unions/Enums & Spiral Declarators
 * ============================================================================ */

static ccc_c89_type_t *p_parse_enum_spec(ccc_c89_ctx_t *ctx) {
    const ccc_c89_tok_t *start = p_cur(ctx);
    utility_sym_id_t tag_id = UTILITY_SYM_INVALID;
    ccc_c89_type_t *ty;

    ctx->pos++; /* consume 'enum' */
    if (p_cur(ctx)->kind == C89_TOK_IDENT) {
        tag_id = p_cur(ctx)->sym_id;
        ctx->pos++;
    }
    ty = ccc_c89_type_prim(ctx->arena, C89_TY_ENUM, C89_QUAL_NONE);
    if (ty) ty->tag_id = tag_id;

    if (tag_id != UTILITY_SYM_INVALID) {
        utility_sym_entry_t ent;
        if (!utility_symtab_lookup_current(&ctx->symtab, tag_id, UTILITY_SYM_NS_TAG, &ent)) {
            memset(&ent, 0, sizeof(ent));
            ent.sym_id = tag_id;
            ent.ns = UTILITY_SYM_NS_TAG;
            ent.kind = C89_SYM_TAG;
            ent.line = start->line;
            ent.col = start->col;
            ent.user_ptr = ty;
            (void)utility_symtab_define(&ctx->symtab, &ent);
        }
    }

    if (p_match_punct(ctx, "{")) {
        utility_i64_t next_val = 0L;
        while (!p_at_eof(ctx) && !p_is_punct(ctx, "}")) {
            const ccc_c89_tok_t *et = p_cur(ctx);
            utility_sym_entry_t ent;
            if (et->kind != C89_TOK_IDENT) {
                p_err(ctx, et, "expected enumerator identifier");
                break;
            }
            ctx->pos++;
            if (p_match_punct(ctx, "=")) {
                ccc_c89_ast_t *ce = p_parse_cond_expr(ctx);
                (void)p_eval_ice(ctx, ce, &next_val);
            }
            memset(&ent, 0, sizeof(ent));
            ent.sym_id = et->sym_id;
            ent.ns = UTILITY_SYM_NS_ORDINARY;
            ent.kind = C89_SYM_ENUMVAL;
            ent.line = et->line;
            ent.col = et->col;
            ent.aux_u64 = (utility_u64_t)next_val;
            ent.user_ptr = ty;
            (void)utility_symtab_define(&ctx->symtab, &ent);
            next_val++;
            if (!p_match_punct(ctx, ",")) break;
        }
        (void)p_expect_punct(ctx, "}");
    }
    return ty;
}

static ccc_c89_type_t *p_parse_record_spec(ccc_c89_ctx_t *ctx, ccc_c89_type_kind_t rkind) {
    const ccc_c89_tok_t *start = p_cur(ctx);
    utility_sym_id_t tag_id = UTILITY_SYM_INVALID;
    ccc_c89_type_t *rec = NULL;
    int has_body;

    ctx->pos++; /* consume 'struct' or 'union' */
    if (p_cur(ctx)->kind == C89_TOK_IDENT) {
        tag_id = p_cur(ctx)->sym_id;
        ctx->pos++;
    }
    has_body = p_is_punct(ctx, "{");

    if (tag_id != UTILITY_SYM_INVALID) {
        utility_sym_entry_t ent;
        if (has_body) {
            if (utility_symtab_lookup_current(&ctx->symtab, tag_id, UTILITY_SYM_NS_TAG, &ent)) {
                rec = (ccc_c89_type_t *)ent.user_ptr;
            }
        } else {
            if (utility_symtab_lookup(&ctx->symtab, tag_id, UTILITY_SYM_NS_TAG, &ent)) {
                rec = (ccc_c89_type_t *)ent.user_ptr;
            }
        }
        if (!rec) {
            rec = ccc_c89_type_record_new(ctx->arena, rkind, tag_id);
            memset(&ent, 0, sizeof(ent));
            ent.sym_id = tag_id;
            ent.ns = UTILITY_SYM_NS_TAG;
            ent.kind = C89_SYM_TAG;
            ent.line = start->line;
            ent.col = start->col;
            ent.user_ptr = rec;
            (void)utility_symtab_define(&ctx->symtab, &ent);
        }
    } else {
        rec = ccc_c89_type_record_new(ctx->arena, rkind, UTILITY_SYM_INVALID);
    }

    if (has_body && rec) {
        ccc_c89_field_t *fhead = NULL;
        ccc_c89_field_t *ftail = NULL;
        ctx->pos++; /* consume '{' */
        while (!p_at_eof(ctx) && !p_is_punct(ctx, "}") && !ctx->had_error) {
            ccc_c89_sc_t sc = C89_SC_NONE;
            ccc_c89_type_t *base = p_parse_decl_specs(ctx, &sc);
            if (sc != C89_SC_NONE) {
                p_err(ctx, NULL, "storage class specifier not permitted on struct/union member");
            }
            for (;;) {
                utility_sym_id_t fname = UTILITY_SYM_INVALID;
                ccc_c89_type_t *fty = base;
                int is_bf = 0;
                utility_i64_t bw = 0L;
                void *fmem = NULL;
                ccc_c89_field_t *fld;

                if (!p_is_punct(ctx, ":") && !p_is_punct(ctx, ";")) {
                    fty = p_parse_declarator(ctx, base, 0, 1, &fname, NULL, NULL);
                }
                if (p_match_punct(ctx, ":")) {
                    ccc_c89_ast_t *ce = p_parse_cond_expr(ctx);
                    is_bf = 1;
                    if (p_eval_ice(ctx, ce, &bw) && bw < 0L) {
                        p_err(ctx, NULL, "negative bitfield width");
                        bw = 0L;
                    }
                }
                if (utility_arena_calloc(ctx->arena, 1U, sizeof(ccc_c89_field_t), &fmem) == UTILITY_SUCCESS) {
                    fld = (ccc_c89_field_t *)fmem;
                    fld->name_id = fname;
                    fld->type = fty;
                    fld->is_bitfield = is_bf;
                    fld->bit_width = (utility_u32_t)bw;
                    if (!fhead) fhead = fld; else ftail->next = fld;
                    ftail = fld;
                    rec->field_count++;
                }
                if (!p_match_punct(ctx, ",")) break;
            }
            (void)p_expect_punct(ctx, ";");
        }
        (void)p_expect_punct(ctx, "}");
        rec->fields = fhead;
        if (ccc_c89_type_layout_record(rec) != UTILITY_SUCCESS) {
            p_err(ctx, start, "incomplete or invalid member in struct/union layout");
        }
    }
    return rec;
}

static ccc_c89_type_t *p_parse_decl_specs(ccc_c89_ctx_t *ctx, ccc_c89_sc_t *out_sc) {
    ccc_c89_sc_t sc = C89_SC_NONE;
    utility_u32_t quals = C89_QUAL_NONE;
    int c_void = 0, c_char = 0, c_short = 0, c_int = 0, c_long = 0;
    int c_float = 0, c_double = 0, c_signed = 0, c_unsigned = 0;
    ccc_c89_type_t *user_ty = NULL;
    int any = 0;
    const ccc_c89_tok_t *start = p_cur(ctx);

    while (!p_at_eof(ctx)) {
        const ccc_c89_tok_t *t = p_cur(ctx);
        ccc_c89_sc_t next_sc = C89_SC_NONE;

        if (t->kind == C89_KW_TYPEDEF) next_sc = C89_SC_TYPEDEF;
        else if (t->kind == C89_KW_EXTERN) next_sc = C89_SC_EXTERN;
        else if (t->kind == C89_KW_STATIC) next_sc = C89_SC_STATIC;
        else if (t->kind == C89_KW_AUTO) next_sc = C89_SC_AUTO;
        else if (t->kind == C89_KW_REGISTER) next_sc = C89_SC_REGISTER;

        if (next_sc != C89_SC_NONE) {
            if (sc != C89_SC_NONE) p_err(ctx, t, "multiple storage class specifiers");
            sc = next_sc;
            ctx->pos++;
            any = 1;
            continue;
        }
        if (t->kind == C89_KW_CONST) { quals |= C89_QUAL_CONST; ctx->pos++; any = 1; continue; }
        if (t->kind == C89_KW_VOLATILE) { quals |= C89_QUAL_VOLATILE; ctx->pos++; any = 1; continue; }
        if (t->kind == C89_KW_VOID) { c_void++; ctx->pos++; any = 1; continue; }
        if (t->kind == C89_KW_CHAR) { c_char++; ctx->pos++; any = 1; continue; }
        if (t->kind == C89_KW_SHORT) { c_short++; ctx->pos++; any = 1; continue; }
        if (t->kind == C89_KW_INT) { c_int++; ctx->pos++; any = 1; continue; }
        if (t->kind == C89_KW_LONG) { c_long++; ctx->pos++; any = 1; continue; }
        if (t->kind == C89_KW_FLOAT) { c_float++; ctx->pos++; any = 1; continue; }
        if (t->kind == C89_KW_DOUBLE) { c_double++; ctx->pos++; any = 1; continue; }
        if (t->kind == C89_KW_SIGNED) { c_signed++; ctx->pos++; any = 1; continue; }
        if (t->kind == C89_KW_UNSIGNED) { c_unsigned++; ctx->pos++; any = 1; continue; }
        if (t->kind == C89_KW_STRUCT) {
            if (user_ty) p_err(ctx, t, "multiple type specifiers");
            user_ty = p_parse_record_spec(ctx, C89_TY_STRUCT);
            any = 1;
            continue;
        }
        if (t->kind == C89_KW_UNION) {
            if (user_ty) p_err(ctx, t, "multiple type specifiers");
            user_ty = p_parse_record_spec(ctx, C89_TY_UNION);
            any = 1;
            continue;
        }
        if (t->kind == C89_KW_ENUM) {
            if (user_ty) p_err(ctx, t, "multiple type specifiers");
            user_ty = p_parse_enum_spec(ctx);
            any = 1;
            continue;
        }
        if (t->kind == C89_TOK_IDENT && !user_ty &&
            !(c_void || c_char || c_short || c_int || c_long || c_float || c_double || c_signed || c_unsigned) &&
            ccc_c89_is_typedef_name(ctx, t->sym_id)) {
            utility_sym_entry_t ent;
            if (utility_symtab_lookup(&ctx->symtab, t->sym_id, UTILITY_SYM_NS_ORDINARY, &ent)) {
                user_ty = (ccc_c89_type_t *)ent.user_ptr;
                if (user_ty) {
                    user_ty = ccc_c89_type_with_quals(ctx->arena, user_ty, C89_QUAL_NONE);
                    if (user_ty) user_ty->typedef_id = t->sym_id;
                }
            }
            ctx->pos++;
            any = 1;
            continue;
        }
        break;
    }

    if (out_sc) *out_sc = sc;
    if (!any) {
        p_err(ctx, start, "expected declaration specifier");
        return ccc_c89_type_prim(ctx->arena, C89_TY_INT, quals);
    }

    if (user_ty) {
        if (c_void || c_char || c_short || c_int || c_long || c_float || c_double || c_signed || c_unsigned) {
            p_err(ctx, start, "invalid combination of type specifiers");
        }
        return (quals != C89_QUAL_NONE) ? ccc_c89_type_with_quals(ctx->arena, user_ty, quals) : user_ty;
    }

    if (c_signed > 1 || c_unsigned > 1 || (c_signed && c_unsigned) ||
        c_void > 1 || c_char > 1 || c_short > 1 || c_int > 1 || c_long > 1 ||
        c_float > 1 || c_double > 1) {
        p_err(ctx, start, "invalid C89 type specifier combination");
        return ccc_c89_type_prim(ctx->arena, C89_TY_INT, quals);
    }

    if (c_void) {
        if (c_char || c_short || c_int || c_long || c_float || c_double || c_signed || c_unsigned) {
            p_err(ctx, start, "invalid combination with 'void'");
        }
        return ccc_c89_type_prim(ctx->arena, C89_TY_VOID, quals);
    }
    if (c_float) {
        if (c_char || c_short || c_int || c_long || c_double || c_signed || c_unsigned) {
            p_err(ctx, start, "invalid combination with 'float'");
        }
        return ccc_c89_type_prim(ctx->arena, C89_TY_FLOAT, quals);
    }
    if (c_double) {
        if (c_char || c_short || c_int || c_signed || c_unsigned) {
            p_err(ctx, start, "invalid combination with 'double'");
        }
        return ccc_c89_type_prim(ctx->arena, c_long ? C89_TY_LDOUBLE : C89_TY_DOUBLE, quals);
    }
    if (c_char) {
        if (c_short || c_int || c_long) {
            p_err(ctx, start, "invalid combination with 'char'");
        }
        if (c_unsigned) return ccc_c89_type_prim(ctx->arena, C89_TY_UCHAR, quals);
        if (c_signed) return ccc_c89_type_prim(ctx->arena, C89_TY_SCHAR, quals);
        return ccc_c89_type_prim(ctx->arena, C89_TY_CHAR, quals);
    }
    if (c_short) {
        if (c_long) p_err(ctx, start, "invalid 'short long' specifier");
        return ccc_c89_type_prim(ctx->arena, c_unsigned ? C89_TY_USHORT : C89_TY_SHORT, quals);
    }
    if (c_long) {
        return ccc_c89_type_prim(ctx->arena, c_unsigned ? C89_TY_ULONG : C89_TY_LONG, quals);
    }
    return ccc_c89_type_prim(ctx->arena, c_unsigned ? C89_TY_UINT : C89_TY_INT, quals);
}

/*
 * Declarator suffix builder (recursive inside-out for spiral C89 declarators
 * such as `int (*(*fp[4])(int, const char *))(void)`).
 */
typedef struct c89_decl_op_s {
    int                   kind; /* 0 = ptr, 1 = array, 2 = func */
    utility_u32_t         quals;
    size_t                arr_len;
    int                   arr_has_len;
    ccc_c89_param_t      *params;
    size_t                param_count;
    int                   is_variadic;
    int                   is_knr;
    struct c89_decl_op_s *next;
} c89_decl_op_t;

static void p_parse_param_list(
    ccc_c89_ctx_t *ctx,
    ccc_c89_param_t **out_params,
    size_t *out_count,
    int *out_variadic,
    int *out_knr
) {
    ccc_c89_param_t *head = NULL;
    ccc_c89_param_t *tail = NULL;
    size_t count = 0U;
    int variadic = 0;
    int knr = 0;

    if (p_is_punct(ctx, ")")) {
        /* Empty () is K&R unprototyped in C89 */
        knr = 1;
    } else if (p_cur(ctx)->kind == C89_KW_VOID &&
               p_peek(ctx, 1U)->kind == C89_TOK_PUNCT &&
               utility_slice_eq_cstr(p_peek(ctx, 1U)->text, ")")) {
        ctx->pos++;
    } else if (p_cur(ctx)->kind == C89_TOK_IDENT && !ccc_c89_is_typedef_name(ctx, p_cur(ctx)->sym_id)) {
        /* Old-style K&R identifier parameter list: foo(a, b) */
        knr = 1;
        while (!p_at_eof(ctx) && p_cur(ctx)->kind == C89_TOK_IDENT) {
            void *pmem = NULL;
            if (utility_arena_calloc(ctx->arena, 1U, sizeof(ccc_c89_param_t), &pmem) == UTILITY_SUCCESS) {
                ccc_c89_param_t *pm = (ccc_c89_param_t *)pmem;
                pm->name_id = p_cur(ctx)->sym_id;
                pm->type = ccc_c89_type_prim(ctx->arena, C89_TY_INT, C89_QUAL_NONE);
                if (!head) head = pm; else tail->next = pm;
                tail = pm;
                count++;
            }
            ctx->pos++;
            if (!p_match_punct(ctx, ",")) break;
        }
    } else {
        for (;;) {
            ccc_c89_sc_t psc = C89_SC_NONE;
            ccc_c89_type_t *pbase;
            ccc_c89_type_t *pty;
            utility_sym_id_t pname = UTILITY_SYM_INVALID;
            void *pmem = NULL;

            if (p_match_punct(ctx, "...")) {
                variadic = 1;
                break;
            }
            pbase = p_parse_decl_specs(ctx, &psc);
            pty = p_parse_declarator(ctx, pbase, 1, 1, &pname, NULL, NULL);
            /* Parameter array/function adjustment */
            if (pty && (pty->kind == C89_TY_ARRAY || pty->kind == C89_TY_FUNC)) {
                pty = ccc_c89_type_decay(ctx->arena, pty);
            }
            if (utility_arena_calloc(ctx->arena, 1U, sizeof(ccc_c89_param_t), &pmem) == UTILITY_SUCCESS) {
                ccc_c89_param_t *pm = (ccc_c89_param_t *)pmem;
                pm->name_id = pname;
                pm->type = pty;
                if (!head) head = pm; else tail->next = pm;
                tail = pm;
                count++;
            }
            if (!p_match_punct(ctx, ",")) break;
        }
    }
    (void)p_expect_punct(ctx, ")");
    *out_params = head;
    *out_count = count;
    *out_variadic = variadic;
    *out_knr = knr;
}

static c89_decl_op_t *p_new_decl_op(ccc_c89_ctx_t *ctx, int kind) {
    void *mem = NULL;
    c89_decl_op_t *op;
    if (utility_arena_calloc(ctx->arena, 1U, sizeof(c89_decl_op_t), &mem) != UTILITY_SUCCESS) {
        return NULL;
    }
    op = (c89_decl_op_t *)mem;
    op->kind = kind;
    return op;
}

static ccc_c89_type_t *p_apply_ops(
    ccc_c89_ctx_t *ctx,
    ccc_c89_type_t *base,
    c89_decl_op_t *ops
) {
    ccc_c89_type_t *t = base;
    while (ops) {
        if (ops->kind == 0) {
            t = ccc_c89_type_ptr(ctx->arena, t, ops->quals);
        } else if (ops->kind == 1) {
            t = ccc_c89_type_array(ctx->arena, t, ops->arr_len, ops->arr_has_len);
        } else {
            t = ccc_c89_type_func(ctx->arena, t, ops->params, ops->param_count,
                                  ops->is_variadic, ops->is_knr);
        }
        ops = ops->next;
    }
    return t;
}

static ccc_c89_type_t *p_parse_declarator(
    ccc_c89_ctx_t *ctx,
    ccc_c89_type_t *base,
    int allow_abstract,
    int allow_ident,
    utility_sym_id_t *out_name,
    utility_u32_t *out_line,
    utility_u32_t *out_col
) {
    c89_decl_op_t *ptr_ops = NULL;
    ccc_c89_type_t *inner_placeholder = NULL;
    ccc_c89_type_t *inner_result = NULL;
    int has_grouped = 0;
    size_t saved_pos = 0U;
    c89_decl_op_t *post_head = NULL;
    c89_decl_op_t *post_tail = NULL;

    /* 1. Leading pointers: * [const|volatile]* */
    while (p_match_punct(ctx, "*")) {
        c89_decl_op_t *op = p_new_decl_op(ctx, 0);
        utility_u32_t pq = C89_QUAL_NONE;
        while (p_cur(ctx)->kind == C89_KW_CONST || p_cur(ctx)->kind == C89_KW_VOLATILE) {
            if (p_cur(ctx)->kind == C89_KW_CONST) pq |= C89_QUAL_CONST;
            else pq |= C89_QUAL_VOLATILE;
            ctx->pos++;
        }
        if (op) {
            op->quals = pq;
            op->next = ptr_ops;
            ptr_ops = op;
        }
    }

    /* 2. Direct declarator core: identifier or grouped '(' declarator ')' */
    if (p_is_punct(ctx, "(")) {
        /* Distinguish grouped declarator `( *fp )` from abstract function params `(int, ...)` */
        int is_param_paren = 0;
        if (allow_abstract) {
            const ccc_c89_tok_t *n = p_peek(ctx, 1U);
            if ((n->kind == C89_TOK_PUNCT && utility_slice_eq_cstr(n->text, ")")) ||
                p_starts_type_spec(ctx, 1U)) {
                is_param_paren = 1;
            }
        }
        if (!is_param_paren) {
            int depth = 1;
            size_t scan = ctx->pos + 1U;
            has_grouped = 1;
            saved_pos = ctx->pos + 1U;
            while (scan < ctx->toks.count && depth > 0) {
                if (ctx->toks.items[scan].kind == C89_TOK_PUNCT) {
                    if (utility_slice_eq_cstr(ctx->toks.items[scan].text, "(")) depth++;
                    else if (utility_slice_eq_cstr(ctx->toks.items[scan].text, ")")) depth--;
                }
                scan++;
            }
            ctx->pos = scan;
        }
    } else if (allow_ident && p_cur(ctx)->kind == C89_TOK_IDENT) {
        if (out_name) *out_name = p_cur(ctx)->sym_id;
        if (out_line) *out_line = p_cur(ctx)->line;
        if (out_col) *out_col = p_cur(ctx)->col;
        ctx->pos++;
    } else if (!allow_abstract) {
        p_err(ctx, NULL, "expected declarator identifier");
    }

    /* 3. Postfix array `[...]` and function `(...)` suffixes (collected left-to-right, applied right-to-left) */
    while (!p_at_eof(ctx) && !ctx->had_error) {
        if (p_match_punct(ctx, "[")) {
            c89_decl_op_t *op = p_new_decl_op(ctx, 1);
            if (!p_is_punct(ctx, "]")) {
                ccc_c89_ast_t *ce = p_parse_cond_expr(ctx);
                utility_i64_t len = 0L;
                if (p_eval_ice(ctx, ce, &len)) {
                    if (len <= 0L) {
                        p_err(ctx, NULL, "array size must be positive integer constant");
                        len = 1L;
                    }
                    if (op) {
                        op->arr_len = (size_t)len;
                        op->arr_has_len = 1;
                    }
                }
            }
            (void)p_expect_punct(ctx, "]");
            if (op) {
                /* Prepend so rightmost postfix wraps innermost base first */
                op->next = post_head;
                post_head = op;
                if (!post_tail) post_tail = op;
            }
        } else if (p_match_punct(ctx, "(")) {
            c89_decl_op_t *op = p_new_decl_op(ctx, 2);
            ccc_c89_param_t *params = NULL;
            size_t pcnt = 0U;
            int variadic = 0;
            int knr = 0;
            p_parse_param_list(ctx, &params, &pcnt, &variadic, &knr);
            if (op) {
                op->params = params;
                op->param_count = pcnt;
                op->is_variadic = variadic;
                op->is_knr = knr;
                op->next = post_head;
                post_head = op;
                if (!post_tail) post_tail = op;
            }
        } else {
            break;
        }
    }

    /* Apply leading pointers to base FIRST, then postfix suffixes */
    /* Reverse ptr_ops so rightmost '*' wraps base first */
    {
        c89_decl_op_t *rev_ptr = NULL;
        while (ptr_ops) {
            c89_decl_op_t *nx = ptr_ops->next;
            ptr_ops->next = rev_ptr;
            rev_ptr = ptr_ops;
            ptr_ops = nx;
        }
        inner_placeholder = p_apply_ops(ctx, base, rev_ptr);
    }
    inner_placeholder = p_apply_ops(ctx, inner_placeholder, post_head);

    if (has_grouped) {
        size_t after_pos = ctx->pos;
        ctx->pos = saved_pos;
        inner_result = p_parse_declarator(ctx, inner_placeholder, allow_abstract, allow_ident,
                                          out_name, out_line, out_col);
        (void)p_expect_punct(ctx, ")");
        ctx->pos = after_pos;
        return inner_result;
    }

    return inner_placeholder;
}

static ccc_c89_type_t *p_parse_type_name(ccc_c89_ctx_t *ctx) {
    ccc_c89_sc_t sc = C89_SC_NONE;
    ccc_c89_type_t *base = p_parse_decl_specs(ctx, &sc);
    if (sc != C89_SC_NONE) {
        p_err(ctx, NULL, "storage class not allowed in type-name");
    }
    return p_parse_declarator(ctx, base, 1, 0, NULL, NULL, NULL);
}

static ccc_c89_ast_t *p_parse_initializer(ccc_c89_ctx_t *ctx) {
    if (p_is_punct(ctx, "{")) {
        const ccc_c89_tok_t *t = p_cur(ctx);
        ccc_c89_ast_t *n = p_new_ast(ctx, C89_AST_INIT_LIST, t);
        ccc_c89_ast_t *head = NULL;
        ccc_c89_ast_t *tail = NULL;
        ctx->pos++;
        while (!p_at_eof(ctx) && !p_is_punct(ctx, "}") && !ctx->had_error) {
            ccc_c89_ast_t *item = p_parse_initializer(ctx);
            if (item) {
                if (!head) head = item; else tail->next = item;
                tail = item;
            }
            if (!p_match_punct(ctx, ",")) break;
        }
        (void)p_expect_punct(ctx, "}");
        if (n) n->a = head;
        return n;
    }
    return p_parse_assign_expr(ctx);
}

static ccc_c89_ast_t *p_parse_declaration(ccc_c89_ctx_t *ctx, int is_file_scope) {
    const ccc_c89_tok_t *start = p_cur(ctx);
    ccc_c89_sc_t sc = C89_SC_NONE;
    ccc_c89_type_t *base = p_parse_decl_specs(ctx, &sc);
    ccc_c89_ast_t *head = NULL;
    ccc_c89_ast_t *tail = NULL;

    if (p_match_punct(ctx, ";")) {
        ccc_c89_ast_t *d = p_new_ast(ctx, C89_AST_DECL, start);
        if (d) {
            d->type = base;
            d->sc = sc;
        }
        return d;
    }

    for (;;) {
        utility_sym_id_t name_id = UTILITY_SYM_INVALID;
        utility_u32_t dline = start->line;
        utility_u32_t dcol = start->col;
        ccc_c89_type_t *ty = p_parse_declarator(ctx, base, 0, 1, &name_id, &dline, &dcol);
        ccc_c89_ast_t *init = NULL;
        ccc_c89_ast_t *node;
        utility_sym_entry_t ent;

        /* Check for K&R parameter declarations before function body `{` */
        if (is_file_scope && !head && ty && ty->kind == C89_TY_FUNC &&
            (p_is_punct(ctx, "{") || (ty->is_knr && p_starts_decl(ctx)))) {
            /* Function definition! */
            ccc_c89_param_t *pm;
            size_t li;

            if (ty->is_knr && !p_is_punct(ctx, "{")) {
                /* Parse K&R parameter type declarations */
                while (!p_at_eof(ctx) && !p_is_punct(ctx, "{") && !ctx->had_error) {
                    ccc_c89_sc_t ksc = C89_SC_NONE;
                    ccc_c89_type_t *kbase = p_parse_decl_specs(ctx, &ksc);
                    for (;;) {
                        utility_sym_id_t kn = UTILITY_SYM_INVALID;
                        ccc_c89_type_t *kty = p_parse_declarator(ctx, kbase, 0, 1, &kn, NULL, NULL);
                        for (pm = ty->params; pm != NULL; pm = pm->next) {
                            if (pm->name_id == kn) pm->type = kty;
                        }
                        if (!p_match_punct(ctx, ",")) break;
                    }
                    (void)p_expect_punct(ctx, ";");
                }
            }

            /* Register function in file scope */
            if (name_id != UTILITY_SYM_INVALID) {
                memset(&ent, 0, sizeof(ent));
                ent.sym_id = name_id;
                ent.ns = UTILITY_SYM_NS_ORDINARY;
                ent.kind = C89_SYM_FUNC;
                ent.line = dline;
                ent.col = dcol;
                ent.user_ptr = ty;
                (void)utility_symtab_define(&ctx->symtab, &ent);
            }

            node = p_new_ast(ctx, C89_AST_FUNC_DEF, start);
            if (node) {
                node->name_id = name_id;
                node->type = ty;
                node->sc = sc;
            }

            /* Enter function scope, bind parameters, parse body, verify labels */
            (void)utility_symtab_push_scope(&ctx->symtab);
            ctx->label_count = 0U;
            ctx->cur_func_ret = ty->base;
            for (pm = ty->params; pm != NULL; pm = pm->next) {
                if (pm->name_id != UTILITY_SYM_INVALID) {
                    memset(&ent, 0, sizeof(ent));
                    ent.sym_id = pm->name_id;
                    ent.ns = UTILITY_SYM_NS_ORDINARY;
                    ent.kind = C89_SYM_VAR;
                    ent.line = dline;
                    ent.col = dcol;
                    ent.user_ptr = pm->type;
                    (void)utility_symtab_define(&ctx->symtab, &ent);
                }
            }
            if (node) node->a = p_parse_compound_stmt(ctx, 0);
            for (li = 0U; li < ctx->label_count; li++) {
                if (ctx->labels[li].referenced && !ctx->labels[li].defined) {
                    ccc_c89_tok_t lt;
                    memset(&lt, 0, sizeof(lt));
                    lt.line = ctx->labels[li].line;
                    lt.col = ctx->labels[li].col;
                    p_err(ctx, &lt, "undefined goto label");
                }
            }
            ctx->cur_func_ret = NULL;
            (void)utility_symtab_pop_scope(&ctx->symtab);
            return node;
        }

        if (p_match_punct(ctx, "=")) {
            init = p_parse_initializer(ctx);
            /* Complete `char s[] = "abc";` or `int a[] = {1,2};` array length */
            if (ty && ty->kind == C89_TY_ARRAY && !ty->is_complete && init) {
                size_t len = 1U;
                if (init->kind == C89_AST_STR_LIT) {
                    len = init->op.len + 1U;
                } else if (init->kind == C89_AST_INIT_LIST) {
                    ccc_c89_ast_t *it = init->a;
                    len = 0U;
                    while (it) { len++; it = it->next; }
                    if (len == 0U) len = 1U;
                }
                ty->array_len = len;
                ty->is_complete = 1;
                ty->size = ty->base ? (ty->base->size * len) : 0U;
            }
        }

        /* Validate object completeness (non-typedef, non-extern, non-func) */
        if (sc != C89_SC_TYPEDEF && sc != C89_SC_EXTERN &&
            ty && ty->kind != C89_TY_FUNC && !ty->is_complete && !ctx->header_tolerant) {
            p_err(ctx, start, "object declared with incomplete type");
        }

        /* Register in current lexical scope */
        if (name_id != UTILITY_SYM_INVALID) {
            utility_sym_entry_t existing;
            memset(&ent, 0, sizeof(ent));
            ent.sym_id = name_id;
            ent.ns = UTILITY_SYM_NS_ORDINARY;
            ent.kind = (sc == C89_SC_TYPEDEF) ? C89_SYM_TYPEDEF :
                       ((ty && ty->kind == C89_TY_FUNC) ? C89_SYM_FUNC : C89_SYM_VAR);
            ent.line = dline;
            ent.col = dcol;
            ent.user_ptr = ty;
            if (!utility_symtab_lookup_current(&ctx->symtab, name_id, UTILITY_SYM_NS_ORDINARY, &existing)) {
                (void)utility_symtab_define(&ctx->symtab, &ent);
            }
        }

        node = p_new_ast(ctx, C89_AST_DECL, start);
        if (node) {
            node->name_id = name_id;
            node->type = ty;
            node->sc = sc;
            node->a = init;
            if (!head) head = node; else tail->next = node;
            tail = node;
        }
        if (!p_match_punct(ctx, ",")) break;
    }

    (void)p_expect_punct(ctx, ";");
    return head;
}

/* ============================================================================
 * Statements (Strict C89 Block Rule, Switch Duplicate Case, Goto Labels)
 * ============================================================================ */

static ccc_c89_label_rec_t *p_find_or_add_label(
    ccc_c89_ctx_t *ctx,
    utility_sym_id_t lid,
    utility_u32_t line,
    utility_u32_t col
) {
    size_t i;
    for (i = 0U; i < ctx->label_count; i++) {
        if (ctx->labels[i].label_id == lid) return &ctx->labels[i];
    }
    if (ctx->label_count >= 128U) return NULL;
    ctx->labels[ctx->label_count].label_id = lid;
    ctx->labels[ctx->label_count].line = line;
    ctx->labels[ctx->label_count].col = col;
    ctx->labels[ctx->label_count].defined = 0;
    ctx->labels[ctx->label_count].referenced = 0;
    return &ctx->labels[ctx->label_count++];
}

static ccc_c89_ast_t *p_parse_compound_stmt(ccc_c89_ctx_t *ctx, int push_scope) {
    const ccc_c89_tok_t *start = p_cur(ctx);
    ccc_c89_ast_t *blk = p_new_ast(ctx, C89_AST_BLOCK, start);
    ccc_c89_ast_t *head = NULL;
    ccc_c89_ast_t *tail = NULL;
    int saw_stmt = 0;

    if (!p_expect_punct(ctx, "{")) return blk;
    if (push_scope) (void)utility_symtab_push_scope(&ctx->symtab);

    while (!p_at_eof(ctx) && !p_is_punct(ctx, "}") && !ctx->had_error) {
        ccc_c89_ast_t *item = NULL;
        if (p_starts_decl(ctx)) {
            if (saw_stmt) {
                /* Strict ANSI C89 block rule: declarations MUST precede statements */
                p_err(ctx, p_cur(ctx), "ISO C89 forbids mixed declarations and code");
            }
            item = p_parse_declaration(ctx, 0);
        } else {
            saw_stmt = 1;
            item = p_parse_stmt(ctx);
        }
        while (item) {
            ccc_c89_ast_t *nx = item->next;
            item->next = NULL;
            if (!head) head = item; else tail->next = item;
            tail = item;
            item = nx;
        }
    }

    (void)p_expect_punct(ctx, "}");
    if (push_scope) (void)utility_symtab_pop_scope(&ctx->symtab);
    if (blk) blk->a = head;
    return blk;
}

static ccc_c89_ast_t *p_parse_stmt(ccc_c89_ctx_t *ctx) {
    const ccc_c89_tok_t *t = p_cur(ctx);
    ccc_c89_ast_t *n;

    if (p_is_punct(ctx, "{")) {
        return p_parse_compound_stmt(ctx, 1);
    }
    if (p_match_punct(ctx, ";")) {
        return p_new_ast(ctx, C89_AST_EMPTY_STMT, t);
    }
    if (p_match_kw(ctx, C89_KW_IF)) {
        n = p_new_ast(ctx, C89_AST_IF, t);
        (void)p_expect_punct(ctx, "(");
        if (n) n->a = p_parse_expr(ctx);
        (void)p_expect_punct(ctx, ")");
        if (n) n->b = p_parse_stmt(ctx);
        if (p_match_kw(ctx, C89_KW_ELSE)) {
            if (n) n->c = p_parse_stmt(ctx);
        }
        return n;
    }
    if (p_match_kw(ctx, C89_KW_WHILE)) {
        n = p_new_ast(ctx, C89_AST_WHILE, t);
        (void)p_expect_punct(ctx, "(");
        if (n) n->a = p_parse_expr(ctx);
        (void)p_expect_punct(ctx, ")");
        ctx->loop_depth++;
        if (n) n->b = p_parse_stmt(ctx);
        ctx->loop_depth--;
        return n;
    }
    if (p_match_kw(ctx, C89_KW_DO)) {
        n = p_new_ast(ctx, C89_AST_DO_WHILE, t);
        ctx->loop_depth++;
        if (n) n->a = p_parse_stmt(ctx);
        ctx->loop_depth--;
        if (!p_match_kw(ctx, C89_KW_WHILE)) p_err(ctx, NULL, "expected 'while' after do-statement");
        (void)p_expect_punct(ctx, "(");
        if (n) n->b = p_parse_expr(ctx);
        (void)p_expect_punct(ctx, ")");
        (void)p_expect_punct(ctx, ";");
        return n;
    }
    if (p_match_kw(ctx, C89_KW_FOR)) {
        n = p_new_ast(ctx, C89_AST_FOR, t);
        (void)p_expect_punct(ctx, "(");
        if (!p_is_punct(ctx, ";") && n) n->a = p_parse_expr(ctx);
        (void)p_expect_punct(ctx, ";");
        if (!p_is_punct(ctx, ";") && n) n->b = p_parse_expr(ctx);
        (void)p_expect_punct(ctx, ";");
        if (!p_is_punct(ctx, ")") && n) n->c = p_parse_expr(ctx);
        (void)p_expect_punct(ctx, ")");
        ctx->loop_depth++;
        if (n) n->d = p_parse_stmt(ctx);
        ctx->loop_depth--;
        return n;
    }
    if (p_match_kw(ctx, C89_KW_SWITCH)) {
        ccc_c89_switch_ctx_t *sw = NULL;
        n = p_new_ast(ctx, C89_AST_SWITCH, t);
        (void)p_expect_punct(ctx, "(");
        if (n) n->a = p_parse_expr(ctx);
        (void)p_expect_punct(ctx, ")");
        if (ctx->switch_depth < 32) {
            sw = &ctx->switch_stack[ctx->switch_depth];
            memset(sw, 0, sizeof(*sw));
        }
        ctx->switch_depth++;
        if (n) n->b = p_parse_stmt(ctx);
        ctx->switch_depth--;
        if (sw && sw->values) {
            free(sw->values);
            sw->values = NULL;
        }
        return n;
    }
    if (p_match_kw(ctx, C89_KW_CASE)) {
        ccc_c89_ast_t *ce = p_parse_cond_expr(ctx);
        utility_i64_t val = 0L;
        int ok_ice = p_eval_ice(ctx, ce, &val);
        (void)p_expect_punct(ctx, ":");
        if (ctx->switch_depth <= 0) {
            p_err(ctx, t, "'case' label not within a switch statement");
        } else if (ok_ice && ctx->switch_depth <= 32) {
            ccc_c89_switch_ctx_t *sw = &ctx->switch_stack[ctx->switch_depth - 1];
            size_t i;
            for (i = 0U; i < sw->count; i++) {
                if (sw->values[i] == val) {
                    p_err(ctx, t, "duplicate case value in switch");
                    break;
                }
            }
            if (sw->count >= sw->cap) {
                size_t nc = (sw->cap == 0U) ? 16U : (sw->cap * 2U);
                utility_i64_t *nv = (utility_i64_t *)realloc(sw->values, nc * sizeof(utility_i64_t));
                if (nv) { sw->values = nv; sw->cap = nc; }
            }
            if (sw->count < sw->cap) sw->values[sw->count++] = val;
        }
        n = p_new_ast(ctx, C89_AST_CASE, t);
        if (n) { n->a = ce; n->ice_i64 = val; n->b = p_parse_stmt(ctx); }
        return n;
    }
    if (p_match_kw(ctx, C89_KW_DEFAULT)) {
        (void)p_expect_punct(ctx, ":");
        if (ctx->switch_depth <= 0) {
            p_err(ctx, t, "'default' label not within a switch statement");
        } else if (ctx->switch_depth <= 32) {
            ccc_c89_switch_ctx_t *sw = &ctx->switch_stack[ctx->switch_depth - 1];
            if (sw->has_default) p_err(ctx, t, "duplicate 'default' label in switch");
            sw->has_default = 1;
        }
        n = p_new_ast(ctx, C89_AST_DEFAULT, t);
        if (n) n->a = p_parse_stmt(ctx);
        return n;
    }
    if (p_match_kw(ctx, C89_KW_BREAK)) {
        if (ctx->loop_depth <= 0 && ctx->switch_depth <= 0) {
            p_err(ctx, t, "'break' statement not within loop or switch");
        }
        (void)p_expect_punct(ctx, ";");
        return p_new_ast(ctx, C89_AST_BREAK, t);
    }
    if (p_match_kw(ctx, C89_KW_CONTINUE)) {
        if (ctx->loop_depth <= 0) {
            p_err(ctx, t, "'continue' statement not within a loop");
        }
        (void)p_expect_punct(ctx, ";");
        return p_new_ast(ctx, C89_AST_CONTINUE, t);
    }
    if (p_match_kw(ctx, C89_KW_RETURN)) {
        n = p_new_ast(ctx, C89_AST_RETURN, t);
        if (!p_is_punct(ctx, ";")) {
            if (n) n->a = p_parse_expr(ctx);
        }
        (void)p_expect_punct(ctx, ";");
        return n;
    }
    if (p_match_kw(ctx, C89_KW_GOTO)) {
        const ccc_c89_tok_t *lt = p_cur(ctx);
        ccc_c89_label_rec_t *lr;
        if (lt->kind != C89_TOK_IDENT) {
            p_err(ctx, lt, "expected label identifier after 'goto'");
        } else {
            lr = p_find_or_add_label(ctx, lt->sym_id, lt->line, lt->col);
            if (lr) lr->referenced = 1;
            ctx->pos++;
        }
        (void)p_expect_punct(ctx, ";");
        n = p_new_ast(ctx, C89_AST_GOTO, t);
        if (n && lt->kind == C89_TOK_IDENT) n->name_id = lt->sym_id;
        return n;
    }
    /* Labeled statement `ident:` */
    if (t->kind == C89_TOK_IDENT &&
        p_peek(ctx, 1U)->kind == C89_TOK_PUNCT &&
        utility_slice_eq_cstr(p_peek(ctx, 1U)->text, ":")) {
        ccc_c89_label_rec_t *lr = p_find_or_add_label(ctx, t->sym_id, t->line, t->col);
        if (lr) {
            if (lr->defined) p_err(ctx, t, "duplicate label definition");
            lr->defined = 1;
        }
        ctx->pos += 2U;
        n = p_new_ast(ctx, C89_AST_LABEL, t);
        if (n) { n->name_id = t->sym_id; n->a = p_parse_stmt(ctx); }
        return n;
    }

    n = p_new_ast(ctx, C89_AST_EXPR_STMT, t);
    if (n) n->a = p_parse_expr(ctx);
    (void)p_expect_punct(ctx, ";");
    return n;
}

/* ============================================================================
 * Public Frontend API
 * ============================================================================ */

utility_error_t ccc_c89_init(
    ccc_c89_ctx_t *ctx,
    utility_arena_t *arena,
    utility_intern_t *intern,
    utility_diag_bag_t *diag
) {
    utility_error_t rc;
    if (!ctx || !arena || !intern) return UTILITY_ERROR_NULL_POINTER;
    memset(ctx, 0, sizeof(*ctx));
    ctx->arena = arena;
    ctx->intern = intern;
    ctx->diag = diag;
    rc = utility_symtab_init(&ctx->symtab, arena, 128U, 16384U);
    if (rc != UTILITY_SUCCESS) return rc;
    rc = ccc_c89_kw_init(&ctx->kw, intern);
    if (rc != UTILITY_SUCCESS) return rc;
    ccc_c89_tokvec_init(&ctx->toks);
    return UTILITY_SUCCESS;
}

void ccc_c89_destroy(ccc_c89_ctx_t *ctx) {
    if (!ctx) return;
    ccc_c89_tokvec_destroy(&ctx->toks);
}

utility_error_t ccc_c89_parse_pp_stream(
    ccc_c89_ctx_t *ctx,
    const ccc_pp_tok_t *pp_toks,
    size_t pp_count,
    ccc_c89_tu_t *out_tu
) {
    utility_error_t rc;
    ccc_c89_ast_t *tu_node;
    ccc_c89_ast_t *head = NULL;
    ccc_c89_ast_t *tail = NULL;
    size_t decls = 0U;
    size_t funcs = 0U;

    if (!ctx || !pp_toks) return UTILITY_ERROR_NULL_POINTER;
    ccc_c89_tokvec_destroy(&ctx->toks);
    ccc_c89_tokvec_init(&ctx->toks);
    ctx->pos = 0U;
    ctx->had_error = 0;

    rc = ccc_c89_convert_pp_tokens(
        ctx->arena, ctx->intern, ctx->diag, &ctx->kw, pp_toks, pp_count, &ctx->toks
    );
    if (rc != UTILITY_SUCCESS) return rc;

    tu_node = p_new_ast(ctx, C89_AST_TU, p_cur(ctx));
    while (!p_at_eof(ctx) && !ctx->had_error) {
        ccc_c89_ast_t *d;
        if (p_match_punct(ctx, ";")) continue;
        d = p_parse_declaration(ctx, 1);
        while (d) {
            ccc_c89_ast_t *nx = d->next;
            d->next = NULL;
            if (d->kind == C89_AST_FUNC_DEF) funcs++;
            else decls++;
            if (!head) head = d; else tail->next = d;
            tail = d;
            d = nx;
        }
    }
    if (tu_node) tu_node->a = head;
    if (out_tu) {
        out_tu->root = tu_node;
        out_tu->decl_count = decls;
        out_tu->func_count = funcs;
    }
    return ctx->had_error ? UTILITY_ERROR_INVALID_INPUT : UTILITY_SUCCESS;
}

utility_error_t ccc_c89_harvest_decls(
    ccc_c89_ctx_t *ctx,
    const ccc_pp_tok_t *pp_toks,
    size_t pp_count
) {
    utility_error_t rc;
    int prev = ctx->header_tolerant;
    ctx->header_tolerant = 1;
    rc = ccc_c89_parse_pp_stream(ctx, pp_toks, pp_count, NULL);
    ctx->header_tolerant = prev;
    return rc;
}

utility_error_t ccc_c89_parse_single_decl_from_pp(
    ccc_c89_ctx_t *ctx,
    const ccc_pp_tok_t *pp_toks,
    size_t pp_count,
    utility_sym_id_t *out_name_id,
    ccc_c89_type_t **out_type
) {
    utility_error_t rc;
    ccc_c89_sc_t sc = C89_SC_NONE;
    ccc_c89_type_t *base;
    ccc_c89_type_t *full;
    utility_sym_id_t nid = UTILITY_SYM_INVALID;

    if (!ctx || !pp_toks || !out_type) return UTILITY_ERROR_NULL_POINTER;
    ccc_c89_tokvec_destroy(&ctx->toks);
    ccc_c89_tokvec_init(&ctx->toks);
    ctx->pos = 0U;
    ctx->had_error = 0;

    rc = ccc_c89_convert_pp_tokens(
        ctx->arena, ctx->intern, ctx->diag, &ctx->kw, pp_toks, pp_count, &ctx->toks
    );
    if (rc != UTILITY_SUCCESS) return rc;

    base = p_parse_decl_specs(ctx, &sc);
    full = p_parse_declarator(ctx, base, 1, 1, &nid, NULL, NULL);
    if (ctx->had_error || !full) return UTILITY_ERROR_INVALID_INPUT;
    if (out_name_id) *out_name_id = nid;
    *out_type = full;
    return UTILITY_SUCCESS;
}

const ccc_c89_type_t *ccc_c89_lookup_type_by_name(const ccc_c89_ctx_t *ctx, const char *name) {
    utility_sym_id_t id = UTILITY_SYM_INVALID;
    utility_sym_entry_t ent;
    if (!ctx || !name) return NULL;
    if (!utility_intern_find_cstr(ctx->intern, name, &id)) return NULL;
    if (!utility_symtab_lookup(&ctx->symtab, id, UTILITY_SYM_NS_ORDINARY, &ent)) return NULL;
    return (const ccc_c89_type_t *)ent.user_ptr;
}

const ccc_c89_type_t *ccc_c89_lookup_tag_by_name(const ccc_c89_ctx_t *ctx, const char *tag_name) {
    utility_sym_id_t id = UTILITY_SYM_INVALID;
    utility_sym_entry_t ent;
    if (!ctx || !tag_name) return NULL;
    if (!utility_intern_find_cstr(ctx->intern, tag_name, &id)) return NULL;
    if (!utility_symtab_lookup(&ctx->symtab, id, UTILITY_SYM_NS_TAG, &ent)) return NULL;
    return (const ccc_c89_type_t *)ent.user_ptr;
}

size_t ccc_c89_type_sizeof(const ccc_c89_type_t *t) {
    return (t && t->is_complete) ? t->size : 0U;
}

size_t ccc_c89_type_alignof(const ccc_c89_type_t *t) {
    return t ? t->align : 0U;
}

void ccc_c89_dump_ast(const ccc_c89_ctx_t *ctx, const ccc_c89_tu_t *tu, FILE *out) {
    const ccc_c89_ast_t *n;
    char tbuf[256];
    if (!ctx || !tu || !tu->root || !out) return;
    fprintf(out, "TranslationUnit (decls=%lu, funcs=%lu)\n",
            (unsigned long)tu->decl_count, (unsigned long)tu->func_count);
    for (n = tu->root->a; n != NULL; n = n->next) {
        const char *nm = (n->name_id != UTILITY_SYM_INVALID)
                         ? utility_intern_cstr_by_id(ctx->intern, n->name_id) : "<anon>";
        ccc_c89_type_format(ctx->intern, n->type, tbuf, sizeof(tbuf));
        fprintf(out, "  %s %s : %s (sizeof=%lu, align=%lu)\n",
                (n->kind == C89_AST_FUNC_DEF) ? "FuncDef" : "Decl",
                nm ? nm : "<anon>", tbuf,
                (unsigned long)ccc_c89_type_sizeof(n->type),
                (unsigned long)ccc_c89_type_alignof(n->type));
    }
}

int ccc_c89_cmd_main(int argc, char **argv) {
    ccc_pp_cfg_t ppcfg = ccc_pp_cfg_default();
    ccc_pp_ctx_t pp;
    ccc_c89_ctx_t c89;
    ccc_c89_tu_t tu;
    const char *input_path = NULL;
    const char *inc_list[CCC_PP_MAX_INC_DIRS];
    size_t inc_n = 0U;
    const char *def_list[64];
    size_t def_n = 0U;
    int dump_ast = 0;
    int dump_types = 0;
    int i;
    utility_error_t rc;

    for (i = 0; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            fprintf(stdout, "Usage: ccc_c [-fsyntax-only] [--dump-ast] [--dump-types] [-I<dir>] [-D<name>[=val]] <file.c>\n");
            return 0;
        } else if (strcmp(a, "-fsyntax-only") == 0) {
            /* Default mode */
        } else if (strcmp(a, "--dump-ast") == 0) {
            dump_ast = 1;
        } else if (strcmp(a, "--dump-types") == 0) {
            dump_types = 1;
        } else if (strncmp(a, "-I", 2U) == 0) {
            const char *d = (a[2] != '\0') ? (a + 2) : ((i + 1 < argc) ? argv[++i] : NULL);
            if (!d || inc_n >= CCC_PP_MAX_INC_DIRS) return 1;
            inc_list[inc_n++] = d;
        } else if (strncmp(a, "-D", 2U) == 0) {
            const char *d = (a[2] != '\0') ? (a + 2) : ((i + 1 < argc) ? argv[++i] : NULL);
            if (!d || def_n >= 64U) return 1;
            def_list[def_n++] = d;
        } else if (a[0] != '-') {
            input_path = a;
        } else {
            fprintf(stderr, "ccc_c: unknown option '%s'\n", a);
            return 1;
        }
    }

    if (!input_path) {
        fprintf(stderr, "ccc_c: missing input file\n");
        return 1;
    }

    if (ccc_pp_init(&pp, &ppcfg) != UTILITY_SUCCESS) return 1;
    (void)ccc_pp_define(&pp, "__CCC__", "1");
    for (i = 0; i < (int)inc_n; i++) (void)ccc_pp_add_include_dir(&pp, inc_list[i]);
    for (i = 0; i < (int)def_n; i++) {
        const char *eq = strchr(def_list[i], '=');
        if (eq) {
            char nb[128];
            size_t nl = (size_t)(eq - def_list[i]);
            if (nl < sizeof(nb)) {
                memcpy(nb, def_list[i], nl);
                nb[nl] = '\0';
                (void)ccc_pp_define(&pp, nb, eq + 1);
            }
        } else {
            (void)ccc_pp_define(&pp, def_list[i], "1");
        }
    }

    rc = ccc_pp_run_file(&pp, input_path);
    if (rc == UTILITY_SUCCESS && !utility_diag_bag_has_errors(&pp.diag)) {
        rc = ccc_c89_init(&c89, &pp.arena, &pp.intern, &pp.diag);
        if (rc == UTILITY_SUCCESS) {
            rc = ccc_c89_parse_pp_stream(&c89, pp.output.items, pp.output.count, &tu);
            if (rc == UTILITY_SUCCESS && (dump_ast || dump_types)) {
                ccc_c89_dump_ast(&c89, &tu, stdout);
            }
            ccc_c89_destroy(&c89);
        }
    }

    if (rc != UTILITY_SUCCESS || utility_diag_bag_has_errors(&pp.diag)) {
        utility_u32_t di;
        for (di = 0U; di < pp.diag.count; di++) {
            char lbuf[512];
            if (utility_diag_bag_format_line(&pp.diag, di, lbuf, sizeof(lbuf), NULL) == UTILITY_SUCCESS) {
                fprintf(stderr, "%s\n", lbuf);
            }
        }
        ccc_pp_destroy(&pp);
        return 1;
    }

    ccc_pp_destroy(&pp);
    return 0;
}
