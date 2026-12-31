/******************************************************************************
- Filename:    utility_expression.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Zero-Heap Pratt Integer Expression Parser and
               Evaluator (Pure ANSI C89, Zero I/O, Zero <ctype.h>, Zero Heap,
               Zero -lm, Zero Signed-Overflow/Shift UB).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_expression.h"
#include "utility_lexer.h"

/* Compile-time ABI sanity check (portable minimum + exact 64-bit field sizes) */
UTILITY_STATIC_ASSERT(sizeof(utility_expr_result_t) >= 24U, expr_result_size_min_24);

/* --- Pure C89 64-bit / 32-bit Boundary Constants (Zero LL/ULL Literals) --- */
#define EXPR_U64_ZERO      UTILITY_U64_C(0x00000000U, 0x00000000U)
#define EXPR_U64_ONE       UTILITY_U64_C(0x00000000U, 0x00000001U)
#define EXPR_U64_MAX       UTILITY_U64_C(0xFFFFFFFFU, 0xFFFFFFFFU)
#define EXPR_I64_MAX_U     UTILITY_U64_C(0x7FFFFFFFU, 0xFFFFFFFFU)
#define EXPR_I64_MIN_MAG_U UTILITY_U64_C(0x80000000U, 0x00000000U)
#define EXPR_U32_MASK_U64  UTILITY_U64_C(0x00000000U, 0xFFFFFFFFU)
#define EXPR_U32_SIGN_BIT  ((utility_u32_t)0x80000000U)
#define EXPR_U32_ALL_ONES  ((utility_u32_t)0xFFFFFFFFU)
#define EXPR_I32_MAX_U32   ((utility_u32_t)0x7FFFFFFFU)

/* --- Pratt Binding Powers (strict `while (lbp > min_bp)` loop) --- */
#define EXPR_BP_NONE        0
#define EXPR_BP_TERNARY_RBP 9
#define EXPR_BP_TERNARY     10
#define EXPR_BP_LOG_OR      20
#define EXPR_BP_LOG_AND     30
#define EXPR_BP_BIT_OR      40
#define EXPR_BP_BIT_XOR     50
#define EXPR_BP_BIT_AND     60
#define EXPR_BP_EQ          70
#define EXPR_BP_REL         80
#define EXPR_BP_SHIFT       90
#define EXPR_BP_ADD         100
#define EXPR_BP_MUL         110
#define EXPR_BP_UNARY       120
#define EXPR_BP_EXP         130

/* --- Internal Operator Classification --- */
typedef enum {
    EXPR_OP_NONE = 0,
    EXPR_OP_EXP = 1,
    EXPR_OP_MUL = 2,
    EXPR_OP_DIV = 3,
    EXPR_OP_MOD = 4,
    EXPR_OP_ADD = 5,
    EXPR_OP_SUB = 6,
    EXPR_OP_SHL = 7,
    EXPR_OP_SHR = 8,
    EXPR_OP_LT = 9,
    EXPR_OP_LE = 10,
    EXPR_OP_GT = 11,
    EXPR_OP_GE = 12,
    EXPR_OP_EQ = 13,
    EXPR_OP_NE = 14,
    EXPR_OP_LEGACY_EQ = 15,
    EXPR_OP_BIT_AND = 16,
    EXPR_OP_BIT_XOR = 17,
    EXPR_OP_BIT_OR = 18,
    EXPR_OP_LOG_AND = 19,
    EXPR_OP_LOG_OR = 20,
    EXPR_OP_TERNARY = 21,
    EXPR_OP_UNSUPPORTED = 22
} expr_infix_op_t;

typedef struct {
    utility_lexer_t    lex;
    utility_expr_cfg_t cfg;
    utility_diag_t    *diag;
    size_t             depth;
    size_t             max_depth;
    utility_u32_t      warn_flags;
} expr_parser_t;

/* ============================================================================
 * Portable Bit-Conversion & Diagnostic Helpers (Zero UB, Zero stdio)
 * ============================================================================ */

static utility_i64_t expr_u64_to_i64_bits(utility_u64_t u) {
    if (u <= EXPR_I64_MAX_U) {
        return (utility_i64_t)u;
    }
    /* Portable branch-based two's-complement conversion; ~u <= INT64_MAX */
    return -(utility_i64_t)(~u) - (utility_i64_t)1;
}

static utility_i64_t expr_u32_to_i64_sext(utility_u32_t u32) {
    if (u32 <= EXPR_I32_MAX_U32) {
        return (utility_i64_t)u32;
    }
    return -(utility_i64_t)((utility_u32_t)(~u32)) - (utility_i64_t)1;
}

static utility_error_t expr_fail(
    utility_diag_t *diag,
    utility_error_t code,
    size_t line,
    size_t col,
    size_t offset,
    const char *msg
) {
    utility_diag_set(diag, code, line, col, offset, msg);
    return code;
}

static utility_error_t expr_fail_tok(
    utility_diag_t *diag,
    utility_error_t code,
    const utility_token_t *tok,
    const char *msg
) {
    if (tok != NULL) {
        return expr_fail(diag, code, tok->line, tok->col, tok->offset, msg);
    }
    return expr_fail(diag, code, 1U, 1U, 0U, msg);
}

static int expr_tok_op_is_1(const utility_token_t *tok, char c0) {
    return (tok->kind == UTILITY_TOK_OP &&
            tok->lexeme.len == 1U &&
            tok->lexeme.data != NULL &&
            tok->lexeme.data[0] == c0) ? 1 : 0;
}

static int expr_tok_op_is_2(const utility_token_t *tok, char c0, char c1) {
    return (tok->kind == UTILITY_TOK_OP &&
            tok->lexeme.len == 2U &&
            tok->lexeme.data != NULL &&
            tok->lexeme.data[0] == c0 &&
            tok->lexeme.data[1] == c1) ? 1 : 0;
}

static utility_error_t expr_enter_depth(
    expr_parser_t *p,
    const utility_token_t *tok
) {
    if (p->depth >= p->max_depth) {
        return expr_fail_tok(p->diag, UTILITY_ERR_SEC_BOMB_CAP, tok,
                             "expression nesting depth cap exceeded");
    }
    p->depth += 1U;
    return UTILITY_SUCCESS;
}

static utility_error_t expr_lex_peek(expr_parser_t *p, utility_token_t *out) {
    return utility_lexer_peek(&p->lex, out, p->diag);
}

static utility_error_t expr_lex_next(expr_parser_t *p, utility_token_t *out) {
    return utility_lexer_next(&p->lex, out, p->diag);
}

/* ============================================================================
 * Literal Parsing (Decimal, Octal, Hex + Strict C89 Suffix Validation)
 * ============================================================================ */

static int expr_hex_val(unsigned char c) {
    if (c >= (unsigned char)'0' && c <= (unsigned char)'9') {
        return (int)(c - (unsigned char)'0');
    }
    if (c >= (unsigned char)'a' && c <= (unsigned char)'f') {
        return 10 + (int)(c - (unsigned char)'a');
    }
    if (c >= (unsigned char)'A' && c <= (unsigned char)'F') {
        return 10 + (int)(c - (unsigned char)'A');
    }
    return -1;
}

