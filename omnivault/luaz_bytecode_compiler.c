/******************************************************************************
- Filename:    luaz_bytecode_compiler.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Clean-Room Lua Recursive-Descent + Pratt Bytecode Compiler for
               `luaz` -> Immutable Register Bytecode (`luaz_proto_t`).
               Supports local/global/upvalue closures, multi-assign/multi-ret,
               tables, numeric & generic for, if/elseif/else, while, repeat,
               break, varargs (...), method calls (:), and short-circuit logic.
               Pure ANSI C89, zero <ctype.h>, zero external libs, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "luaz_bytecode_compiler.h"
#include "luaz_source_lexer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LZ_MAX_PARSE_DEPTH 64U
#define LZ_MAX_BREAKS      64U
#define LZ_MAX_LHS         32U

typedef struct lz_local_s {
    char          name[64];
    utility_u32_t reg;
    utility_u32_t depth;
    int           captured;
} lz_local_t;

typedef struct lz_loop_s {
    struct lz_loop_s *prev;
    utility_u32_t     break_pcs[LZ_MAX_BREAKS];
    utility_u32_t     break_count;
    utility_u32_t     scope_depth;
} lz_loop_t;

typedef struct lz_func_state_s {
    struct lz_func_state_s *enclosing;
    luaz_proto_t           *proto;
    lz_local_t              locals[LUAZ_MAX_LOCALS];
    utility_u32_t           local_count;
    utility_u32_t           scope_depth;
    utility_u32_t           free_reg;
    lz_loop_t              *loop;
} lz_func_state_t;

typedef struct lz_parser_s {
    luaz_lexer_t     lex;
    luaz_tok_t       cur;
    luaz_tok_t       peek;
    int              has_peek;
    lz_func_state_t *fs;
    int              had_err;
    char             err_msg[256];
    utility_u32_t    depth;
} lz_parser_t;

typedef enum {
    LZ_LHS_LOCAL = 0,
    LZ_LHS_UPVAL,
    LZ_LHS_GLOBAL,
    LZ_LHS_INDEX
} lz_lhs_kind_t;

typedef struct lz_lhs_s {
    lz_lhs_kind_t kind;
    utility_u32_t reg;    /* local reg, upval idx, global kidx, or table reg */
    utility_u32_t key_reg;/* index key reg (for LZ_LHS_INDEX) */
} lz_lhs_t;

void luaz_proto_destroy(luaz_proto_t *p) {
    utility_u32_t i;
    if (!p) return;
    free(p->code);
    free(p->lines);
    if (p->consts) {
        for (i = 0U; i < p->const_len; i++) {
            if (p->consts[i].kind == LZ_CONST_STR) {
                free(p->consts[i].u.s.data);
            }
        }
        free(p->consts);
    }
    if (p->protos) {
        for (i = 0U; i < p->proto_len; i++) {
            luaz_proto_destroy(p->protos[i]);
        }
        free(p->protos);
    }
    free(p);
}

static void lp_error(lz_parser_t *P, const char *msg) {
    if (P->had_err) return;
    P->had_err = 1;
    sprintf(P->err_msg, "line %lu: %.200s", (unsigned long)P->cur.line, msg ? msg : "syntax error");
}

static void lp_advance(lz_parser_t *P) {
    luaz_tok_free(&P->cur);
    if (P->has_peek) {
        P->cur = P->peek;
        memset(&P->peek, 0, sizeof(P->peek));
        P->has_peek = 0;
    } else {
        luaz_lexer_next(&P->lex, &P->cur);
    }
    if (P->cur.kind == LZ_TK_ERROR) {
        lp_error(P, P->cur.str ? P->cur.str : "lexer error");
    }
}

static luaz_tok_kind_t lp_peek_kind(lz_parser_t *P) {
    if (!P->has_peek) {
        luaz_lexer_next(&P->lex, &P->peek);
        P->has_peek = 1;
    }
    return P->peek.kind;
}

static int lp_match(lz_parser_t *P, luaz_tok_kind_t k) {
    if (P->cur.kind == k) {
        lp_advance(P);
        return 1;
    }
    return 0;
}

static void lp_expect(lz_parser_t *P, luaz_tok_kind_t k, const char *msg) {
    if (!lp_match(P, k)) {
        lp_error(P, msg);
    }
}

static utility_u32_t lp_emit(lz_parser_t *P, utility_u32_t instr) {
    luaz_proto_t *pr = P->fs->proto;
    if (pr->code_len >= pr->code_cap) {
        utility_u32_t ncap = pr->code_cap ? (pr->code_cap * 2U) : 64U;
        utility_u32_t *nc = (utility_u32_t *)realloc(pr->code, (size_t)ncap * sizeof(utility_u32_t));
        utility_u32_t *nl = (utility_u32_t *)realloc(pr->lines, (size_t)ncap * sizeof(utility_u32_t));
        if (!nc || !nl) {
            if (nc) pr->code = nc;
            if (nl) pr->lines = nl;
            lp_error(P, "out of memory emitting bytecode");
            return 0U;
        }
        pr->code = nc;
        pr->lines = nl;
        pr->code_cap = ncap;
    }
    pr->code[pr->code_len] = instr;
    pr->lines[pr->code_len] = P->cur.line;
    return pr->code_len++;
}

static void lp_patch_jmp(lz_parser_t *P, utility_u32_t jmp_pc, utility_u32_t target_pc) {
    luaz_proto_t *pr = P->fs->proto;
    int offset;
    luaz_op_t op;
    utility_u32_t a;
    if (jmp_pc >= pr->code_len) return;
    offset = (int)target_pc - (int)(jmp_pc + 1U);
    op = LZ_GET_OP(pr->code[jmp_pc]);
    a = LZ_GET_A(pr->code[jmp_pc]);
    pr->code[jmp_pc] = LZ_ENC_ASBX(op, a, offset);
}

static utility_u32_t lp_add_const(lz_parser_t *P, const luaz_const_t *c) {
    luaz_proto_t *pr = P->fs->proto;
    utility_u32_t i;
    for (i = 0U; i < pr->const_len; i++) {
        if (pr->consts[i].kind == c->kind) {
            if (c->kind == LZ_CONST_INT && pr->consts[i].u.i == c->u.i) return i;
            if (c->kind == LZ_CONST_FLOAT && pr->consts[i].u.f == c->u.f) return i;
            if (c->kind == LZ_CONST_STR && pr->consts[i].u.s.len == c->u.s.len &&
                (c->u.s.len == 0U || memcmp(pr->consts[i].u.s.data, c->u.s.data, c->u.s.len) == 0)) {
                return i;
            }
        }
    }
    if (pr->const_len >= pr->const_cap) {
        utility_u32_t ncap = pr->const_cap ? (pr->const_cap * 2U) : 16U;
        luaz_const_t *nc = (luaz_const_t *)realloc(pr->consts, (size_t)ncap * sizeof(luaz_const_t));
        if (!nc) {
            lp_error(P, "out of memory adding constant");
            return 0U;
        }
        pr->consts = nc;
        pr->const_cap = ncap;
    }
    pr->consts[pr->const_len] = *c;
    if (c->kind == LZ_CONST_STR) {
        char *dup = (char *)malloc(c->u.s.len + 1U);
        if (!dup) {
            lp_error(P, "out of memory duplicating string constant");
            return 0U;
        }
        if (c->u.s.len > 0U && c->u.s.data) memcpy(dup, c->u.s.data, c->u.s.len);
        dup[c->u.s.len] = '\0';
        pr->consts[pr->const_len].u.s.data = dup;
    }
    return pr->const_len++;
}

static utility_u32_t lp_const_str(lz_parser_t *P, const char *s, size_t len) {
    luaz_const_t c;
    memset(&c, 0, sizeof(c));
    c.kind = LZ_CONST_STR;
    c.u.s.data = (char *)s;
    c.u.s.len = len;
    return lp_add_const(P, &c);
}