static int expr_is_c89_unsigned_suffix(const char *s, size_t rem) {
    if (rem == 0U) {
        return 1;
    }
    if (rem == 1U) {
        unsigned char c0 = (unsigned char)s[0];
        return (c0 == (unsigned char)'u' || c0 == (unsigned char)'U' ||
                c0 == (unsigned char)'l' || c0 == (unsigned char)'L') ? 1 : 0;
    }
    if (rem == 2U) {
        unsigned char c0 = (unsigned char)s[0];
        unsigned char c1 = (unsigned char)s[1];
        int c0_u = (c0 == (unsigned char)'u' || c0 == (unsigned char)'U') ? 1 : 0;
        int c0_l = (c0 == (unsigned char)'l' || c0 == (unsigned char)'L') ? 1 : 0;
        int c1_u = (c1 == (unsigned char)'u' || c1 == (unsigned char)'U') ? 1 : 0;
        int c1_l = (c1 == (unsigned char)'l' || c1 == (unsigned char)'L') ? 1 : 0;
        /* Accepts only ul, uL, Ul, UL, lu, lU, Lu, LU (rejects ll, LL, uu, UU) */
        return ((c0_u && c1_l) || (c0_l && c1_u)) ? 1 : 0;
    }
    return 0;
}

static utility_error_t expr_parse_number(
    expr_parser_t *p,
    const utility_token_t *tok,
    int evaluate,
    int allow_i64_min_mag,
    utility_u64_t *out_val,
    int *out_is_i64_min
) {
    const char *data = tok->lexeme.data;
    size_t len = tok->lexeme.len;
    size_t idx = 0U;
    utility_u64_t acc = EXPR_U64_ZERO;
    int u64_overflow = 0;

    if (out_is_i64_min != NULL) {
        *out_is_i64_min = 0;
    }
    if (data == NULL || len == 0U) {
        return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, tok,
                             "empty numeric literal");
    }

    if (len >= 2U && data[0] == '0' && (data[1] == 'x' || data[1] == 'X')) {
        /* Hexadecimal: consume all hex digits first so 0x1f is never confused with 'f' suffix */
        size_t digit_count = 0U;
        idx = 2U;
        while (idx < len) {
            int hv = expr_hex_val((unsigned char)data[idx]);
            if (hv < 0) {
                break;
            }
            if (!u64_overflow) {
                if (acc > (EXPR_U64_MAX >> 4)) {
                    u64_overflow = 1;
                } else {
                    acc = (acc << 4) | (utility_u64_t)((unsigned int)hv);
                }
            }
            digit_count += 1U;
            idx += 1U;
        }
        if (digit_count == 0U) {
            return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, tok,
                                 "malformed hexadecimal literal");
        }
    } else if (data[0] == '0') {
        /* Octal (including literal "0") */
        idx = 1U;
        while (idx < len) {
            unsigned char c = (unsigned char)data[idx];
            if (c >= (unsigned char)'0' && c <= (unsigned char)'7') {
                unsigned int dv = (unsigned int)(c - (unsigned char)'0');
                if (!u64_overflow) {
                    if (acc > (EXPR_U64_MAX >> 3)) {
                        u64_overflow = 1;
                    } else {
                        acc = (acc << 3) | (utility_u64_t)dv;
                    }
                }
                idx += 1U;
            } else if (c == (unsigned char)'8' || c == (unsigned char)'9') {
                return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, tok,
                                     "invalid digit in octal literal");
            } else {
                break;
            }
        }
    } else if ((unsigned char)data[0] >= (unsigned char)'1' &&
               (unsigned char)data[0] <= (unsigned char)'9') {
        /* Decimal */
        while (idx < len) {
            unsigned char c = (unsigned char)data[idx];
            if (c >= (unsigned char)'0' && c <= (unsigned char)'9') {
                utility_u64_t dv = (utility_u64_t)((unsigned int)(c - (unsigned char)'0'));
                if (!u64_overflow) {
                    if (acc > ((EXPR_U64_MAX - dv) / (utility_u64_t)10U)) {
                        u64_overflow = 1;
                    } else {
                        acc = acc * (utility_u64_t)10U + dv;
                    }
                }
                idx += 1U;
            } else {
                break;
            }
        }
    } else {
        return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, tok,
                             "invalid numeric literal");
    }

    /* Validate trailing suffix bytes (ALWAYS enforced, even in dead branches) */
    if (idx < len) {
        size_t rem = len - idx;
        if (p->cfg.mode != UTILITY_EXPR_WRAP64_UNSIGNED) {
            return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, tok,
                                 "invalid numeric literal or disallowed suffix");
        }
        if (!expr_is_c89_unsigned_suffix(data + idx, rem)) {
            return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, tok,
                                 "invalid C89 integer literal suffix");
        }
    }

    if (evaluate == 0) {
        *out_val = EXPR_U64_ZERO;
        return UTILITY_SUCCESS;
    }

    if (u64_overflow != 0) {
        return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, tok,
                             "integer literal overflow");
    }

    if (p->cfg.mode == UTILITY_EXPR_CHECKED64) {
        if (acc <= EXPR_I64_MAX_U) {
            *out_val = acc;
            return UTILITY_SUCCESS;
        }
        if (allow_i64_min_mag != 0 && acc == EXPR_I64_MIN_MAG_U) {
            *out_val = EXPR_I64_MIN_MAG_U;
            if (out_is_i64_min != NULL) {
                *out_is_i64_min = 1;
            }
            return UTILITY_SUCCESS;
        }
        return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, tok,
                             "integer literal exceeds signed 64-bit range");
    }

    if (p->cfg.mode == UTILITY_EXPR_WRAP32) {
        if (acc > EXPR_U32_MASK_U64) {
            return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, tok,
                                 "integer literal exceeds 32-bit range");
        }
        *out_val = acc & EXPR_U32_MASK_U64;
        return UTILITY_SUCCESS;
    }

    /* UTILITY_EXPR_WRAP64_UNSIGNED */
    *out_val = acc;
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * UBSan-Proof Unsigned-Backed Arithmetic Kernels (Zero Signed UB)
 * ============================================================================ */

static utility_error_t expr_checked_add_u64(
    utility_u64_t a,
    utility_u64_t b,
    utility_u64_t *out
) {
    utility_u64_t r = a + b;
    if ((((a ^ r) & (b ^ r)) & EXPR_I64_MIN_MAG_U) != EXPR_U64_ZERO) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }
    *out = r;
    return UTILITY_SUCCESS;
}

static utility_error_t expr_checked_sub_u64(
    utility_u64_t a,
    utility_u64_t b,
    utility_u64_t *out
) {
    utility_u64_t r = a - b;
    if ((((a ^ b) & (a ^ r)) & EXPR_I64_MIN_MAG_U) != EXPR_U64_ZERO) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }
    *out = r;
    return UTILITY_SUCCESS;
}

static utility_error_t expr_checked_mul_u64(
    utility_u64_t a,
    utility_u64_t b,
    utility_u64_t *out
) {
    int neg_a = (a >= EXPR_I64_MIN_MAG_U) ? 1 : 0;
    int neg_b = (b >= EXPR_I64_MIN_MAG_U) ? 1 : 0;
    utility_u64_t ma = neg_a ? ((~a) + EXPR_U64_ONE) : a;
    utility_u64_t mb = neg_b ? ((~b) + EXPR_U64_ONE) : b;
    int neg_res = (neg_a != neg_b) ? 1 : 0;
    utility_u64_t limit;
    utility_u64_t mag;

    if (ma == EXPR_U64_ZERO || mb == EXPR_U64_ZERO) {
        *out = EXPR_U64_ZERO;
        return UTILITY_SUCCESS;
    }

    /* Permit exact 0x8000000000000000 when result sign is negative (INT64_MIN) */
    limit = neg_res ? EXPR_I64_MIN_MAG_U : EXPR_I64_MAX_U;
    if (ma > (limit / mb)) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }
    mag = ma * mb;
    *out = neg_res ? ((~mag) + EXPR_U64_ONE) : mag;
    return UTILITY_SUCCESS;
}