static utility_u32_t lp_const_int(lz_parser_t *P, utility_i64_t v) {
    luaz_const_t c;
    memset(&c, 0, sizeof(c));
    c.kind = LZ_CONST_INT;
    c.u.i = v;
    return lp_add_const(P, &c);
}

static utility_u32_t lp_const_float(lz_parser_t *P, double v) {
    luaz_const_t c;
    memset(&c, 0, sizeof(c));
    c.kind = LZ_CONST_FLOAT;
    c.u.f = v;
    return lp_add_const(P, &c);
}

static utility_u32_t lp_alloc_reg(lz_parser_t *P) {
    utility_u32_t r = P->fs->free_reg++;
    if (r >= LUAZ_MAX_REGS) {
        lp_error(P, "too many registers in function");
        return 0U;
    }
    if (P->fs->free_reg > P->fs->proto->max_regs) {
        P->fs->proto->max_regs = P->fs->free_reg;
    }
    return r;
}

static void lp_reserve_regs(lz_parser_t *P, utility_u32_t n) {
    if (P->fs->free_reg + n >= LUAZ_MAX_REGS) {
        lp_error(P, "register overflow");
        return;
    }
    if (P->fs->free_reg + n > P->fs->proto->max_regs) {
        P->fs->proto->max_regs = P->fs->free_reg + n;
    }
}

static utility_u32_t lp_add_local(lz_parser_t *P, const char *name, size_t len) {
    lz_func_state_t *fs = P->fs;
    lz_local_t *loc;
    size_t n = (len < 63U) ? len : 63U;
    if (fs->local_count >= LUAZ_MAX_LOCALS) {
        lp_error(P, "too many local variables");
        return 0U;
    }
    loc = &fs->locals[fs->local_count++];
    memcpy(loc->name, name, n);
    loc->name[n] = '\0';
    loc->reg = lp_alloc_reg(P);
    loc->depth = fs->scope_depth;
    loc->captured = 0;
    return loc->reg;
}

static int lp_find_local(lz_func_state_t *fs, const char *name, utility_u32_t *out_reg) {
    int i;
    for (i = (int)fs->local_count - 1; i >= 0; i--) {
        if (strcmp(fs->locals[i].name, name) == 0) {
            *out_reg = fs->locals[i].reg;
            return i;
        }
    }
    return -1;
}

static int lp_add_upval(lz_parser_t *P, lz_func_state_t *fs, utility_u8_t in_stack, utility_u8_t idx) {
    utility_u32_t i;
    luaz_proto_t *pr = fs->proto;
    for (i = 0U; i < pr->upval_count; i++) {
        if (pr->upvals[i].in_stack == in_stack && pr->upvals[i].idx == idx) {
            return (int)i;
        }
    }
    if (pr->upval_count >= LUAZ_MAX_UPVALS) {
        lp_error(P, "too many upvalues");
        return -1;
    }
    pr->upvals[pr->upval_count].in_stack = in_stack;
    pr->upvals[pr->upval_count].idx = idx;
    return (int)(pr->upval_count++);
}

static int lp_resolve_upval(lz_parser_t *P, lz_func_state_t *fs, const char *name) {
    utility_u32_t reg = 0U;
    int loc_idx;
    int up_idx;
    if (!fs || !fs->enclosing) return -1;
    loc_idx = lp_find_local(fs->enclosing, name, &reg);
    if (loc_idx >= 0) {
        fs->enclosing->locals[loc_idx].captured = 1;
        return lp_add_upval(P, fs, 1U, (utility_u8_t)reg);
    }
    up_idx = lp_resolve_upval(P, fs->enclosing, name);
    if (up_idx >= 0) {
        return lp_add_upval(P, fs, 0U, (utility_u8_t)up_idx);
    }
    return -1;
}

static void lp_enter_scope(lz_parser_t *P) {
    P->fs->scope_depth++;
}

static void lp_leave_scope(lz_parser_t *P) {
    lz_func_state_t *fs = P->fs;
    int need_close = 0;
    utility_u32_t min_reg = fs->free_reg;
    while (fs->local_count > 0U && fs->locals[fs->local_count - 1U].depth == fs->scope_depth) {
        lz_local_t *loc = &fs->locals[fs->local_count - 1U];
        if (loc->captured) {
            need_close = 1;
            if (loc->reg < min_reg) min_reg = loc->reg;
        }
        fs->local_count--;
    }
    if (need_close) {
        (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_CLOSE, min_reg, 0U, 0U));
    }
    fs->scope_depth--;
    fs->free_reg = (fs->local_count > 0U) ? (fs->locals[fs->local_count - 1U].reg + 1U) : 0U;
}

/* Forward declarations */
static void lp_parse_block(lz_parser_t *P);
static int  lp_parse_expr_to(lz_parser_t *P, utility_u32_t dst_reg, int allow_multret);
static int  lp_parse_subexpr(lz_parser_t *P, utility_u32_t dst_reg, int min_prec, int allow_multret);
static void lp_parse_func_body(lz_parser_t *P, utility_u32_t dst_reg, int has_self);

static int lp_is_block_follow(luaz_tok_kind_t k) {
    return (k == LZ_TK_ELSE || k == LZ_TK_ELSEIF || k == LZ_TK_END ||
            k == LZ_TK_UNTIL || k == LZ_TK_EOF);
}

static void lp_parse_table_ctor(lz_parser_t *P, utility_u32_t dst_reg) {
    utility_u32_t arr_idx = 0U;
    utility_u32_t saved_free = P->fs->free_reg;
    lp_expect(P, LZ_TK_LBRACE, "expected '{'");
    (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_NEWTABLE, dst_reg, 0U, 0U));

    while (!P->had_err && P->cur.kind != LZ_TK_RBRACE && P->cur.kind != LZ_TK_EOF) {
        if (P->cur.kind == LZ_TK_LBRACK) {
            utility_u32_t kreg, vreg;
            lp_advance(P);
            kreg = lp_alloc_reg(P);
            (void)lp_parse_expr_to(P, kreg, 0);
            lp_expect(P, LZ_TK_RBRACK, "expected ']' in table key");
            lp_expect(P, LZ_TK_ASSIGN, "expected '=' in table field");
            vreg = lp_alloc_reg(P);
            (void)lp_parse_expr_to(P, vreg, 0);
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_SETTABLE, dst_reg, kreg, vreg));
            P->fs->free_reg = saved_free;
        } else if (P->cur.kind == LZ_TK_IDENT && lp_peek_kind(P) == LZ_TK_ASSIGN) {
            utility_u32_t kidx = lp_const_str(P, P->cur.str, P->cur.len);
            utility_u32_t kreg = lp_alloc_reg(P);
            utility_u32_t vreg;
            lp_advance(P);
            lp_advance(P); /* '=' */
            (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_LOADK, kreg, kidx));
            vreg = lp_alloc_reg(P);
            (void)lp_parse_expr_to(P, vreg, 0);
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_SETTABLE, dst_reg, kreg, vreg));
            P->fs->free_reg = saved_free;
        } else {
            utility_u32_t vreg = lp_alloc_reg(P);
            int is_mult = lp_parse_expr_to(P, vreg, 1);
            if (is_mult && (P->cur.kind == LZ_TK_RBRACE)) {
                (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_SETLIST, dst_reg, vreg, arr_idx + 1U));
            } else {
                utility_u32_t kreg = lp_alloc_reg(P);
                arr_idx++;
                (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_LOADK, kreg, lp_const_int(P, (utility_i64_t)arr_idx)));
                (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_SETTABLE, dst_reg, kreg, vreg));
            }
            P->fs->free_reg = saved_free;
        }
        if (!lp_match(P, LZ_TK_COMMA) && !lp_match(P, LZ_TK_SEMI)) {
            break;
        }
    }
    lp_expect(P, LZ_TK_RBRACE, "expected '}'");
}