static utility_error_t expr_checked_divmod_u64(
    utility_u64_t a,
    utility_u64_t b,
    int is_mod,
    utility_u64_t *out
) {
    int neg_a;
    int neg_b;
    utility_u64_t ma;
    utility_u64_t mb;
    utility_u64_t q;
    utility_u64_t r;

    if (b == EXPR_U64_ZERO) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }
    /*
     * Reject both INT64_MIN / -1 and INT64_MIN % -1 with UTILITY_ERR_SEC_OVERFLOW
     * to guard against x86_64 idiv traps (even though mathematical remainder is 0).
     */
    if (a == EXPR_I64_MIN_MAG_U && b == EXPR_U64_MAX) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }

    neg_a = (a >= EXPR_I64_MIN_MAG_U) ? 1 : 0;
    neg_b = (b >= EXPR_I64_MIN_MAG_U) ? 1 : 0;
    ma = neg_a ? ((~a) + EXPR_U64_ONE) : a;
    mb = neg_b ? ((~b) + EXPR_U64_ONE) : b;

    if (!is_mod) {
        q = ma / mb;
        *out = (neg_a != neg_b && q != EXPR_U64_ZERO) ? ((~q) + EXPR_U64_ONE) : q;
    } else {
        r = ma % mb;
        *out = (neg_a && r != EXPR_U64_ZERO) ? ((~r) + EXPR_U64_ONE) : r;
    }
    return UTILITY_SUCCESS;
}

static utility_error_t expr_wrap32_divmod(
    utility_u32_t a,
    utility_u32_t b,
    int is_mod,
    utility_u32_t *out
) {
    int neg_a;
    int neg_b;
    utility_u32_t ma;
    utility_u32_t mb;
    utility_u32_t q;
    utility_u32_t r;

    if (b == (utility_u32_t)0U) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }
    /* Explicit WRAP32 contract: INT32_MIN / -1 -> INT32_MIN, INT32_MIN % -1 -> 0 */
    if (a == EXPR_U32_SIGN_BIT && b == EXPR_U32_ALL_ONES) {
        *out = is_mod ? (utility_u32_t)0U : EXPR_U32_SIGN_BIT;
        return UTILITY_SUCCESS;
    }

    neg_a = (a >= EXPR_U32_SIGN_BIT) ? 1 : 0;
    neg_b = (b >= EXPR_U32_SIGN_BIT) ? 1 : 0;
    ma = neg_a ? (utility_u32_t)((~a) + (utility_u32_t)1U) : a;
    mb = neg_b ? (utility_u32_t)((~b) + (utility_u32_t)1U) : b;

    if (!is_mod) {
        q = ma / mb;
        *out = (neg_a != neg_b && q != (utility_u32_t)0U)
             ? (utility_u32_t)((~q) + (utility_u32_t)1U) : q;
    } else {
        r = ma % mb;
        *out = (neg_a && r != (utility_u32_t)0U)
             ? (utility_u32_t)((~r) + (utility_u32_t)1U) : r;
    }
    return UTILITY_SUCCESS;
}

static int expr_cmp_signed_u64(utility_u64_t a, utility_u64_t b) {
    /* Flip MSB to map two's-complement signed order onto unsigned order */
    utility_u64_t oa = a ^ EXPR_I64_MIN_MAG_U;
    utility_u64_t ob = b ^ EXPR_I64_MIN_MAG_U;
    if (oa < ob) { return -1; }
    if (oa > ob) { return 1; }
    return 0;
}

static int expr_cmp_signed_u32(utility_u32_t a, utility_u32_t b) {
    utility_u32_t oa = a ^ EXPR_U32_SIGN_BIT;
    utility_u32_t ob = b ^ EXPR_U32_SIGN_BIT;
    if (oa < ob) { return -1; }
    if (oa > ob) { return 1; }
    return 0;
}

static utility_error_t expr_eval_pow(
    expr_parser_t *p,
    utility_u64_t base,
    utility_u64_t exp_bits,
    const utility_token_t *op_tok,
    utility_u64_t *out
) {
    if (p->cfg.mode == UTILITY_EXPR_WRAP64_UNSIGNED) {
        return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, op_tok,
                             "exponentiation operator '**' not permitted in unsigned mode");
    }

    if (p->cfg.mode == UTILITY_EXPR_CHECKED64) {
        utility_u64_t acc;
        utility_u64_t cur;
        utility_u64_t e;
        utility_error_t err;

        /* Validate exp < 0 BEFORE base == 0, 1, -1 fast paths */
        if (exp_bits >= EXPR_I64_MIN_MAG_U) {
            return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok,
                                 "negative exponent in integer exponentiation");
        }
        if (exp_bits == EXPR_U64_ZERO) {
            *out = EXPR_U64_ONE;
            return UTILITY_SUCCESS;
        }
        if (base == EXPR_U64_ZERO) {
            *out = EXPR_U64_ZERO;
            return UTILITY_SUCCESS;
        }
        if (base == EXPR_U64_ONE) {
            *out = EXPR_U64_ONE;
            return UTILITY_SUCCESS;
        }
        if (base == EXPR_U64_MAX) {
            *out = ((exp_bits & EXPR_U64_ONE) != EXPR_U64_ZERO)
                 ? EXPR_U64_MAX : EXPR_U64_ONE;
            return UTILITY_SUCCESS;
        }

        acc = EXPR_U64_ONE;
        cur = base;
        e = exp_bits;
        while (e != EXPR_U64_ZERO) {
            if ((e & EXPR_U64_ONE) != EXPR_U64_ZERO) {
                err = expr_checked_mul_u64(acc, cur, &acc);
                if (err != UTILITY_SUCCESS) {
                    return expr_fail_tok(p->diag, err, op_tok,
                                         "signed 64-bit exponentiation overflow");
                }
            }
            e >>= 1;
            /* Skip final squaring when e == 0 so (-2) ** 63 == INT64_MIN succeeds */
            if (e != EXPR_U64_ZERO) {
                err = expr_checked_mul_u64(cur, cur, &cur);
                if (err != UTILITY_SUCCESS) {
                    return expr_fail_tok(p->diag, err, op_tok,
                                         "signed 64-bit exponentiation overflow");
                }
            }
        }
        *out = acc;
        return UTILITY_SUCCESS;
    }

    /* UTILITY_EXPR_WRAP32 */
    {
        utility_u32_t base32 = (utility_u32_t)(base & EXPR_U32_MASK_U64);
        utility_u32_t exp32 = (utility_u32_t)(exp_bits & EXPR_U32_MASK_U64);
        utility_u32_t acc = (utility_u32_t)1U;
        utility_u32_t cur = base32;
        utility_u32_t e = exp32;

        /* Validate exp < 0 BEFORE base == 0, 1, -1 fast paths */
        if (exp32 >= EXPR_U32_SIGN_BIT) {
            return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok,
                                 "negative exponent in integer exponentiation");
        }
        if (exp32 == (utility_u32_t)0U) {
            *out = EXPR_U64_ONE;
            return UTILITY_SUCCESS;
        }
        if (base32 == (utility_u32_t)0U) {
            *out = EXPR_U64_ZERO;
            return UTILITY_SUCCESS;
        }
        if (base32 == (utility_u32_t)1U) {
            *out = EXPR_U64_ONE;
            return UTILITY_SUCCESS;
        }
        if (base32 == EXPR_U32_ALL_ONES) {
            *out = (utility_u64_t)(((exp32 & (utility_u32_t)1U) != (utility_u32_t)0U)
                                   ? EXPR_U32_ALL_ONES : (utility_u32_t)1U);
            return UTILITY_SUCCESS;
        }

        while (e != (utility_u32_t)0U) {
            if ((e & (utility_u32_t)1U) != (utility_u32_t)0U) {
                acc = (utility_u32_t)(acc * cur);
            }
            e >>= 1;
            if (e != (utility_u32_t)0U) {
                cur = (utility_u32_t)(cur * cur);
            }
        }
        *out = (utility_u64_t)acc;
        return UTILITY_SUCCESS;
    }
}