static int lp_parse_call_args(lz_parser_t *P, utility_u32_t base_reg, utility_u32_t extra_first, int want_nres) {
    utility_u32_t nargs = extra_first;
    int last_mult = 0;

    if (P->cur.kind == LZ_TK_LPAREN) {
        lp_advance(P);
        if (P->cur.kind != LZ_TK_RPAREN) {
            for (;;) {
                utility_u32_t arg_reg = base_reg + 1U + nargs;
                if (arg_reg >= LUAZ_MAX_REGS) {
                    lp_error(P, "too many call arguments");
                    return 0;
                }
                P->fs->free_reg = arg_reg + 1U;
                if (P->fs->free_reg > P->fs->proto->max_regs) {
                    P->fs->proto->max_regs = P->fs->free_reg;
                }
                last_mult = lp_parse_expr_to(P, arg_reg, 1);
                nargs++;
                if (lp_match(P, LZ_TK_COMMA)) {
                    last_mult = 0;
                } else {
                    break;
                }
            }
        }
        lp_expect(P, LZ_TK_RPAREN, "expected ')' after arguments");
    } else if (P->cur.kind == LZ_TK_STRING) {
        utility_u32_t arg_reg = base_reg + 1U + nargs;
        utility_u32_t kidx = lp_const_str(P, P->cur.str, P->cur.len);
        P->fs->free_reg = arg_reg + 1U;
        if (P->fs->free_reg > P->fs->proto->max_regs) P->fs->proto->max_regs = P->fs->free_reg;
        (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_LOADK, arg_reg, kidx));
        lp_advance(P);
        nargs++;
    } else if (P->cur.kind == LZ_TK_LBRACE) {
        utility_u32_t arg_reg = base_reg + 1U + nargs;
        P->fs->free_reg = arg_reg + 1U;
        if (P->fs->free_reg > P->fs->proto->max_regs) P->fs->proto->max_regs = P->fs->free_reg;
        lp_parse_table_ctor(P, arg_reg);
        nargs++;
    } else {
        lp_error(P, "expected function arguments");
        return 0;
    }

    {
        utility_u32_t b_field = last_mult ? 0U : (nargs + 1U);
        utility_u32_t c_field = (want_nres < 0) ? 0U : (utility_u32_t)(want_nres + 1);
        (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_CALL, base_reg, b_field, c_field));
    }
    return (want_nres < 0) ? 1 : 0;
}

/* Parse prefix/suffixed expression into dst_reg.
 * If out_lhs != NULL, records lvalue info without emitting final load if it is assignable! */
static int lp_parse_suffixed(lz_parser_t *P, utility_u32_t dst_reg, int allow_multret,
                             lz_lhs_t *out_lhs, int *out_was_call) {
    utility_u32_t saved_free = P->fs->free_reg;
    int is_call = 0;
    int is_mult = 0;
    lz_lhs_t lhs;
    int has_lhs = 0;

    memset(&lhs, 0, sizeof(lhs));

    if (P->cur.kind == LZ_TK_IDENT) {
        utility_u32_t reg = 0U;
        int up;
        char name[64];
        size_t nlen = (P->cur.len < 63U) ? P->cur.len : 63U;
        memcpy(name, P->cur.str, nlen);
        name[nlen] = '\0';
        lp_advance(P);

        if (lp_find_local(P->fs, name, &reg) >= 0) {
            lhs.kind = LZ_LHS_LOCAL;
            lhs.reg = reg;
            has_lhs = 1;
            if (!out_lhs || P->cur.kind == LZ_TK_DOT || P->cur.kind == LZ_TK_LBRACK ||
                P->cur.kind == LZ_TK_COLON || P->cur.kind == LZ_TK_LPAREN ||
                P->cur.kind == LZ_TK_STRING || P->cur.kind == LZ_TK_LBRACE) {
                if (dst_reg != reg) (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_MOVE, dst_reg, reg, 0U));
            }
        } else if ((up = lp_resolve_upval(P, P->fs, name)) >= 0) {
            lhs.kind = LZ_LHS_UPVAL;
            lhs.reg = (utility_u32_t)up;
            has_lhs = 1;
            if (!out_lhs || P->cur.kind == LZ_TK_DOT || P->cur.kind == LZ_TK_LBRACK ||
                P->cur.kind == LZ_TK_COLON || P->cur.kind == LZ_TK_LPAREN ||
                P->cur.kind == LZ_TK_STRING || P->cur.kind == LZ_TK_LBRACE) {
                (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_GETUPVAL, dst_reg, (utility_u32_t)up, 0U));
            }
        } else {
            utility_u32_t kidx = lp_const_str(P, name, nlen);
            lhs.kind = LZ_LHS_GLOBAL;
            lhs.reg = kidx;
            has_lhs = 1;
            if (!out_lhs || P->cur.kind == LZ_TK_DOT || P->cur.kind == LZ_TK_LBRACK ||
                P->cur.kind == LZ_TK_COLON || P->cur.kind == LZ_TK_LPAREN ||
                P->cur.kind == LZ_TK_STRING || P->cur.kind == LZ_TK_LBRACE) {
                (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_GETGLOBAL, dst_reg, kidx));
            }
        }
    } else if (P->cur.kind == LZ_TK_LPAREN) {
        lp_advance(P);
        (void)lp_parse_expr_to(P, dst_reg, 0);
        lp_expect(P, LZ_TK_RPAREN, "expected ')'");
        has_lhs = 0;
    } else {
        lp_error(P, "unexpected token in expression");
        return 0;
    }

    for (;;) {
        if (P->cur.kind == LZ_TK_DOT) {
            utility_u32_t kidx, kreg;
            int more_suffix;
            lp_advance(P);
            if (P->cur.kind != LZ_TK_IDENT) {
                lp_error(P, "expected field name after '.'");
                return 0;
            }
            kidx = lp_const_str(P, P->cur.str, P->cur.len);
            lp_advance(P);
            more_suffix = (P->cur.kind == LZ_TK_DOT || P->cur.kind == LZ_TK_LBRACK ||
                           P->cur.kind == LZ_TK_COLON || P->cur.kind == LZ_TK_LPAREN ||
                           P->cur.kind == LZ_TK_STRING || P->cur.kind == LZ_TK_LBRACE);
            kreg = lp_alloc_reg(P);
            (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_LOADK, kreg, kidx));
            if (out_lhs && !more_suffix) {
                lhs.kind = LZ_LHS_INDEX;
                lhs.reg = dst_reg;
                lhs.key_reg = kreg;
                has_lhs = 1;
                is_call = 0;
                break;
            }
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_GETTABLE, dst_reg, dst_reg, kreg));
            P->fs->free_reg = saved_free;
            has_lhs = 0;
            is_call = 0;
        } else if (P->cur.kind == LZ_TK_LBRACK) {
            utility_u32_t kreg;
            int more_suffix;
            lp_advance(P);
            kreg = lp_alloc_reg(P);
            (void)lp_parse_expr_to(P, kreg, 0);
            lp_expect(P, LZ_TK_RBRACK, "expected ']'");
            more_suffix = (P->cur.kind == LZ_TK_DOT || P->cur.kind == LZ_TK_LBRACK ||
                           P->cur.kind == LZ_TK_COLON || P->cur.kind == LZ_TK_LPAREN ||
                           P->cur.kind == LZ_TK_STRING || P->cur.kind == LZ_TK_LBRACE);
            if (out_lhs && !more_suffix) {
                lhs.kind = LZ_LHS_INDEX;
                lhs.reg = dst_reg;
                lhs.key_reg = kreg;
                has_lhs = 1;
                is_call = 0;
                break;
            }
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_GETTABLE, dst_reg, dst_reg, kreg));
            P->fs->free_reg = saved_free;
            has_lhs = 0;
            is_call = 0;
        } else if (P->cur.kind == LZ_TK_COLON) {
            utility_u32_t kidx, kreg;
            int want = 1;
            lp_advance(P);
            if (P->cur.kind != LZ_TK_IDENT) {
                lp_error(P, "expected method name after ':'");
                return 0;
            }
            kidx = lp_const_str(P, P->cur.str, P->cur.len);
            lp_advance(P);
            P->fs->free_reg = dst_reg + 2U;
            if (P->fs->free_reg > P->fs->proto->max_regs) P->fs->proto->max_regs = P->fs->free_reg;
            kreg = lp_alloc_reg(P);
            (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_LOADK, kreg, kidx));
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_SELF, dst_reg, dst_reg, kreg));
            P->fs->free_reg = dst_reg + 2U;
            if (out_was_call && P->cur.kind != LZ_TK_DOT && P->cur.kind != LZ_TK_LBRACK) {
                want = 0;
            } else if (allow_multret) {
                want = -1;
            }
            is_mult = lp_parse_call_args(P, dst_reg, 1U, want);
            P->fs->free_reg = saved_free;
            has_lhs = 0;
            is_call = 1;
        } else if (P->cur.kind == LZ_TK_LPAREN || P->cur.kind == LZ_TK_STRING || P->cur.kind == LZ_TK_LBRACE) {
            int want = 1;
            int after_is_expr = 0;
            if (out_was_call) {
                want = 0;
            } else if (allow_multret) {
                want = -1;
            }
            (void)after_is_expr;
            is_mult = lp_parse_call_args(P, dst_reg, 0U, want);
            P->fs->free_reg = saved_free;
            has_lhs = 0;
            is_call = 1;
        } else {
            break;
        }
    }

    if (out_lhs) {
        if (!has_lhs && !is_call) {
            lp_error(P, "expression is not assignable");
        }
        *out_lhs = lhs;
    }
    if (out_was_call) *out_was_call = is_call;
    return is_mult;
}