static utility_error_t expr_eval_binary(
    expr_parser_t *p,
    expr_infix_op_t op,
    utility_u64_t lhs,
    utility_u64_t rhs,
    const utility_token_t *op_tok,
    utility_u64_t *out
) {
    utility_expr_mode_t mode = p->cfg.mode;
    utility_error_t err;

    if (op == EXPR_OP_EXP) {
        return expr_eval_pow(p, lhs, rhs, op_tok, out);
    }

    if (mode == UTILITY_EXPR_CHECKED64) {
        switch (op) {
            case EXPR_OP_MUL:
                err = expr_checked_mul_u64(lhs, rhs, out);
                return (err == UTILITY_SUCCESS) ? UTILITY_SUCCESS
                     : expr_fail_tok(p->diag, err, op_tok, "signed 64-bit multiplication overflow");
            case EXPR_OP_DIV:
                err = expr_checked_divmod_u64(lhs, rhs, 0, out);
                return (err == UTILITY_SUCCESS) ? UTILITY_SUCCESS
                     : expr_fail_tok(p->diag, err, op_tok,
                                     (rhs == EXPR_U64_ZERO) ? "division by zero"
                                                            : "signed 64-bit division overflow");
            case EXPR_OP_MOD:
                err = expr_checked_divmod_u64(lhs, rhs, 1, out);
                return (err == UTILITY_SUCCESS) ? UTILITY_SUCCESS
                     : expr_fail_tok(p->diag, err, op_tok,
                                     (rhs == EXPR_U64_ZERO) ? "modulo by zero"
                                                            : "signed 64-bit modulo overflow");
            case EXPR_OP_ADD:
                err = expr_checked_add_u64(lhs, rhs, out);
                return (err == UTILITY_SUCCESS) ? UTILITY_SUCCESS
                     : expr_fail_tok(p->diag, err, op_tok, "signed 64-bit addition overflow");
            case EXPR_OP_SUB:
                err = expr_checked_sub_u64(lhs, rhs, out);
                return (err == UTILITY_SUCCESS) ? UTILITY_SUCCESS
                     : expr_fail_tok(p->diag, err, op_tok, "signed 64-bit subtraction overflow");
            case EXPR_OP_SHL: {
                unsigned int sh;
                if (rhs >= EXPR_I64_MIN_MAG_U || rhs >= (utility_u64_t)64U) {
                    return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok,
                                         "shift count out of 64-bit range");
                }
                if (lhs >= EXPR_I64_MIN_MAG_U) {
                    return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok,
                                         "left shift of negative value in checked 64-bit mode");
                }
                sh = (unsigned int)rhs;
                if (sh == 0U) {
                    *out = lhs;
                    return UTILITY_SUCCESS;
                }
                if (lhs > (EXPR_I64_MAX_U >> sh)) {
                    return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok,
                                         "signed 64-bit left-shift overflow");
                }
                *out = lhs << sh;
                return UTILITY_SUCCESS;
            }
            case EXPR_OP_SHR: {
                unsigned int sh;
                if (rhs >= EXPR_I64_MIN_MAG_U || rhs >= (utility_u64_t)64U) {
                    return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok,
                                         "shift count out of 64-bit range");
                }
                sh = (unsigned int)rhs;
                /* Guard sh == 0 explicitly before (64U - sh) to avoid shift-by-64 UB */
                if (sh == 0U) {
                    *out = lhs;
                } else if (lhs >= EXPR_I64_MIN_MAG_U) {
                    *out = (lhs >> sh) | (EXPR_U64_MAX << (64U - sh));
                } else {
                    *out = lhs >> sh;
                }
                return UTILITY_SUCCESS;
            }
            case EXPR_OP_LT:
                *out = (expr_cmp_signed_u64(lhs, rhs) < 0) ? EXPR_U64_ONE : EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            case EXPR_OP_LE:
                *out = (expr_cmp_signed_u64(lhs, rhs) <= 0) ? EXPR_U64_ONE : EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            case EXPR_OP_GT:
                *out = (expr_cmp_signed_u64(lhs, rhs) > 0) ? EXPR_U64_ONE : EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            case EXPR_OP_GE:
                *out = (expr_cmp_signed_u64(lhs, rhs) >= 0) ? EXPR_U64_ONE : EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            case EXPR_OP_EQ:
            case EXPR_OP_LEGACY_EQ:
                *out = (lhs == rhs) ? EXPR_U64_ONE : EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            case EXPR_OP_NE:
                *out = (lhs != rhs) ? EXPR_U64_ONE : EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            case EXPR_OP_BIT_AND:
                *out = lhs & rhs;
                return UTILITY_SUCCESS;
            case EXPR_OP_BIT_XOR:
                *out = lhs ^ rhs;
                return UTILITY_SUCCESS;
            case EXPR_OP_BIT_OR:
                *out = lhs | rhs;
                return UTILITY_SUCCESS;
            default:
                return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, op_tok,
                                     "unexpected binary operator");
        }
    }

    if (mode == UTILITY_EXPR_WRAP32) {
        utility_u32_t a = (utility_u32_t)(lhs & EXPR_U32_MASK_U64);
        utility_u32_t b = (utility_u32_t)(rhs & EXPR_U32_MASK_U64);
        utility_u32_t r32 = (utility_u32_t)0U;

        switch (op) {
            case EXPR_OP_MUL:
                *out = (utility_u64_t)((utility_u32_t)(a * b));
                return UTILITY_SUCCESS;
            case EXPR_OP_DIV:
                err = expr_wrap32_divmod(a, b, 0, &r32);
                if (err != UTILITY_SUCCESS) {
                    return expr_fail_tok(p->diag, err, op_tok, "division by zero");
                }
                *out = (utility_u64_t)r32;
                return UTILITY_SUCCESS;
            case EXPR_OP_MOD:
                err = expr_wrap32_divmod(a, b, 1, &r32);
                if (err != UTILITY_SUCCESS) {
                    return expr_fail_tok(p->diag, err, op_tok, "modulo by zero");
                }
                *out = (utility_u64_t)r32;
                return UTILITY_SUCCESS;
            case EXPR_OP_ADD:
                *out = (utility_u64_t)((utility_u32_t)(a + b));
                return UTILITY_SUCCESS;
            case EXPR_OP_SUB:
                *out = (utility_u64_t)((utility_u32_t)(a - b));
                return UTILITY_SUCCESS;
            case EXPR_OP_SHL: {
                unsigned int sh;
                if (b >= EXPR_U32_SIGN_BIT || b >= (utility_u32_t)32U) {
                    return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok,
                                         "shift count out of 32-bit range");
                }
                sh = (unsigned int)b;
                *out = (sh == 0U) ? (utility_u64_t)a : (utility_u64_t)((utility_u32_t)(a << sh));
                return UTILITY_SUCCESS;
            }
            case EXPR_OP_SHR: {
                unsigned int sh;
                if (b >= EXPR_U32_SIGN_BIT || b >= (utility_u32_t)32U) {
                    return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok,
                                         "shift count out of 32-bit range");
                }
                sh = (unsigned int)b;
                /* Guard sh == 0 explicitly before (32U - sh) to avoid shift-by-32 UB */
                if (sh == 0U) {
                    *out = (utility_u64_t)a;
                } else if (a >= EXPR_U32_SIGN_BIT) {
                    *out = (utility_u64_t)((utility_u32_t)((a >> sh) | (EXPR_U32_ALL_ONES << (32U - sh))));
                } else {
                    *out = (utility_u64_t)(a >> sh);
                }
                return UTILITY_SUCCESS;
            }
            case EXPR_OP_LT:
                *out = (expr_cmp_signed_u32(a, b) < 0) ? EXPR_U64_ONE : EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            case EXPR_OP_LE:
                *out = (expr_cmp_signed_u32(a, b) <= 0) ? EXPR_U64_ONE : EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            case EXPR_OP_GT:
                *out = (expr_cmp_signed_u32(a, b) > 0) ? EXPR_U64_ONE : EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            case EXPR_OP_GE:
                *out = (expr_cmp_signed_u32(a, b) >= 0) ? EXPR_U64_ONE : EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            case EXPR_OP_EQ:
            case EXPR_OP_LEGACY_EQ:
                *out = (a == b) ? EXPR_U64_ONE : EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            case EXPR_OP_NE:
                *out = (a != b) ? EXPR_U64_ONE : EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            case EXPR_OP_BIT_AND:
                *out = (utility_u64_t)(a & b);
                return UTILITY_SUCCESS;
            case EXPR_OP_BIT_XOR:
                *out = (utility_u64_t)(a ^ b);
                return UTILITY_SUCCESS;
            case EXPR_OP_BIT_OR:
                *out = (utility_u64_t)(a | b);
                return UTILITY_SUCCESS;
            default:
                return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, op_tok,
                                     "unexpected binary operator");
        }
    }

    /* UTILITY_EXPR_WRAP64_UNSIGNED (pure unsigned modulo-2^64 arithmetic) */
    switch (op) {
        case EXPR_OP_MUL:
            *out = lhs * rhs;
            return UTILITY_SUCCESS;
        case EXPR_OP_DIV:
            if (rhs == EXPR_U64_ZERO) {
                return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok, "division by zero");
            }
            *out = lhs / rhs;
            return UTILITY_SUCCESS;
        case EXPR_OP_MOD:
            if (rhs == EXPR_U64_ZERO) {
                return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok, "modulo by zero");
            }
            *out = lhs % rhs;
            return UTILITY_SUCCESS;
        case EXPR_OP_ADD:
            *out = lhs + rhs;
            return UTILITY_SUCCESS;
        case EXPR_OP_SUB:
            *out = lhs - rhs;
            return UTILITY_SUCCESS;
        case EXPR_OP_SHL:
            if (rhs >= (utility_u64_t)64U) {
                return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok,
                                     "shift count out of 64-bit range");
            }
            *out = (rhs == EXPR_U64_ZERO) ? lhs : (lhs << (unsigned int)rhs);
            return UTILITY_SUCCESS;
        case EXPR_OP_SHR:
            if (rhs >= (utility_u64_t)64U) {
                return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok,
                                     "shift count out of 64-bit range");
            }
            *out = (rhs == EXPR_U64_ZERO) ? lhs : (lhs >> (unsigned int)rhs);
            return UTILITY_SUCCESS;
        case EXPR_OP_LT:
            *out = (lhs < rhs) ? EXPR_U64_ONE : EXPR_U64_ZERO;
            return UTILITY_SUCCESS;
        case EXPR_OP_LE:
            *out = (lhs <= rhs) ? EXPR_U64_ONE : EXPR_U64_ZERO;
            return UTILITY_SUCCESS;
        case EXPR_OP_GT:
            *out = (lhs > rhs) ? EXPR_U64_ONE : EXPR_U64_ZERO;
            return UTILITY_SUCCESS;
        case EXPR_OP_GE:
            *out = (lhs >= rhs) ? EXPR_U64_ONE : EXPR_U64_ZERO;
            return UTILITY_SUCCESS;
        case EXPR_OP_EQ:
        case EXPR_OP_LEGACY_EQ:
            *out = (lhs == rhs) ? EXPR_U64_ONE : EXPR_U64_ZERO;
            return UTILITY_SUCCESS;
        case EXPR_OP_NE:
            *out = (lhs != rhs) ? EXPR_U64_ONE : EXPR_U64_ZERO;
            return UTILITY_SUCCESS;
        case EXPR_OP_BIT_AND:
            *out = lhs & rhs;
            return UTILITY_SUCCESS;
        case EXPR_OP_BIT_XOR:
            *out = lhs ^ rhs;
            return UTILITY_SUCCESS;
        case EXPR_OP_BIT_OR:
            *out = lhs | rhs;
            return UTILITY_SUCCESS;
        default:
            return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, op_tok,
                                 "unexpected binary operator");
    }
}