static int lp_binop_prec(luaz_tok_kind_t k, int *right_assoc) {
    *right_assoc = 0;
    switch (k) {
        case LZ_TK_OR:      return 1;
        case LZ_TK_AND:     return 2;
        case LZ_TK_LT:
        case LZ_TK_GT:
        case LZ_TK_LE:
        case LZ_TK_GE:
        case LZ_TK_NE:
        case LZ_TK_EQ:      return 3;
        case LZ_TK_CONCAT:  *right_assoc = 1; return 5;
        case LZ_TK_PLUS:
        case LZ_TK_MINUS:   return 6;
        case LZ_TK_STAR:
        case LZ_TK_SLASH:
        case LZ_TK_IDIV:
        case LZ_TK_PERCENT: return 7;
        case LZ_TK_CARET:   *right_assoc = 1; return 10;
        default:            return -1;
    }
}

static int lp_parse_simple_expr(lz_parser_t *P, utility_u32_t dst_reg, int allow_multret) {
    switch (P->cur.kind) {
        case LZ_TK_NIL:
            lp_advance(P);
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_LOADNIL, dst_reg, 0U, 0U));
            return 0;
        case LZ_TK_TRUE:
            lp_advance(P);
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_LOADBOOL, dst_reg, 1U, 0U));
            return 0;
        case LZ_TK_FALSE:
            lp_advance(P);
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_LOADBOOL, dst_reg, 0U, 0U));
            return 0;
        case LZ_TK_INT: {
            utility_i64_t iv = P->cur.ival;
            lp_advance(P);
            if (iv >= -130000 && iv <= 130000) {
                (void)lp_emit(P, LZ_ENC_ASBX(LZ_OP_LOADINT, dst_reg, (int)iv));
            } else {
                utility_u32_t kidx = lp_const_int(P, iv);
                (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_LOADK, dst_reg, kidx));
            }
            return 0;
        }
        case LZ_TK_FLOAT: {
            utility_u32_t kidx = lp_const_float(P, P->cur.fval);
            lp_advance(P);
            (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_LOADK, dst_reg, kidx));
            return 0;
        }
        case LZ_TK_STRING: {
            utility_u32_t kidx = lp_const_str(P, P->cur.str, P->cur.len);
            lp_advance(P);
            (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_LOADK, dst_reg, kidx));
            return 0;
        }
        case LZ_TK_DOTS: {
            if (!P->fs->proto->is_vararg) {
                lp_error(P, "cannot use '...' outside a vararg function");
                return 0;
            }
            lp_advance(P);
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_VARARG, dst_reg, allow_multret ? 0U : 2U, 0U));
            return allow_multret ? 1 : 0;
        }
        case LZ_TK_LBRACE:
            lp_parse_table_ctor(P, dst_reg);
            return 0;
        case LZ_TK_FUNCTION:
            lp_advance(P);
            lp_parse_func_body(P, dst_reg, 0);
            return 0;
        default:
            return lp_parse_suffixed(P, dst_reg, allow_multret, NULL, NULL);
    }
}