static utility_error_t expr_eval_unary_neg(
    expr_parser_t *p,
    utility_u64_t val,
    const utility_token_t *op_tok,
    utility_u64_t *out
) {
    if (p->cfg.mode == UTILITY_EXPR_CHECKED64) {
        if (val == EXPR_I64_MIN_MAG_U) {
            return expr_fail_tok(p->diag, UTILITY_ERR_SEC_OVERFLOW, op_tok,
                                 "signed 64-bit unary negation overflow");
        }
        *out = (~val) + EXPR_U64_ONE;
        return UTILITY_SUCCESS;
    }
    if (p->cfg.mode == UTILITY_EXPR_WRAP32) {
        utility_u32_t u32 = (utility_u32_t)(val & EXPR_U32_MASK_U64);
        *out = (utility_u64_t)((utility_u32_t)((~u32) + (utility_u32_t)1U));
        return UTILITY_SUCCESS;
    }
    *out = (~val) + EXPR_U64_ONE;
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * Infix Operator Classification & Pratt Parser
 * ============================================================================ */

static expr_infix_op_t expr_classify_infix(
    const expr_parser_t *p,
    const utility_token_t *tok,
    int *out_lbp,
    int *out_rbp
) {
    *out_lbp = EXPR_BP_NONE;
    *out_rbp = EXPR_BP_NONE;

    if (tok->kind != UTILITY_TOK_OP || tok->lexeme.data == NULL || tok->lexeme.len == 0U) {
        return EXPR_OP_NONE;
    }

    if (tok->lexeme.len == 1U) {
        switch (tok->lexeme.data[0]) {
            case '*': *out_lbp = EXPR_BP_MUL;     *out_rbp = EXPR_BP_MUL;         return EXPR_OP_MUL;
            case '/': *out_lbp = EXPR_BP_MUL;     *out_rbp = EXPR_BP_MUL;         return EXPR_OP_DIV;
            case '%': *out_lbp = EXPR_BP_MUL;     *out_rbp = EXPR_BP_MUL;         return EXPR_OP_MOD;
            case '+': *out_lbp = EXPR_BP_ADD;     *out_rbp = EXPR_BP_ADD;         return EXPR_OP_ADD;
            case '-': *out_lbp = EXPR_BP_ADD;     *out_rbp = EXPR_BP_ADD;         return EXPR_OP_SUB;
            case '<': *out_lbp = EXPR_BP_REL;     *out_rbp = EXPR_BP_REL;         return EXPR_OP_LT;
            case '>': *out_lbp = EXPR_BP_REL;     *out_rbp = EXPR_BP_REL;         return EXPR_OP_GT;
            case '&': *out_lbp = EXPR_BP_BIT_AND; *out_rbp = EXPR_BP_BIT_AND;     return EXPR_OP_BIT_AND;
            case '^': *out_lbp = EXPR_BP_BIT_XOR; *out_rbp = EXPR_BP_BIT_XOR;     return EXPR_OP_BIT_XOR;
            case '|': *out_lbp = EXPR_BP_BIT_OR;  *out_rbp = EXPR_BP_BIT_OR;      return EXPR_OP_BIT_OR;
            case '?': *out_lbp = EXPR_BP_TERNARY; *out_rbp = EXPR_BP_TERNARY_RBP; return EXPR_OP_TERNARY;
            case '=':
                if ((p->cfg.flags & UTILITY_EXPR_FLAG_ALLOW_SINGLE_EQ) != 0U) {
                    *out_lbp = EXPR_BP_EQ;
                    *out_rbp = EXPR_BP_EQ;
                    return EXPR_OP_LEGACY_EQ;
                }
                return EXPR_OP_UNSUPPORTED;
            case ':':
                /* ':' terminates ternary middle branch; never an infix op */
                return EXPR_OP_NONE;
            default:
                return EXPR_OP_UNSUPPORTED;
        }
    }

    if (tok->lexeme.len == 2U) {
        char c0 = tok->lexeme.data[0];
        char c1 = tok->lexeme.data[1];
        if (c0 == '*' && c1 == '*') {
            *out_lbp = EXPR_BP_EXP;
            *out_rbp = EXPR_BP_UNARY;
            return EXPR_OP_EXP;
        }
        if (c0 == '<' && c1 == '<') { *out_lbp = EXPR_BP_SHIFT;   *out_rbp = EXPR_BP_SHIFT;   return EXPR_OP_SHL; }
        if (c0 == '>' && c1 == '>') { *out_lbp = EXPR_BP_SHIFT;   *out_rbp = EXPR_BP_SHIFT;   return EXPR_OP_SHR; }
        if (c0 == '<' && c1 == '=') { *out_lbp = EXPR_BP_REL;     *out_rbp = EXPR_BP_REL;     return EXPR_OP_LE; }
        if (c0 == '>' && c1 == '=') { *out_lbp = EXPR_BP_REL;     *out_rbp = EXPR_BP_REL;     return EXPR_OP_GE; }
        if (c0 == '=' && c1 == '=') { *out_lbp = EXPR_BP_EQ;      *out_rbp = EXPR_BP_EQ;      return EXPR_OP_EQ; }
        if (c0 == '!' && c1 == '=') { *out_lbp = EXPR_BP_EQ;      *out_rbp = EXPR_BP_EQ;      return EXPR_OP_NE; }
        if (c0 == '&' && c1 == '&') { *out_lbp = EXPR_BP_LOG_AND; *out_rbp = EXPR_BP_LOG_AND; return EXPR_OP_LOG_AND; }
        if (c0 == '|' && c1 == '|') { *out_lbp = EXPR_BP_LOG_OR;  *out_rbp = EXPR_BP_LOG_OR;  return EXPR_OP_LOG_OR; }
        /* ++, --, +=, -=, *=, /=, %=, &=, |=, ^= are explicitly unsupported */
        return EXPR_OP_UNSUPPORTED;
    }

    /* 3-char ops (<<=, >>=) are explicitly unsupported */
    return EXPR_OP_UNSUPPORTED;
}

static utility_error_t expr_parse_bp(
    expr_parser_t *p,
    int min_bp,
    int evaluate,
    utility_u64_t *out
);

static utility_error_t expr_parse_infix(
    expr_parser_t *p,
    int min_bp,
    int evaluate,
    utility_u64_t *io_lhs
) {
    utility_u64_t lhs = *io_lhs;

    for (;;) {
        utility_token_t op_tok;
        utility_error_t err;
        int lbp = EXPR_BP_NONE;
        int rbp = EXPR_BP_NONE;
        expr_infix_op_t op;

        err = expr_lex_peek(p, &op_tok);
        if (err != UTILITY_SUCCESS) {
            return err;
        }
        if (op_tok.kind == UTILITY_TOK_EOF || op_tok.kind == UTILITY_TOK_RPAREN) {
            break;
        }
        if (op_tok.kind == UTILITY_TOK_OP && expr_tok_op_is_1(&op_tok, ':')) {
            break;
        }

        op = expr_classify_infix(p, &op_tok, &lbp, &rbp);
        if (op == EXPR_OP_UNSUPPORTED) {
            if (expr_tok_op_is_1(&op_tok, '=')) {
                return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, &op_tok,
                                     "assignment operator '=' not permitted");
            }
            return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, &op_tok,
                                 "unsupported operator in read-only expression");
        }
        if (op == EXPR_OP_NONE) {
            break;
        }

        /* Strict `lbp > min_bp`: left-assoc uses rbp == lbp, right-assoc uses rbp < lbp */
        if (lbp <= min_bp) {
            break;
        }

        /* Consume operator token */
        err = expr_lex_next(p, &op_tok);
        if (err != UTILITY_SUCCESS) {
            return err;
        }

        if (op == EXPR_OP_EXP && p->cfg.mode == UTILITY_EXPR_WRAP64_UNSIGNED) {
            return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, &op_tok,
                                 "exponentiation operator '**' not permitted in unsigned mode");
        }

        if (op == EXPR_OP_LEGACY_EQ) {
            p->warn_flags |= UTILITY_EXPR_WARN_LEGACY_SINGLE_EQ;
        }

        if (op == EXPR_OP_LOG_AND) {
            utility_u64_t rhs = EXPR_U64_ZERO;
            int rhs_eval = (evaluate != 0 && lhs != EXPR_U64_ZERO) ? 1 : 0;
            err = expr_parse_bp(p, rbp, rhs_eval, &rhs);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            if (evaluate != 0) {
                lhs = (lhs != EXPR_U64_ZERO && rhs != EXPR_U64_ZERO)
                    ? EXPR_U64_ONE : EXPR_U64_ZERO;
            }
            continue;
        }

        if (op == EXPR_OP_LOG_OR) {
            utility_u64_t rhs = EXPR_U64_ZERO;
            int rhs_eval = (evaluate != 0 && lhs == EXPR_U64_ZERO) ? 1 : 0;
            err = expr_parse_bp(p, rbp, rhs_eval, &rhs);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            if (evaluate != 0) {
                lhs = (lhs != EXPR_U64_ZERO || rhs != EXPR_U64_ZERO)
                    ? EXPR_U64_ONE : EXPR_U64_ZERO;
            }
            continue;
        }

        if (op == EXPR_OP_TERNARY) {
            utility_u64_t then_val = EXPR_U64_ZERO;
            utility_u64_t else_val = EXPR_U64_ZERO;
            utility_token_t colon_tok;
            int cond = (lhs != EXPR_U64_ZERO) ? 1 : 0;
            int then_eval = (evaluate != 0 && cond != 0) ? 1 : 0;
            int else_eval = (evaluate != 0 && cond == 0) ? 1 : 0;

            err = expr_enter_depth(p, &op_tok);
            if (err != UTILITY_SUCCESS) {
                return err;
            }

            /* Middle branch parsed at min_bp = 0 (allows nested ?: inside middle) */
            err = expr_parse_bp(p, EXPR_BP_NONE, then_eval, &then_val);
            if (err != UTILITY_SUCCESS) {
                p->depth -= 1U;
                return err;
            }

            err = expr_lex_next(p, &colon_tok);
            if (err != UTILITY_SUCCESS) {
                p->depth -= 1U;
                return err;
            }
            if (!expr_tok_op_is_1(&colon_tok, ':')) {
                p->depth -= 1U;
                return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, &colon_tok,
                                     "expected ':' in ternary expression");
            }

            /* Else branch parsed at rbp = 9 (lbp - 1) for right-associative chaining */
            err = expr_parse_bp(p, rbp, else_eval, &else_val);
            p->depth -= 1U;
            if (err != UTILITY_SUCCESS) {
                return err;
            }

            if (evaluate != 0) {
                lhs = cond ? then_val : else_val;
            }
            continue;
        }

        if (op == EXPR_OP_EXP) {
            utility_u64_t rhs = EXPR_U64_ZERO;
            err = expr_enter_depth(p, &op_tok);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            err = expr_parse_bp(p, rbp, evaluate, &rhs);
            p->depth -= 1U;
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            if (evaluate != 0) {
                err = expr_eval_pow(p, lhs, rhs, &op_tok, &lhs);
                if (err != UTILITY_SUCCESS) {
                    return err;
                }
            }
            continue;
        }

        /* Standard left-associative binary operator */
        {
            utility_u64_t rhs = EXPR_U64_ZERO;
            err = expr_parse_bp(p, rbp, evaluate, &rhs);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            if (evaluate != 0) {
                err = expr_eval_binary(p, op, lhs, rhs, &op_tok, &lhs);
                if (err != UTILITY_SUCCESS) {
                    return err;
                }
            }
        }
    }

    *io_lhs = lhs;
    return UTILITY_SUCCESS;
}