static int lp_parse_subexpr(lz_parser_t *P, utility_u32_t dst_reg, int min_prec, int allow_multret) {
    int is_mult = 0;
    utility_u32_t saved_free = P->fs->free_reg;

    if (++P->depth > LZ_MAX_PARSE_DEPTH) {
        lp_error(P, "expression nesting depth exceeded");
        P->depth--;
        return 0;
    }

    if (P->cur.kind == LZ_TK_MINUS || P->cur.kind == LZ_TK_NOT || P->cur.kind == LZ_TK_HASH) {
        luaz_tok_kind_t uop = P->cur.kind;
        lp_advance(P);
        (void)lp_parse_subexpr(P, dst_reg, 8, 0);
        if (uop == LZ_TK_MINUS) (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_UNM, dst_reg, dst_reg, 0U));
        else if (uop == LZ_TK_NOT) (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_NOT, dst_reg, dst_reg, 0U));
        else (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_LEN, dst_reg, dst_reg, 0U));
        is_mult = 0;
    } else {
        is_mult = lp_parse_simple_expr(P, dst_reg, allow_multret);
    }

    while (!P->had_err) {
        int rassoc = 0;
        int prec = lp_binop_prec(P->cur.kind, &rassoc);
        luaz_tok_kind_t op;
        int next_min;

        if (prec < min_prec) break;
        /* If binary operator follows, lhs cannot remain multret */
        if (is_mult && P->fs->proto->code_len > 0U) {
            utility_u32_t last = P->fs->proto->code[P->fs->proto->code_len - 1U];
            if (LZ_GET_OP(last) == LZ_OP_CALL && LZ_GET_C(last) == 0U) {
                P->fs->proto->code[P->fs->proto->code_len - 1U] =
                    LZ_ENC_ABC(LZ_OP_CALL, LZ_GET_A(last), LZ_GET_B(last), 2U);
            } else if (LZ_GET_OP(last) == LZ_OP_VARARG && LZ_GET_B(last) == 0U) {
                P->fs->proto->code[P->fs->proto->code_len - 1U] =
                    LZ_ENC_ABC(LZ_OP_VARARG, LZ_GET_A(last), 2U, 0U);
            }
            is_mult = 0;
        }

        op = P->cur.kind;
        lp_advance(P);
        next_min = rassoc ? prec : (prec + 1);

        if (op == LZ_TK_AND || op == LZ_TK_OR) {
            utility_u32_t jmp_pc;
            /* For AND: skip RHS if dst_reg is falsy (C=0 -> if truthy != 0 skip jmp? Wait: TEST(A,C): if truthy(R(A)) != C then pc++)
             * For AND: want to jump over RHS when truthy(dst)==0 -> emit TEST(dst, 1) (skips JMP if truthy==1), then JMP!
             * For OR:  want to jump over RHS when truthy(dst)==1 -> emit TEST(dst, 0) (skips JMP if truthy==0), then JMP! */
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_TEST, dst_reg, 0U, (op == LZ_TK_AND) ? 1U : 0U));
            jmp_pc = lp_emit(P, LZ_ENC_ASBX(LZ_OP_JMP, 0U, 0));
            (void)lp_parse_subexpr(P, dst_reg, next_min, 0);
            lp_patch_jmp(P, jmp_pc, P->fs->proto->code_len);
        } else {
            utility_u32_t rhs_reg;
            P->fs->free_reg = (saved_free > dst_reg + 1U) ? saved_free : (dst_reg + 1U);
            rhs_reg = lp_alloc_reg(P);
            (void)lp_parse_subexpr(P, rhs_reg, next_min, 0);
            switch (op) {
                case LZ_TK_PLUS:    (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_ADD, dst_reg, dst_reg, rhs_reg)); break;
                case LZ_TK_MINUS:   (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_SUB, dst_reg, dst_reg, rhs_reg)); break;
                case LZ_TK_STAR:    (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_MUL, dst_reg, dst_reg, rhs_reg)); break;
                case LZ_TK_SLASH:   (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_DIV, dst_reg, dst_reg, rhs_reg)); break;
                case LZ_TK_IDIV:    (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_IDIV, dst_reg, dst_reg, rhs_reg)); break;
                case LZ_TK_PERCENT: (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_MOD, dst_reg, dst_reg, rhs_reg)); break;
                case LZ_TK_CARET:   (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_POW, dst_reg, dst_reg, rhs_reg)); break;
                case LZ_TK_CONCAT:  (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_CONCAT, dst_reg, dst_reg, rhs_reg)); break;
                case LZ_TK_EQ:
                case LZ_TK_NE:
                case LZ_TK_LT:
                case LZ_TK_LE:
                case LZ_TK_GT:
                case LZ_TK_GE: {
                    luaz_op_t cmp_op = LZ_OP_EQ;
                    utility_u32_t cmp_a = 1U;
                    utility_u32_t lhs_r = dst_reg;
                    utility_u32_t rhs_r = rhs_reg;
                    if (op == LZ_TK_EQ)      { cmp_op = LZ_OP_EQ; cmp_a = 1U; }
                    else if (op == LZ_TK_NE) { cmp_op = LZ_OP_EQ; cmp_a = 0U; }
                    else if (op == LZ_TK_LT) { cmp_op = LZ_OP_LT; cmp_a = 1U; }
                    else if (op == LZ_TK_LE) { cmp_op = LZ_OP_LE; cmp_a = 1U; }
                    else if (op == LZ_TK_GT) { cmp_op = LZ_OP_LT; cmp_a = 1U; lhs_r = rhs_reg; rhs_r = dst_reg; }
                    else if (op == LZ_TK_GE) { cmp_op = LZ_OP_LE; cmp_a = 1U; lhs_r = rhs_reg; rhs_r = dst_reg; }
                    /* If comparison matches cmp_a, execute JMP to LOADBOOL true; else fall through to LOADBOOL false(skip) */
                    (void)lp_emit(P, LZ_ENC_ABC(cmp_op, cmp_a, lhs_r, rhs_r));
                    (void)lp_emit(P, LZ_ENC_ASBX(LZ_OP_JMP, 0U, 1));
                    (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_LOADBOOL, dst_reg, 0U, 1U));
                    (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_LOADBOOL, dst_reg, 1U, 0U));
                    break;
                }
                default:
                    break;
            }
            P->fs->free_reg = saved_free;
        }
    }

    P->depth--;
    return is_mult;
}

static int lp_parse_expr_to(lz_parser_t *P, utility_u32_t dst_reg, int allow_multret) {
    return lp_parse_subexpr(P, dst_reg, 1, allow_multret);
}

static void lp_parse_func_body(lz_parser_t *P, utility_u32_t dst_reg, int has_self) {
    lz_func_state_t child;
    luaz_proto_t *pr;
    lz_func_state_t *parent = P->fs;
    utility_u32_t p_idx;

    pr = (luaz_proto_t *)calloc(1U, sizeof(luaz_proto_t));
    if (!pr) {
        lp_error(P, "out of memory creating proto");
        return;
    }
    memset(&child, 0, sizeof(child));
    child.enclosing = parent;
    child.proto = pr;
    P->fs = &child;

    lp_expect(P, LZ_TK_LPAREN, "expected '(' in function parameter list");
    if (has_self) {
        (void)lp_add_local(P, "self", 4U);
        pr->num_params++;
    }
    if (P->cur.kind != LZ_TK_RPAREN) {
        for (;;) {
            if (P->cur.kind == LZ_TK_DOTS) {
                pr->is_vararg = 1;
                lp_advance(P);
                break;
            } else if (P->cur.kind == LZ_TK_IDENT) {
                (void)lp_add_local(P, P->cur.str, P->cur.len);
                pr->num_params++;
                lp_advance(P);
            } else {
                lp_error(P, "expected parameter name or '...'");
                break;
            }
            if (!lp_match(P, LZ_TK_COMMA)) break;
        }
    }
    lp_expect(P, LZ_TK_RPAREN, "expected ')' after parameter list");

    lp_parse_block(P);
    lp_expect(P, LZ_TK_END, "expected 'end' to close function");
    (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_RETURN, 0U, 1U, 0U));

    P->fs = parent;
    if (parent->proto->proto_len >= parent->proto->proto_cap) {
        utility_u32_t ncap = parent->proto->proto_cap ? (parent->proto->proto_cap * 2U) : 8U;
        luaz_proto_t **np = (luaz_proto_t **)realloc(parent->proto->protos, (size_t)ncap * sizeof(luaz_proto_t *));
        if (!np) {
            luaz_proto_destroy(pr);
            lp_error(P, "out of memory adding child proto");
            return;
        }
        parent->proto->protos = np;
        parent->proto->proto_cap = ncap;
    }
    p_idx = parent->proto->proto_len++;
    parent->proto->protos[p_idx] = pr;
    (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_CLOSURE, dst_reg, p_idx));
}

static void lp_emit_store_lhs(lz_parser_t *P, const lz_lhs_t *lhs, utility_u32_t val_reg) {
    switch (lhs->kind) {
        case LZ_LHS_LOCAL:
            if (lhs->reg != val_reg) {
                (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_MOVE, lhs->reg, val_reg, 0U));
            }
            break;
        case LZ_LHS_UPVAL:
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_SETUPVAL, val_reg, lhs->reg, 0U));
            break;
        case LZ_LHS_GLOBAL:
            (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_SETGLOBAL, val_reg, lhs->reg));
            break;
        case LZ_LHS_INDEX:
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_SETTABLE, lhs->reg, lhs->key_reg, val_reg));
            break;
    }
}

static void lp_parse_expr_list_into(lz_parser_t *P, utility_u32_t base_reg, utility_u32_t want) {
    utility_u32_t nexpr = 0U;
    int last_mult = 0;

    for (;;) {
        utility_u32_t r = base_reg + nexpr;
        P->fs->free_reg = r + 1U;
        if (P->fs->free_reg > P->fs->proto->max_regs) P->fs->proto->max_regs = P->fs->free_reg;
        last_mult = lp_parse_expr_to(P, r, 1);
        nexpr++;
        if (lp_match(P, LZ_TK_COMMA)) {
            /* Earlier expression in list must produce exactly 1 result */
            if (last_mult && P->fs->proto->code_len > 0U) {
                utility_u32_t last = P->fs->proto->code[P->fs->proto->code_len - 1U];
                if (LZ_GET_OP(last) == LZ_OP_CALL && LZ_GET_C(last) == 0U) {
                    P->fs->proto->code[P->fs->proto->code_len - 1U] =
                        LZ_ENC_ABC(LZ_OP_CALL, LZ_GET_A(last), LZ_GET_B(last), 2U);
                } else if (LZ_GET_OP(last) == LZ_OP_VARARG && LZ_GET_B(last) == 0U) {
                    P->fs->proto->code[P->fs->proto->code_len - 1U] =
                        LZ_ENC_ABC(LZ_OP_VARARG, LZ_GET_A(last), 2U, 0U);
                }
            }
            last_mult = 0;
        } else {
            break;
        }
    }

    if (last_mult && P->fs->proto->code_len > 0U) {
        utility_u32_t extra = (want >= nexpr) ? (want - nexpr + 1U) : 0U;
        utility_u32_t last = P->fs->proto->code[P->fs->proto->code_len - 1U];
        if (LZ_GET_OP(last) == LZ_OP_CALL && LZ_GET_C(last) == 0U) {
            P->fs->proto->code[P->fs->proto->code_len - 1U] =
                LZ_ENC_ABC(LZ_OP_CALL, LZ_GET_A(last), LZ_GET_B(last), extra + 1U);
        } else if (LZ_GET_OP(last) == LZ_OP_VARARG && LZ_GET_B(last) == 0U) {
            P->fs->proto->code[P->fs->proto->code_len - 1U] =
                LZ_ENC_ABC(LZ_OP_VARARG, LZ_GET_A(last), extra + 1U, 0U);
        }
    } else if (nexpr < want) {
        (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_LOADNIL, base_reg + nexpr, want - nexpr - 1U, 0U));
    }
}

static void lp_parse_if(lz_parser_t *P) {
    utility_u32_t end_jmps[64];
    utility_u32_t end_cnt = 0U;
    utility_u32_t saved_free = P->fs->free_reg;

    lp_advance(P); /* 'if' */
    for (;;) {
        utility_u32_t cond_reg = lp_alloc_reg(P);
        utility_u32_t false_jmp;
        (void)lp_parse_expr_to(P, cond_reg, 0);
        lp_expect(P, LZ_TK_THEN, "expected 'then'");
        (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_TEST, cond_reg, 0U, 1U));
        false_jmp = lp_emit(P, LZ_ENC_ASBX(LZ_OP_JMP, 0U, 0));
        P->fs->free_reg = saved_free;

        lp_enter_scope(P);
        lp_parse_block(P);
        lp_leave_scope(P);

        if (P->cur.kind == LZ_TK_ELSEIF || P->cur.kind == LZ_TK_ELSE) {
            if (end_cnt < 64U) {
                end_jmps[end_cnt++] = lp_emit(P, LZ_ENC_ASBX(LZ_OP_JMP, 0U, 0));
            }
        }
        lp_patch_jmp(P, false_jmp, P->fs->proto->code_len);

        if (P->cur.kind == LZ_TK_ELSEIF) {
            lp_advance(P);
            continue;
        }
        if (P->cur.kind == LZ_TK_ELSE) {
            lp_advance(P);
            lp_enter_scope(P);
            lp_parse_block(P);
            lp_leave_scope(P);
        }
        break;
    }
    lp_expect(P, LZ_TK_END, "expected 'end' to close 'if'");
    {
        utility_u32_t i;
        for (i = 0U; i < end_cnt; i++) {
            lp_patch_jmp(P, end_jmps[i], P->fs->proto->code_len);
        }
    }
}

static void lp_patch_breaks(lz_parser_t *P, lz_loop_t *loop, utility_u32_t target) {
    utility_u32_t i;
    for (i = 0U; i < loop->break_count; i++) {
        lp_patch_jmp(P, loop->break_pcs[i], target);
    }
}

static void lp_parse_while(lz_parser_t *P) {
    lz_loop_t loop;
    utility_u32_t start_pc = P->fs->proto->code_len;
    utility_u32_t saved_free = P->fs->free_reg;
    utility_u32_t cond_reg, exit_jmp;

    lp_advance(P); /* 'while' */
    cond_reg = lp_alloc_reg(P);
    (void)lp_parse_expr_to(P, cond_reg, 0);
    lp_expect(P, LZ_TK_DO, "expected 'do' in while");
    (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_TEST, cond_reg, 0U, 1U));
    exit_jmp = lp_emit(P, LZ_ENC_ASBX(LZ_OP_JMP, 0U, 0));
    P->fs->free_reg = saved_free;

    memset(&loop, 0, sizeof(loop));
    loop.prev = P->fs->loop;
    loop.scope_depth = P->fs->scope_depth + 1U;
    P->fs->loop = &loop;

    lp_enter_scope(P);
    lp_parse_block(P);
    lp_leave_scope(P);

    P->fs->loop = loop.prev;
    lp_expect(P, LZ_TK_END, "expected 'end' to close while");
    {
        utility_u32_t back = lp_emit(P, LZ_ENC_ASBX(LZ_OP_JMP, 0U, 0));
        lp_patch_jmp(P, back, start_pc);
    }
    lp_patch_jmp(P, exit_jmp, P->fs->proto->code_len);
    lp_patch_breaks(P, &loop, P->fs->proto->code_len);
}

static void lp_parse_repeat(lz_parser_t *P) {
    lz_loop_t loop;
    utility_u32_t start_pc = P->fs->proto->code_len;
    utility_u32_t cond_reg, back_jmp;

    lp_advance(P); /* 'repeat' */
    memset(&loop, 0, sizeof(loop));
    loop.prev = P->fs->loop;
    loop.scope_depth = P->fs->scope_depth + 1U;
    P->fs->loop = &loop;

    lp_enter_scope(P);
    lp_parse_block(P);
    lp_expect(P, LZ_TK_UNTIL, "expected 'until'");
    cond_reg = lp_alloc_reg(P);
    (void)lp_parse_expr_to(P, cond_reg, 0);
    (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_TEST, cond_reg, 0U, 1U));
    back_jmp = lp_emit(P, LZ_ENC_ASBX(LZ_OP_JMP, 0U, 0));
    lp_patch_jmp(P, back_jmp, start_pc);
    lp_leave_scope(P);

    P->fs->loop = loop.prev;
    lp_patch_breaks(P, &loop, P->fs->proto->code_len);
}