static utility_error_t expr_parse_prefix(
    expr_parser_t *p,
    int evaluate,
    utility_u64_t *out
) {
    utility_token_t tok;
    utility_error_t err;

    err = expr_lex_next(p, &tok);
    if (err != UTILITY_SUCCESS) {
        return err;
    }

    if (tok.kind == UTILITY_TOK_NUMBER) {
        return expr_parse_number(p, &tok, evaluate, 0, out, NULL);
    }

    if (tok.kind == UTILITY_TOK_IDENT) {
        utility_i64_t resolved = (utility_i64_t)0;
        if (evaluate == 0) {
            /* Dead-branch policy: skip lookup even if resolve_var == NULL */
            *out = EXPR_U64_ZERO;
            return UTILITY_SUCCESS;
        }
        if (p->cfg.resolve_var == NULL) {
            return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, &tok,
                                 "identifier encountered without variable resolver");
        }
        err = p->cfg.resolve_var(p->cfg.resolve_ctx, tok.lexeme, &resolved);
        if (err != UTILITY_SUCCESS) {
            return expr_fail_tok(p->diag, err, &tok,
                                 "variable resolution failed");
        }
        if (p->cfg.mode == UTILITY_EXPR_WRAP32) {
            *out = (utility_u64_t)((utility_u32_t)((utility_u64_t)resolved & EXPR_U32_MASK_U64));
        } else {
            *out = (utility_u64_t)resolved;
        }
        return UTILITY_SUCCESS;
    }

    if (tok.kind == UTILITY_TOK_LPAREN) {
        utility_token_t close_tok;
        utility_u64_t inner = EXPR_U64_ZERO;

        err = expr_enter_depth(p, &tok);
        if (err != UTILITY_SUCCESS) {
            return err;
        }
        err = expr_parse_bp(p, EXPR_BP_NONE, evaluate, &inner);
        if (err != UTILITY_SUCCESS) {
            p->depth -= 1U;
            return err;
        }
        err = expr_lex_next(p, &close_tok);
        p->depth -= 1U;
        if (err != UTILITY_SUCCESS) {
            return err;
        }
        if (close_tok.kind != UTILITY_TOK_RPAREN) {
            return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, &close_tok,
                                 "expected closing ')'");
        }
        *out = inner;
        return UTILITY_SUCCESS;
    }

    if (tok.kind == UTILITY_TOK_OP) {
        if (expr_tok_op_is_1(&tok, '+')) {
            utility_u64_t operand = EXPR_U64_ZERO;
            err = expr_enter_depth(p, &tok);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            err = expr_parse_bp(p, EXPR_BP_UNARY, evaluate, &operand);
            p->depth -= 1U;
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            *out = operand;
            return UTILITY_SUCCESS;
        }

        if (expr_tok_op_is_1(&tok, '-')) {
            utility_token_t nxt;
            utility_u64_t operand = EXPR_U64_ZERO;

            err = expr_enter_depth(p, &tok);
            if (err != UTILITY_SUCCESS) {
                return err;
            }

            if (p->cfg.mode == UTILITY_EXPR_CHECKED64) {
                err = expr_lex_peek(p, &nxt);
                if (err != UTILITY_SUCCESS) {
                    p->depth -= 1U;
                    return err;
                }
                if (nxt.kind == UTILITY_TOK_NUMBER) {
                    utility_token_t after;
                    int is_pow_next;
                    int is_i64_min = 0;

                    err = expr_lex_next(p, &nxt);
                    if (err != UTILITY_SUCCESS) {
                        p->depth -= 1U;
                        return err;
                    }
                    err = expr_lex_peek(p, &after);
                    if (err != UTILITY_SUCCESS) {
                        p->depth -= 1U;
                        return err;
                    }
                    is_pow_next = expr_tok_op_is_2(&after, '*', '*');

                    /*
                     * Only apply the -INT64_MIN literal shortcut (dec/hex/oct)
                     * when the immediately following token is NOT '**',
                     * preserving `-2 ** 2 == -(2 ** 2) == -4` precedence.
                     */
                    if (!is_pow_next) {
                        err = expr_parse_number(p, &nxt, evaluate, 1, &operand, &is_i64_min);
                        p->depth -= 1U;
                        if (err != UTILITY_SUCCESS) {
                            return err;
                        }
                        if (evaluate == 0) {
                            *out = EXPR_U64_ZERO;
                            return UTILITY_SUCCESS;
                        }
                        if (is_i64_min != 0) {
                            *out = EXPR_I64_MIN_MAG_U;
                            return UTILITY_SUCCESS;
                        }
                        return expr_eval_unary_neg(p, operand, &tok, out);
                    }

                    /* Following token IS '**': parse positive literal, run infix at BP_UNARY, then negate */
                    err = expr_parse_number(p, &nxt, evaluate, 0, &operand, NULL);
                    if (err != UTILITY_SUCCESS) {
                        p->depth -= 1U;
                        return err;
                    }
                    err = expr_parse_infix(p, EXPR_BP_UNARY, evaluate, &operand);
                    p->depth -= 1U;
                    if (err != UTILITY_SUCCESS) {
                        return err;
                    }
                    if (evaluate == 0) {
                        *out = EXPR_U64_ZERO;
                        return UTILITY_SUCCESS;
                    }
                    return expr_eval_unary_neg(p, operand, &tok, out);
                }
            }

            err = expr_parse_bp(p, EXPR_BP_UNARY, evaluate, &operand);
            p->depth -= 1U;
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            if (evaluate == 0) {
                *out = EXPR_U64_ZERO;
                return UTILITY_SUCCESS;
            }
            return expr_eval_unary_neg(p, operand, &tok, out);
        }

        if (expr_tok_op_is_1(&tok, '~')) {
            utility_u64_t operand = EXPR_U64_ZERO;
            err = expr_enter_depth(p, &tok);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            err = expr_parse_bp(p, EXPR_BP_UNARY, evaluate, &operand);
            p->depth -= 1U;
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            if (evaluate != 0) {
                if (p->cfg.mode == UTILITY_EXPR_WRAP32) {
                    utility_u32_t u32 = (utility_u32_t)(operand & EXPR_U32_MASK_U64);
                    *out = (utility_u64_t)((utility_u32_t)(~u32));
                } else {
                    *out = ~operand;
                }
            } else {
                *out = EXPR_U64_ZERO;
            }
            return UTILITY_SUCCESS;
        }

        if (expr_tok_op_is_1(&tok, '!')) {
            utility_u64_t operand = EXPR_U64_ZERO;
            err = expr_enter_depth(p, &tok);
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            err = expr_parse_bp(p, EXPR_BP_UNARY, evaluate, &operand);
            p->depth -= 1U;
            if (err != UTILITY_SUCCESS) {
                return err;
            }
            if (evaluate != 0) {
                *out = (operand == EXPR_U64_ZERO) ? EXPR_U64_ONE : EXPR_U64_ZERO;
            } else {
                *out = EXPR_U64_ZERO;
            }
            return UTILITY_SUCCESS;
        }

        if (expr_tok_op_is_2(&tok, '+', '+') || expr_tok_op_is_2(&tok, '-', '-')) {
            return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, &tok,
                                 "unsupported increment/decrement operator in read-only expression");
        }
    }

    if (tok.kind == UTILITY_TOK_EOF) {
        return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, &tok,
                             "unexpected end of expression");
    }

    return expr_fail_tok(p->diag, UTILITY_ERROR_INVALID_INPUT, &tok,
                         "unexpected token in expression");
}