static void lp_parse_for(lz_parser_t *P) {
    lz_loop_t loop;
    char first_name[64];
    size_t flen;

    lp_advance(P); /* 'for' */
    if (P->cur.kind != LZ_TK_IDENT) {
        lp_error(P, "expected variable name after 'for'");
        return;
    }
    flen = (P->cur.len < 63U) ? P->cur.len : 63U;
    memcpy(first_name, P->cur.str, flen);
    first_name[flen] = '\0';
    lp_advance(P);

    memset(&loop, 0, sizeof(loop));
    loop.prev = P->fs->loop;
    loop.scope_depth = P->fs->scope_depth + 1U;
    P->fs->loop = &loop;
    lp_enter_scope(P);

    if (lp_match(P, LZ_TK_ASSIGN)) {
        /* Numeric for: R(base)=idx, R(base+1)=limit, R(base+2)=step, R(base+3)=user var */
        utility_u32_t base = P->fs->free_reg;
        utility_u32_t prep_pc, body_pc, loop_pc;
        (void)lp_add_local(P, "(for index)", 11U);
        (void)lp_add_local(P, "(for limit)", 11U);
        (void)lp_add_local(P, "(for step)", 10U);
        (void)lp_parse_expr_to(P, base, 0);
        lp_expect(P, LZ_TK_COMMA, "expected ',' in numeric for");
        (void)lp_parse_expr_to(P, base + 1U, 0);
        if (lp_match(P, LZ_TK_COMMA)) {
            (void)lp_parse_expr_to(P, base + 2U, 0);
        } else {
            (void)lp_emit(P, LZ_ENC_ASBX(LZ_OP_LOADINT, base + 2U, 1));
        }
        lp_expect(P, LZ_TK_DO, "expected 'do' in for");
        (void)lp_add_local(P, first_name, flen);

        prep_pc = lp_emit(P, LZ_ENC_ASBX(LZ_OP_FORPREP, base, 0));
        body_pc = P->fs->proto->code_len;
        lp_enter_scope(P);
        lp_parse_block(P);
        lp_leave_scope(P);
        lp_expect(P, LZ_TK_END, "expected 'end' to close for");
        lp_patch_jmp(P, prep_pc, P->fs->proto->code_len);
        loop_pc = lp_emit(P, LZ_ENC_ASBX(LZ_OP_FORLOOP, base, 0));
        lp_patch_jmp(P, loop_pc, body_pc);
    } else {
        /* Generic for: for k, v in exprlist do ... end */
        char vnames[16][64];
        size_t vlens[16];
        utility_u32_t nvars = 1U;
        utility_u32_t base = P->fs->free_reg;
        utility_u32_t jmp_to_call, body_pc, tfor_loop_pc, i;

        memcpy(vnames[0], first_name, flen + 1U);
        vlens[0] = flen;
        while (lp_match(P, LZ_TK_COMMA)) {
            if (P->cur.kind != LZ_TK_IDENT) {
                lp_error(P, "expected variable name in generic for");
                break;
            }
            if (nvars < 16U) {
                size_t l = (P->cur.len < 63U) ? P->cur.len : 63U;
                memcpy(vnames[nvars], P->cur.str, l);
                vnames[nvars][l] = '\0';
                vlens[nvars] = l;
                nvars++;
            }
            lp_advance(P);
        }
        lp_expect(P, LZ_TK_IN, "expected 'in' in generic for");
        (void)lp_add_local(P, "(for gen)", 9U);
        (void)lp_add_local(P, "(for state)", 11U);
        (void)lp_add_local(P, "(for ctrl)", 10U);
        lp_parse_expr_list_into(P, base, 3U);
        P->fs->free_reg = base + 3U;
        lp_expect(P, LZ_TK_DO, "expected 'do' in generic for");
        for (i = 0U; i < nvars; i++) {
            (void)lp_add_local(P, vnames[i], vlens[i]);
        }

        jmp_to_call = lp_emit(P, LZ_ENC_ASBX(LZ_OP_JMP, 0U, 0));
        body_pc = P->fs->proto->code_len;
        lp_enter_scope(P);
        lp_parse_block(P);
        lp_leave_scope(P);
        lp_expect(P, LZ_TK_END, "expected 'end' to close generic for");
        lp_patch_jmp(P, jmp_to_call, P->fs->proto->code_len);
        (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_TFORCALL, base, 0U, nvars));
        tfor_loop_pc = lp_emit(P, LZ_ENC_ASBX(LZ_OP_TFORLOOP, base + 2U, 0));
        lp_patch_jmp(P, tfor_loop_pc, body_pc);
    }

    lp_leave_scope(P);
    P->fs->loop = loop.prev;
    lp_patch_breaks(P, &loop, P->fs->proto->code_len);
}

static void lp_parse_local(lz_parser_t *P) {
    lp_advance(P); /* 'local' */
    if (lp_match(P, LZ_TK_FUNCTION)) {
        utility_u32_t reg;
        if (P->cur.kind != LZ_TK_IDENT) {
            lp_error(P, "expected function name after 'local function'");
            return;
        }
        reg = lp_add_local(P, P->cur.str, P->cur.len);
        lp_advance(P);
        lp_parse_func_body(P, reg, 0);
        return;
    }

    {
        char names[LZ_MAX_LHS][64];
        size_t lens[LZ_MAX_LHS];
        utility_u32_t nvars = 0U;
        utility_u32_t first_reg = P->fs->free_reg;
        utility_u32_t i;

        for (;;) {
            if (P->cur.kind != LZ_TK_IDENT) {
                lp_error(P, "expected variable name in local declaration");
                return;
            }
            if (nvars < LZ_MAX_LHS) {
                size_t l = (P->cur.len < 63U) ? P->cur.len : 63U;
                memcpy(names[nvars], P->cur.str, l);
                names[nvars][l] = '\0';
                lens[nvars] = l;
                nvars++;
            }
            lp_advance(P);
            if (!lp_match(P, LZ_TK_COMMA)) break;
        }

        if (lp_match(P, LZ_TK_ASSIGN)) {
            lp_parse_expr_list_into(P, first_reg, nvars);
        } else {
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_LOADNIL, first_reg, nvars - 1U, 0U));
        }

        P->fs->free_reg = first_reg;
        for (i = 0U; i < nvars; i++) {
            (void)lp_add_local(P, names[i], lens[i]);
        }
    }
}

static void lp_parse_function_stmt(lz_parser_t *P) {
    utility_u32_t saved_free = P->fs->free_reg;
    lz_lhs_t lhs;
    int has_self = 0;
    utility_u32_t reg = 0U;
    int up;
    char name[64];
    size_t nlen;

    lp_advance(P); /* 'function' */
    if (P->cur.kind != LZ_TK_IDENT) {
        lp_error(P, "expected function name");
        return;
    }
    nlen = (P->cur.len < 63U) ? P->cur.len : 63U;
    memcpy(name, P->cur.str, nlen);
    name[nlen] = '\0';
    lp_advance(P);

    if (P->cur.kind != LZ_TK_DOT && P->cur.kind != LZ_TK_COLON) {
        utility_u32_t fn_reg;
        if (lp_find_local(P->fs, name, &reg) >= 0) {
            lhs.kind = LZ_LHS_LOCAL;
            lhs.reg = reg;
        } else if ((up = lp_resolve_upval(P, P->fs, name)) >= 0) {
            lhs.kind = LZ_LHS_UPVAL;
            lhs.reg = (utility_u32_t)up;
        } else {
            lhs.kind = LZ_LHS_GLOBAL;
            lhs.reg = lp_const_str(P, name, nlen);
        }
        fn_reg = lp_alloc_reg(P);
        lp_parse_func_body(P, fn_reg, 0);
        lp_emit_store_lhs(P, &lhs, fn_reg);
        P->fs->free_reg = saved_free;
        return;
    }

    {
        utility_u32_t tbl_reg = lp_alloc_reg(P);
        utility_u32_t key_reg = 0U;
        utility_u32_t fn_reg;
        if (lp_find_local(P->fs, name, &reg) >= 0) {
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_MOVE, tbl_reg, reg, 0U));
        } else if ((up = lp_resolve_upval(P, P->fs, name)) >= 0) {
            (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_GETUPVAL, tbl_reg, (utility_u32_t)up, 0U));
        } else {
            (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_GETGLOBAL, tbl_reg, lp_const_str(P, name, nlen)));
        }

        while (P->cur.kind == LZ_TK_DOT || P->cur.kind == LZ_TK_COLON) {
            int is_colon = (P->cur.kind == LZ_TK_COLON);
            utility_u32_t kidx;
            lp_advance(P);
            if (P->cur.kind != LZ_TK_IDENT) {
                lp_error(P, "expected field/method name");
                return;
            }
            kidx = lp_const_str(P, P->cur.str, P->cur.len);
            lp_advance(P);
            key_reg = lp_alloc_reg(P);
            (void)lp_emit(P, LZ_ENC_ABX(LZ_OP_LOADK, key_reg, kidx));
            if (is_colon) {
                has_self = 1;
                break;
            }
            if (P->cur.kind == LZ_TK_DOT || P->cur.kind == LZ_TK_COLON) {
                (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_GETTABLE, tbl_reg, tbl_reg, key_reg));
                P->fs->free_reg = tbl_reg + 1U;
            }
        }
        fn_reg = lp_alloc_reg(P);
        lp_parse_func_body(P, fn_reg, has_self);
        (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_SETTABLE, tbl_reg, key_reg, fn_reg));
        P->fs->free_reg = saved_free;
    }
}