static utility_error_t expr_parse_bp(
    expr_parser_t *p,
    int min_bp,
    int evaluate,
    utility_u64_t *out
) {
    utility_u64_t lhs = EXPR_U64_ZERO;
    utility_error_t err;

    err = expr_parse_prefix(p, evaluate, &lhs);
    if (err != UTILITY_SUCCESS) {
        return err;
    }

    err = expr_parse_infix(p, min_bp, evaluate, &lhs);
    if (err != UTILITY_SUCCESS) {
        return err;
    }

    *out = lhs;
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * Public Entry Points
 * ============================================================================ */

utility_expr_cfg_t utility_expr_cfg_default(void) {
    utility_expr_cfg_t cfg;
    cfg.mode = UTILITY_EXPR_CHECKED64;
    cfg.flags = UTILITY_EXPR_FLAG_NONE;
    cfg.max_depth = UTILITY_EXPR_MAX_DEPTH;
    cfg.resolve_var = NULL;
    cfg.resolve_ctx = NULL;
    return cfg;
}

utility_error_t utility_expr_eval(
    utility_slice_t input,
    const utility_expr_cfg_t *cfg,
    utility_expr_result_t *out,
    utility_diag_t *diag
) {
    expr_parser_t parser;
    utility_lexer_cfg_t lcfg;
    utility_token_t trail;
    utility_u64_t raw_val = EXPR_U64_ZERO;
    utility_error_t err;

    utility_diag_clear(diag);

    if (out == NULL) {
        return expr_fail(diag, UTILITY_ERROR_NULL_POINTER, 1U, 1U, 0U,
                         "NULL output pointer in utility_expr_eval");
    }
    out->i64 = (utility_i64_t)0;
    out->u64 = EXPR_U64_ZERO;
    out->warn_flags = UTILITY_EXPR_WARN_NONE;
    out->mode_used = (utility_u32_t)UTILITY_EXPR_CHECKED64;

    if (input.len > 0U && input.data == NULL) {
        return expr_fail(diag, UTILITY_ERROR_NULL_POINTER, 1U, 1U, 0U,
                         "NULL input slice data with non-zero length");
    }

    parser.cfg = (cfg != NULL) ? *cfg : utility_expr_cfg_default();
    parser.diag = diag;
    parser.depth = 0U;
    parser.warn_flags = UTILITY_EXPR_WARN_NONE;

    if (parser.cfg.mode != UTILITY_EXPR_CHECKED64 &&
        parser.cfg.mode != UTILITY_EXPR_WRAP32 &&
        parser.cfg.mode != UTILITY_EXPR_WRAP64_UNSIGNED) {
        return expr_fail(diag, UTILITY_ERROR_INVALID_INPUT, 1U, 1U, 0U,
                         "invalid expression evaluation mode");
    }
    if ((parser.cfg.flags & ~UTILITY_EXPR_FLAG_ALLOW_SINGLE_EQ) != 0U) {
        return expr_fail(diag, UTILITY_ERROR_INVALID_INPUT, 1U, 1U, 0U,
                         "unknown expression configuration flag");
    }
    if (parser.cfg.max_depth == 0U) {
        parser.max_depth = UTILITY_EXPR_MAX_DEPTH;
    } else if (parser.cfg.max_depth > UTILITY_EXPR_MAX_DEPTH) {
        return expr_fail(diag, UTILITY_ERR_SEC_BOMB_CAP, 1U, 1U, 0U,
                         "configured max_depth exceeds UTILITY_EXPR_MAX_DEPTH");
    } else {
        parser.max_depth = parser.cfg.max_depth;
    }

    lcfg = utility_lexer_cfg_default();
    lcfg.flags = UTILITY_LEX_FLAG_NONE;
    err = utility_lexer_init(&parser.lex, input, &lcfg, NULL);
    if (err != UTILITY_SUCCESS) {
        return expr_fail(diag, err, 1U, 1U, 0U,
                         "failed to initialize expression lexer");
    }
    err = utility_lexer_push_mode(&parser.lex, UTILITY_LEX_MODE_ARITH, diag);
    if (err != UTILITY_SUCCESS) {
        return err;
    }

    err = expr_parse_bp(&parser, EXPR_BP_NONE, 1, &raw_val);
    if (err != UTILITY_SUCCESS) {
        return err;
    }

    err = expr_lex_peek(&parser, &trail);
    if (err != UTILITY_SUCCESS) {
        return err;
    }
    if (trail.kind != UTILITY_TOK_EOF) {
        return expr_fail_tok(diag, UTILITY_ERROR_INVALID_INPUT, &trail,
                             "unexpected trailing token in expression");
    }

    out->mode_used = (utility_u32_t)parser.cfg.mode;
    out->warn_flags = parser.warn_flags;
    if (parser.cfg.mode == UTILITY_EXPR_WRAP32) {
        utility_u32_t u32 = (utility_u32_t)(raw_val & EXPR_U32_MASK_U64);
        out->u64 = (utility_u64_t)u32;
        out->i64 = expr_u32_to_i64_sext(u32);
    } else {
        out->u64 = raw_val;
        out->i64 = expr_u64_to_i64_bits(raw_val);
    }
    return UTILITY_SUCCESS;
}

utility_error_t utility_expr_eval_i64(
    utility_slice_t input,
    utility_expr_mode_t mode,
    utility_expr_resolve_fn resolve_var,
    void *resolve_ctx,
    utility_i64_t *out_val,
    utility_diag_t *diag
) {
    utility_expr_cfg_t cfg;
    utility_expr_result_t res;
    utility_error_t err;

    utility_diag_clear(diag);
    if (out_val == NULL) {
        return expr_fail(diag, UTILITY_ERROR_NULL_POINTER, 1U, 1U, 0U,
                         "NULL out_val pointer in utility_expr_eval_i64");
    }
    *out_val = (utility_i64_t)0;

    cfg = utility_expr_cfg_default();
    cfg.mode = mode;
    cfg.resolve_var = resolve_var;
    cfg.resolve_ctx = resolve_ctx;

    err = utility_expr_eval(input, &cfg, &res, diag);
    if (err != UTILITY_SUCCESS) {
        return err;
    }
    *out_val = res.i64;
    return UTILITY_SUCCESS;
}