static void lp_parse_return(lz_parser_t *P) {
    utility_u32_t saved_free = P->fs->free_reg;
    lp_advance(P); /* 'return' */
    if (lp_is_block_follow(P->cur.kind) || P->cur.kind == LZ_TK_SEMI) {
        (void)lp_match(P, LZ_TK_SEMI);
        (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_RETURN, 0U, 1U, 0U));
        return;
    }
    {
        utility_u32_t base = saved_free;
        utility_u32_t n = 0U;
        int last_mult = 0;
        for (;;) {
            utility_u32_t r = base + n;
            P->fs->free_reg = r + 1U;
            if (P->fs->free_reg > P->fs->proto->max_regs) P->fs->proto->max_regs = P->fs->free_reg;
            last_mult = lp_parse_expr_to(P, r, 1);
            n++;
            if (lp_match(P, LZ_TK_COMMA)) {
                if (last_mult && P->fs->proto->code_len > 0U) {
                    utility_u32_t last = P->fs->proto->code[P->fs->proto->code_len - 1U];
                    if (LZ_GET_OP(last) == LZ_OP_CALL && LZ_GET_C(last) == 0U) {
                        P->fs->proto->code[P->fs->proto->code_len - 1U] =
                            LZ_ENC_ABC(LZ_OP_CALL, LZ_GET_A(last), LZ_GET_B(last), 2U);
                    } else if (LZ_GET_OP(last) == LZ_OP_VARARG && LZ_GET_B(last) == 0U) {
                        P->fs->proto->code[P->fs->proto->code_len - 1U] =
                            LZ_ENC_ABC(LZ_OP_VARARG, LZ_GET_A(last), 2U, 0U);
                    }
                }
                last_mult = 0;
            } else {
                break;
            }
        }
        (void)lp_match(P, LZ_TK_SEMI);
        (void)lp_emit(P, LZ_ENC_ABC(LZ_OP_RETURN, base, last_mult ? 0U : (n + 1U), 0U));
        P->fs->free_reg = saved_free;
    }
}

static void lp_parse_expr_stmt(lz_parser_t *P) {
    utility_u32_t saved_free = P->fs->free_reg;
    lz_lhs_t lhss[LZ_MAX_LHS];
    utility_u32_t nlhs = 0U;
    int was_call = 0;
    utility_u32_t first_tmp = lp_alloc_reg(P);

    (void)lp_parse_suffixed(P, first_tmp, 0, &lhss[0], &was_call);
    if (was_call && P->cur.kind != LZ_TK_COMMA && P->cur.kind != LZ_TK_ASSIGN) {
        P->fs->free_reg = saved_free;
        return;
    }
    nlhs = 1U;
    while (lp_match(P, LZ_TK_COMMA)) {
        utility_u32_t t = lp_alloc_reg(P);
        int wc = 0;
        if (nlhs >= LZ_MAX_LHS) {
            lp_error(P, "too many targets in assignment");
            return;
        }
        (void)lp_parse_suffixed(P, t, 0, &lhss[nlhs], &wc);
        if (wc) {
            lp_error(P, "function call is not assignable");
            return;
        }
        nlhs++;
    }
    lp_expect(P, LZ_TK_ASSIGN, "expected '=' in assignment");
    {
        utility_u32_t rhs_base = P->fs->free_reg;
        int i;
        lp_reserve_regs(P, nlhs);
        lp_parse_expr_list_into(P, rhs_base, nlhs);
        for (i = (int)nlhs - 1; i >= 0; i--) {
            lp_emit_store_lhs(P, &lhss[i], rhs_base + (utility_u32_t)i);
        }
    }
    P->fs->free_reg = saved_free;
}

static void lp_parse_stmt(lz_parser_t *P) {
    if (++P->depth > LZ_MAX_PARSE_DEPTH) {
        lp_error(P, "statement nesting depth exceeded");
        P->depth--;
        return;
    }
    switch (P->cur.kind) {
        case LZ_TK_SEMI:
            lp_advance(P);
            break;
        case LZ_TK_IF:
            lp_parse_if(P);
            break;
        case LZ_TK_WHILE:
            lp_parse_while(P);
            break;
        case LZ_TK_REPEAT:
            lp_parse_repeat(P);
            break;
        case LZ_TK_FOR:
            lp_parse_for(P);
            break;
        case LZ_TK_DO:
            lp_advance(P);
            lp_enter_scope(P);
            lp_parse_block(P);
            lp_leave_scope(P);
            lp_expect(P, LZ_TK_END, "expected 'end' to close 'do'");
            break;
        case LZ_TK_LOCAL:
            lp_parse_local(P);
            break;
        case LZ_TK_FUNCTION:
            lp_parse_function_stmt(P);
            break;
        case LZ_TK_RETURN:
            lp_parse_return(P);
            break;
        case LZ_TK_BREAK:
            lp_advance(P);
            if (!P->fs->loop) {
                lp_error(P, "'break' outside loop");
            } else if (P->fs->loop->break_count < LZ_MAX_BREAKS) {
                P->fs->loop->break_pcs[P->fs->loop->break_count++] =
                    lp_emit(P, LZ_ENC_ASBX(LZ_OP_JMP, 0U, 0));
            }
            break;
        default:
            lp_parse_expr_stmt(P);
            break;
    }
    P->depth--;
}

static void lp_parse_block(lz_parser_t *P) {
    while (!P->had_err && !lp_is_block_follow(P->cur.kind)) {
        if (P->cur.kind == LZ_TK_RETURN) {
            lp_parse_return(P);
            break;
        }
        lp_parse_stmt(P);
    }
}

luaz_status_t luaz_compile_chunk(
    const char *src,
    size_t src_len,
    const char *chunk_name,
    luaz_proto_t **out_root,
    char *err_buf,
    size_t err_cap
) {
    lz_parser_t P;
    lz_func_state_t root_fs;
    luaz_proto_t *pr;

    (void)chunk_name;
    if (!src || !out_root) return LUAZ_ERR_INVALID;
    *out_root = NULL;

    pr = (luaz_proto_t *)calloc(1U, sizeof(luaz_proto_t));
    if (!pr) return LUAZ_ERR_OOM;
    pr->is_vararg = 1;

    memset(&P, 0, sizeof(P));
    memset(&root_fs, 0, sizeof(root_fs));
    root_fs.proto = pr;
    P.fs = &root_fs;

    luaz_lexer_init(&P.lex, src, src_len);
    lp_advance(&P);
    lp_parse_block(&P);
    if (!P.had_err && P.cur.kind != LZ_TK_EOF) {
        lp_error(&P, "unexpected token at end of chunk");
    }
    if (!P.had_err) {
        (void)lp_emit(&P, LZ_ENC_ABC(LZ_OP_RETURN, 0U, 1U, 0U));
    }

    luaz_tok_free(&P.cur);
    if (P.has_peek) luaz_tok_free(&P.peek);

    if (P.had_err) {
        if (err_buf && err_cap > 0U) {
            size_t n = strlen(P.err_msg);
            if (n >= err_cap) n = err_cap - 1U;
            memcpy(err_buf, P.err_msg, n);
            err_buf[n] = '\0';
        }
        luaz_proto_destroy(pr);
        return LUAZ_ERR_SYNTAX;
    }

    *out_root = pr;
    return LUAZ_OK;
}
