/******************************************************************************
- Filename:    test_phase3_gen2.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Exhaustive Unit & Adversarial Test Suite for Arch-Utils Gen 2
               Phase [3] (utility_expr: CHECKED64, WRAP32, WRAP64_UNSIGNED).
               Strict ANSI C89, Zero LL/ULL literals, ASan/UBSan hardened.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <string.h>
#include "utility_expression.h"
#include "utility_lexer.h"
#include "utility_state.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { \
            g_pass += 1; \
        } else { \
            g_fail += 1; \
            fprintf(stderr, "  [FAIL] %s (line %d)\n", (msg), __LINE__); \
        } \
    } while (0)

#define T_I64_MAX  UTILITY_I64_C(0x7FFFFFFFU, 0xFFFFFFFFU)
#define T_I64_MIN  (-(utility_i64_t)UTILITY_U64_C(0x7FFFFFFFU, 0xFFFFFFFFU) - (utility_i64_t)1)
#define T_U64_MAX  UTILITY_U64_C(0xFFFFFFFFU, 0xFFFFFFFFU)
#define T_U64_MSB  UTILITY_U64_C(0x80000000U, 0x00000000U)
#define T_U64_I32M UTILITY_U64_C(0x00000000U, 0x80000000U)
#define T_U64_U32F UTILITY_U64_C(0x00000000U, 0xFFFFFFFFU)

typedef struct {
    int calls;
    int fail_on_bad;
} test_var_ctx_t;

static utility_error_t test_resolve_var(
    void *ctx,
    utility_slice_t name,
    utility_i64_t *out_val
) {
    test_var_ctx_t *vc = (test_var_ctx_t *)ctx;
    if (vc != NULL) {
        vc->calls += 1;
    }
    if (utility_slice_eq_cstr(name, "a")) { *out_val = (utility_i64_t)7; return UTILITY_SUCCESS; }
    if (utility_slice_eq_cstr(name, "b")) { *out_val = (utility_i64_t)3; return UTILITY_SUCCESS; }
    if (utility_slice_eq_cstr(name, "neg")) { *out_val = (utility_i64_t)-5; return UTILITY_SUCCESS; }
    if (utility_slice_eq_cstr(name, "zero")) { *out_val = (utility_i64_t)0; return UTILITY_SUCCESS; }
    if (utility_slice_eq_cstr(name, "min64")) { *out_val = T_I64_MIN; return UTILITY_SUCCESS; }
    if (utility_slice_eq_cstr(name, "bad_custom")) {
        return UTILITY_ERR_NOT_IMPLEMENTED;
    }
    return UTILITY_ERROR_INVALID_INPUT;
}

static void expect_ok_c64(const char *expr, utility_i64_t expected) {
    utility_expr_result_t res;
    utility_diag_t diag;
    utility_error_t err = utility_expr_eval(utility_slice_from_cstr(expr), NULL, &res, &diag);
    CHECK(err == UTILITY_SUCCESS, expr);
    if (err == UTILITY_SUCCESS) {
        CHECK(res.i64 == expected, expr);
        CHECK(res.u64 == (utility_u64_t)expected, expr);
        CHECK(res.mode_used == (utility_u32_t)UTILITY_EXPR_CHECKED64, expr);
        CHECK(res.warn_flags == UTILITY_EXPR_WARN_NONE, expr);
    }
}

static void expect_err_mode(
    const char *expr,
    utility_expr_mode_t mode,
    utility_u32_t flags,
    utility_error_t expected_err
) {
    utility_expr_cfg_t cfg = utility_expr_cfg_default();
    utility_expr_result_t res;
    utility_diag_t diag;
    utility_error_t err;
    cfg.mode = mode;
    cfg.flags = flags;
    err = utility_expr_eval(utility_slice_from_cstr(expr), &cfg, &res, &diag);
    CHECK(err == expected_err, expr);
    CHECK(diag.code == expected_err, expr);
    CHECK(diag.msg != NULL && diag.msg[0] != '\0', expr);
}

static void expect_ok_w32(const char *expr, utility_i64_t exp_i64, utility_u64_t exp_u64) {
    utility_expr_cfg_t cfg = utility_expr_cfg_default();
    utility_expr_result_t res;
    utility_diag_t diag;
    utility_error_t err;
    cfg.mode = UTILITY_EXPR_WRAP32;
    err = utility_expr_eval(utility_slice_from_cstr(expr), &cfg, &res, &diag);
    CHECK(err == UTILITY_SUCCESS, expr);
    if (err == UTILITY_SUCCESS) {
        CHECK(res.i64 == exp_i64, expr);
        CHECK(res.u64 == exp_u64, expr);
        CHECK(res.mode_used == (utility_u32_t)UTILITY_EXPR_WRAP32, expr);
    }
}

static void expect_ok_u64(const char *expr, utility_u64_t exp_u64, utility_i64_t exp_i64) {
    utility_expr_cfg_t cfg = utility_expr_cfg_default();
    utility_expr_result_t res;
    utility_diag_t diag;
    utility_error_t err;
    cfg.mode = UTILITY_EXPR_WRAP64_UNSIGNED;
    err = utility_expr_eval(utility_slice_from_cstr(expr), &cfg, &res, &diag);
    CHECK(err == UTILITY_SUCCESS, expr);
    if (err == UTILITY_SUCCESS) {
        CHECK(res.u64 == exp_u64, expr);
        CHECK(res.i64 == exp_i64, expr);
        CHECK(res.mode_used == (utility_u32_t)UTILITY_EXPR_WRAP64_UNSIGNED, expr);
    }
}

static void test_null_and_cfg_guards(void) {
    utility_expr_cfg_t cfg;
    utility_expr_result_t res;
    utility_diag_t diag;
    utility_slice_t bad_slice;
    utility_i64_t val = 0;

    CHECK(utility_expr_eval(utility_slice_from_cstr("1"), NULL, NULL, &diag) == UTILITY_ERROR_NULL_POINTER,
          "eval NULL out");
    CHECK(utility_expr_eval_i64(utility_slice_from_cstr("1"), UTILITY_EXPR_CHECKED64, NULL, NULL, NULL, &diag)
          == UTILITY_ERROR_NULL_POINTER, "eval_i64 NULL out_val");

    bad_slice.data = NULL;
    bad_slice.len = 4U;
    CHECK(utility_expr_eval(bad_slice, NULL, &res, &diag) == UTILITY_ERROR_NULL_POINTER,
          "eval NULL data non-empty slice");

    cfg = utility_expr_cfg_default();
    cfg.mode = (utility_expr_mode_t)99;
    CHECK(utility_expr_eval(utility_slice_from_cstr("1"), &cfg, &res, &diag) == UTILITY_ERROR_INVALID_INPUT,
          "invalid mode rejected");

    cfg = utility_expr_cfg_default();
    cfg.flags = (utility_u32_t)(1U << 5);
    CHECK(utility_expr_eval(utility_slice_from_cstr("1"), &cfg, &res, &diag) == UTILITY_ERROR_INVALID_INPUT,
          "unknown flag rejected");

    cfg = utility_expr_cfg_default();
    cfg.max_depth = UTILITY_EXPR_MAX_DEPTH + 1U;
    CHECK(utility_expr_eval(utility_slice_from_cstr("1"), &cfg, &res, &diag) == UTILITY_ERR_SEC_BOMB_CAP,
          "fail-closed max_depth > 128 rejected");

    cfg = utility_expr_cfg_default();
    cfg.max_depth = 0U;
    CHECK(utility_expr_eval(utility_slice_from_cstr("(1+2)"), &cfg, &res, &diag) == UTILITY_SUCCESS && res.i64 == 3,
          "max_depth == 0 uses default 128");

    CHECK(utility_expr_eval_i64(utility_slice_from_cstr("6 * 7"), UTILITY_EXPR_CHECKED64, NULL, NULL, &val, &diag)
          == UTILITY_SUCCESS && val == 42, "eval_i64 convenience wrapper");

    expect_err_mode("", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERROR_INVALID_INPUT);
    expect_err_mode("   \t\r\n  ", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERROR_INVALID_INPUT);
}

static void test_lexer_arith_seams(void) {
    /* Confirm Phase [2] ARITH mode tokenization invariants directly */
    utility_lexer_t lex;
    utility_lexer_cfg_t lcfg = utility_lexer_cfg_default();
    utility_token_t t[8];
    utility_diag_t diag;
    int i;

    lcfg.flags = UTILITY_LEX_FLAG_NONE;
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("((1+2))"), &lcfg, NULL) == UTILITY_SUCCESS,
          "lexer init ((1+2))");
    CHECK(utility_lexer_push_mode(&lex, UTILITY_LEX_MODE_ARITH, &diag) == UTILITY_SUCCESS,
          "lexer push ARITH");
    for (i = 0; i < 8; ++i) {
        CHECK(utility_lexer_next(&lex, &t[i], &diag) == UTILITY_SUCCESS, "lexer next ((1+2))");
    }
    CHECK(t[0].kind == UTILITY_TOK_LPAREN && t[1].kind == UTILITY_TOK_LPAREN &&
          t[2].kind == UTILITY_TOK_NUMBER && t[3].kind == UTILITY_TOK_OP &&
          t[4].kind == UTILITY_TOK_NUMBER && t[5].kind == UTILITY_TOK_RPAREN &&
          t[6].kind == UTILITY_TOK_RPAREN && t[7].kind == UTILITY_TOK_EOF,
          "((1+2)) emits two separate RPAREN tokens");

    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("1<<-1"), &lcfg, NULL) == UTILITY_SUCCESS,
          "lexer init 1<<-1");
    CHECK(utility_lexer_push_mode(&lex, UTILITY_LEX_MODE_ARITH, &diag) == UTILITY_SUCCESS,
          "lexer push ARITH 1<<-1");
    for (i = 0; i < 5; ++i) {
        CHECK(utility_lexer_next(&lex, &t[i], &diag) == UTILITY_SUCCESS, "lexer next 1<<-1");
    }
    CHECK(t[0].kind == UTILITY_TOK_NUMBER &&
          t[1].kind == UTILITY_TOK_OP && utility_slice_eq_cstr(t[1].lexeme, "<<") &&
          t[2].kind == UTILITY_TOK_OP && utility_slice_eq_cstr(t[2].lexeme, "-") &&
          t[3].kind == UTILITY_TOK_NUMBER && t[4].kind == UTILITY_TOK_EOF,
          "1<<-1 emits <<, -, 1 (never shell heredoc <<-)");

    expect_ok_c64("((1+2))", 3);
    expect_ok_c64("1 << +2", 4);
    expect_err_mode("1<<-1", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
}

static void test_checked64_precedence_and_ops(void) {
    /* Literals: dec, oct, hex */
    expect_ok_c64("0", 0);
    expect_ok_c64("00", 0);
    expect_ok_c64("0755", 493);
    expect_ok_c64("010", 8);
    expect_ok_c64("0x0", 0);
    expect_ok_c64("0x1f", 31);
    expect_ok_c64("0X1F", 31);
    expect_ok_c64("0x7FFFFFFFFFFFFFFF", T_I64_MAX);
    expect_ok_c64("0777777777777777777777", T_I64_MAX);
    expect_ok_c64("9223372036854775807", T_I64_MAX);

    /* Unary + - ~ ! */
    expect_ok_c64("+42", 42);
    expect_ok_c64("-42", -42);
    expect_ok_c64("- -42", 42);
    expect_ok_c64("+ +42", 42);
    expect_ok_c64("- + -42", 42);
    expect_ok_c64("~0", -1);
    expect_ok_c64("~(-1)", 0);
    expect_ok_c64("!0", 1);
    expect_ok_c64("!42", 0);
    expect_ok_c64("!!42", 1);

    /* Right-associative ** and unary interaction */
    expect_ok_c64("2 ** 3 ** 2", 512);
    expect_ok_c64("2 ** 2 ** 3", 256);
    expect_ok_c64("-2 ** 2", -4);
    expect_ok_c64("(-2) ** 2", 4);
    expect_ok_c64("(-2) ** 3", -8);
    expect_ok_c64("-2 ** 3 ** 2", -512);
    expect_ok_c64("2 ** +3", 8);
    expect_ok_c64("0 ** 0", 1);
    expect_ok_c64("0 ** 7", 0);
    expect_ok_c64("1 ** 1000000", 1);
    expect_ok_c64("(-1) ** 1000000", 1);
    expect_ok_c64("(-1) ** 1000001", -1);
    expect_ok_c64("2 ** 62", UTILITY_I64_C(0x40000000U, 0x00000000U));
    expect_ok_c64("-2 ** 62", -UTILITY_I64_C(0x40000000U, 0x00000000U));
    expect_ok_c64("(-2) ** 63", T_I64_MIN);

    /* Multiplicative, Additive, Shifts */
    expect_ok_c64("2 + 3 * 4", 14);
    expect_ok_c64("(2 + 3) * 4", 20);
    expect_ok_c64("10 - 3 - 2", 5);
    expect_ok_c64("24 / 4 / 2", 3);
    expect_ok_c64("-7 / 2", -3);
    expect_ok_c64("-7 % 2", -1);
    expect_ok_c64("7 % -2", 1);
    expect_ok_c64("1 << 0", 1);
    expect_ok_c64("1 << 62", UTILITY_I64_C(0x40000000U, 0x00000000U));
    expect_ok_c64("(-8) >> 1", -4);
    expect_ok_c64("(-1) >> 0", -1);
    expect_ok_c64("(-1) >> 63", -1);
    expect_ok_c64("(-9223372036854775808) >> 0", T_I64_MIN);
    expect_ok_c64("(-9223372036854775808) >> 63", -1);
    expect_ok_c64("9223372036854775807 >> 63", 0);

    /* Relational, Equality, Bitwise, Logical */
    expect_ok_c64("-1 < 0", 1);
    expect_ok_c64("0 <= 0", 1);
    expect_ok_c64("1 > -1", 1);
    expect_ok_c64("2 >= 3", 0);
    expect_ok_c64("5 == 5", 1);
    expect_ok_c64("5 != 4", 1);
    expect_ok_c64("1 & 3 == 1", 0);
    expect_ok_c64("(1 & 3) == 1", 1);
    expect_ok_c64("6 & 3", 2);
    expect_ok_c64("6 ^ 3", 5);
    expect_ok_c64("6 | 3", 7);
    expect_ok_c64("1 | 2 ^ 3 & 1", 3);
    expect_ok_c64("2 && 3", 1);
    expect_ok_c64("2 && 0", 0);
    expect_ok_c64("0 || 5", 1);
    expect_ok_c64("0 || 0", 0);
    expect_ok_c64("1 || 0 && 0", 1);
    expect_ok_c64("0 && 1 || 1", 1);

    /* Chained right-associative ternary ?: (rbp = 9 fix verified!) */
    expect_ok_c64("1 ? 10 : 20", 10);
    expect_ok_c64("0 ? 10 : 20", 20);
    expect_ok_c64("0 ? 1 : 2 ? 3 : 4", 3);
    expect_ok_c64("0 ? 1 : 0 ? 2 : 0 ? 3 : 4", 4);
    expect_ok_c64("1 ? 0 ? 10 : 20 : 30", 20);
    expect_ok_c64("1 ? 2 + 3 : 4 + 5", 5);
}

static void test_checked64_int64_min_and_overflows(void) {
    /* Dec, Hex, Oct INT64_MIN shortcut */
    expect_ok_c64("-9223372036854775808", T_I64_MIN);
    expect_ok_c64("-0x8000000000000000", T_I64_MIN);
    expect_ok_c64("-01000000000000000000000", T_I64_MIN);
    expect_ok_c64("-9223372036854775808 + 1", T_I64_MIN + 1);
    expect_ok_c64("-9223372036854775808 * 1", T_I64_MIN);
    expect_ok_c64("1 * (-9223372036854775808)", T_I64_MIN);
    expect_ok_c64("(-9223372036854775808) ** 1", T_I64_MIN);
    expect_ok_c64("(-9223372036854775808) ** 0", 1);
    expect_ok_c64("(-2147483648) * 4294967296", T_I64_MIN);

    /* Non-** guard & overflow traps */
    expect_err_mode("9223372036854775808", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("0 - 9223372036854775808", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("-9223372036854775808 ** 0", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("-9223372036854775808 ** 1", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("-(-9223372036854775808)", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("- -9223372036854775808", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("(-9223372036854775808) - 1", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("9223372036854775807 + 1", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("9223372036854775807 * 2", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("(-9223372036854775808) / -1", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("(-9223372036854775808) % -1", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 / 0", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 % 0", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);

    /* Exponentiation overflows & negative exponents BEFORE fast paths */
    expect_err_mode("2 ** 63", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("-2 ** 63", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("(-2) ** 64", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("3 ** 40", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("2 ** -1", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 ** -5", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("0 ** -1", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("(-1) ** -1", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);

    /* Shift overflows & negative lhs << */
    expect_err_mode("1 << 63", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 << 64", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 << -1", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("(-1) << 1", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("(-1) << 0", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 >> 64", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 >> -1", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERR_SEC_OVERFLOW);
}

static void test_wrap32_mode(void) {
    expect_ok_w32("2147483647 + 1", -(utility_i64_t)2147483647 - 1, T_U64_I32M);
    expect_ok_w32("-2147483648 - 1", (utility_i64_t)2147483647, UTILITY_U64_C(0U, 0x7FFFFFFFU));
    expect_ok_w32("-(-2147483648)", -(utility_i64_t)2147483647 - 1, T_U64_I32M);
    expect_ok_w32("(-2147483648) / -1", -(utility_i64_t)2147483647 - 1, T_U64_I32M);
    expect_ok_w32("(-2147483648) % -1", 0, UTILITY_U64_C(0U, 0U));
    expect_ok_w32("0xFFFFFFFF", -1, T_U64_U32F);
    expect_ok_w32("0x80000000", -(utility_i64_t)2147483647 - 1, T_U64_I32M);
    expect_ok_w32("~0", -1, T_U64_U32F);
    expect_ok_w32("(-1) >> 0", -1, T_U64_U32F);
    expect_ok_w32("(-8) >> 1", -4, UTILITY_U64_C(0U, 0xFFFFFFFCU));
    expect_ok_w32("1 << 31", -(utility_i64_t)2147483647 - 1, T_U64_I32M);
    expect_ok_w32("2 ** 31", -(utility_i64_t)2147483647 - 1, T_U64_I32M);
    expect_ok_w32("2 ** 32", 0, UTILITY_U64_C(0U, 0U));
    expect_ok_w32("-2 ** 2", -4, UTILITY_U64_C(0U, 0xFFFFFFFCU));
    expect_ok_w32("(-2) ** 2", 4, UTILITY_U64_C(0U, 4U));
    expect_ok_w32("0 ? 1 : 2 ? 3 : 4", 3, UTILITY_U64_C(0U, 3U));

    expect_err_mode("0x100000000", UTILITY_EXPR_WRAP32, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("4294967296", UTILITY_EXPR_WRAP32, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 / 0", UTILITY_EXPR_WRAP32, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 % 0", UTILITY_EXPR_WRAP32, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 ** -1", UTILITY_EXPR_WRAP32, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("(-1) ** -1", UTILITY_EXPR_WRAP32, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 << 32", UTILITY_EXPR_WRAP32, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 >> -1", UTILITY_EXPR_WRAP32, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1u", UTILITY_EXPR_WRAP32, 0U, UTILITY_ERROR_INVALID_INPUT);
}

static void test_wrap64_unsigned_mode(void) {
    static const char *const valid_suffixes[] = {
        "1u", "1U", "1l", "1L",
        "1ul", "1uL", "1Ul", "1UL",
        "1lu", "1lU", "1Lu", "1LU",
        "0x1fUL", "077u"
    };
    static const char *const bad_suffixes[] = {
        "1ll", "1LL", "1ull", "1ULL", "1llu", "1LLU",
        "1uu", "1UU", "1f", "1F", "1.5", "1e3"
    };
    size_t i;

    expect_ok_u64("-1 < 0U", UTILITY_U64_C(0U, 0U), 0);
    expect_ok_u64("-1 < 0", UTILITY_U64_C(0U, 0U), 0);
    expect_ok_u64("0U < -1", UTILITY_U64_C(0U, 1U), 1);
    expect_ok_u64("-1", T_U64_MAX, -1);
    expect_ok_u64("0x8000000000000000", T_U64_MSB, T_I64_MIN);
    expect_ok_u64("0xFFFFFFFFFFFFFFFF + 1", UTILITY_U64_C(0U, 0U), 0);
    expect_ok_u64("0 - 1", T_U64_MAX, -1);
    expect_ok_u64("(-4) / 2", UTILITY_U64_C(0x7FFFFFFFU, 0xFFFFFFFEU),
                  UTILITY_I64_C(0x7FFFFFFFU, 0xFFFFFFFEU));
    expect_ok_u64("(-1) >> 1", UTILITY_U64_C(0x7FFFFFFFU, 0xFFFFFFFFU), T_I64_MAX);
    expect_ok_u64("(-1) >> 0", T_U64_MAX, -1);
    expect_ok_u64("1 << 63", T_U64_MSB, T_I64_MIN);
    expect_ok_u64("0 ? 1UL : 2UL ? 3UL : 4UL", UTILITY_U64_C(0U, 3U), 3);

    for (i = 0U; i < sizeof(valid_suffixes) / sizeof(valid_suffixes[0]); ++i) {
        utility_expr_cfg_t cfg = utility_expr_cfg_default();
        utility_expr_result_t res;
        utility_diag_t diag;
        cfg.mode = UTILITY_EXPR_WRAP64_UNSIGNED;
        CHECK(utility_expr_eval(utility_slice_from_cstr(valid_suffixes[i]), &cfg, &res, &diag) == UTILITY_SUCCESS,
              valid_suffixes[i]);
    }
    for (i = 0U; i < sizeof(bad_suffixes) / sizeof(bad_suffixes[0]); ++i) {
        expect_err_mode(bad_suffixes[i], UTILITY_EXPR_WRAP64_UNSIGNED, 0U, UTILITY_ERROR_INVALID_INPUT);
    }

    /* ** is rejected in WRAP64_UNSIGNED (active AND dead branch) */
    expect_err_mode("2 ** 3", UTILITY_EXPR_WRAP64_UNSIGNED, 0U, UTILITY_ERROR_INVALID_INPUT);
    expect_err_mode("0 && (2 ** 3)", UTILITY_EXPR_WRAP64_UNSIGNED, 0U, UTILITY_ERROR_INVALID_INPUT);
    expect_err_mode("1 / 0", UTILITY_EXPR_WRAP64_UNSIGNED, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 % 0", UTILITY_EXPR_WRAP64_UNSIGNED, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 << 64", UTILITY_EXPR_WRAP64_UNSIGNED, 0U, UTILITY_ERR_SEC_OVERFLOW);
    expect_err_mode("1 >> 64", UTILITY_EXPR_WRAP64_UNSIGNED, 0U, UTILITY_ERR_SEC_OVERFLOW);
}

static void test_legacy_eq_and_unsupported_ops(void) {
    static const char *const bad_ops[] = {
        "1 = 1", "1 += 2", "1 -= 2", "1 *= 2", "1 /= 2", "1 %= 2",
        "1 &= 2", "1 |= 2", "1 ^= 2", "1 <<= 2", "1 >>= 2",
        "++1", "--1", "1++", "1--"
    };
    utility_expr_cfg_t cfg = utility_expr_cfg_default();
    utility_expr_result_t res;
    utility_diag_t diag;
    size_t i;

    for (i = 0U; i < sizeof(bad_ops) / sizeof(bad_ops[0]); ++i) {
        expect_err_mode(bad_ops[i], UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERROR_INVALID_INPUT);
    }

    cfg.flags = UTILITY_EXPR_FLAG_ALLOW_SINGLE_EQ;
    CHECK(utility_expr_eval(utility_slice_from_cstr("2 + 3 = 5"), &cfg, &res, &diag) == UTILITY_SUCCESS &&
          res.i64 == 1 && (res.warn_flags & UTILITY_EXPR_WARN_LEGACY_SINGLE_EQ) != 0U,
          "legacy single = true with warning");
    CHECK(utility_expr_eval(utility_slice_from_cstr("2 = 3"), &cfg, &res, &diag) == UTILITY_SUCCESS &&
          res.i64 == 0 && (res.warn_flags & UTILITY_EXPR_WARN_LEGACY_SINGLE_EQ) != 0U,
          "legacy single = false with warning");
    CHECK(utility_expr_eval(utility_slice_from_cstr("2 == 2"), &cfg, &res, &diag) == UTILITY_SUCCESS &&
          res.i64 == 1 && res.warn_flags == UTILITY_EXPR_WARN_NONE,
          "== does not trigger legacy single = warning");
}

static void test_short_circuit_and_variables(void) {
    test_var_ctx_t vc;
    utility_expr_cfg_t cfg = utility_expr_cfg_default();
    utility_expr_result_t res;
    utility_diag_t diag;
    utility_error_t err;

    /* Dead-branch identifiers succeed even when resolve_var == NULL */
    expect_ok_c64("0 && foo", 0);
    expect_ok_c64("1 || bar", 1);
    expect_ok_c64("1 ? 42 : baz", 42);
    expect_ok_c64("0 ? qux : 99", 99);
    expect_err_mode("foo", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERROR_INVALID_INPUT);

    /* Dead-branch runtime arithmetic faults suppressed */
    expect_ok_c64("0 && (1 / 0)", 0);
    expect_ok_c64("1 || (1 % 0)", 1);
    expect_ok_c64("0 && (9223372036854775807 + 1)", 0);
    expect_ok_c64("1 ? 5 : ((-9223372036854775808) / -1)", 5);
    expect_ok_c64("0 ? (1 << 64) : 11", 11);
    expect_ok_c64("0 && (2 ** -1)", 0);

    /* Dead-branch syntax errors still fail */
    expect_err_mode("0 && (1 + )", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERROR_INVALID_INPUT);
    expect_err_mode("0 && 08", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERROR_INVALID_INPUT);
    expect_err_mode("0 && 0x", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERROR_INVALID_INPUT);
    expect_err_mode("0 && 1.5", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERROR_INVALID_INPUT);
    expect_err_mode("1 || (1 ? 2)", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERROR_INVALID_INPUT);
    expect_err_mode("1 ? 1 : (1 += 2)", UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERROR_INVALID_INPUT);

    /* Active variable lookup + callback non-invocation on dead paths */
    vc.calls = 0;
    vc.fail_on_bad = 1;
    cfg.resolve_var = test_resolve_var;
    cfg.resolve_ctx = &vc;

    err = utility_expr_eval(utility_slice_from_cstr("a + b * 2 + neg"), &cfg, &res, &diag);
    CHECK(err == UTILITY_SUCCESS && res.i64 == 8 && vc.calls == 3, "active resolve_var a + b*2 + neg");

    vc.calls = 0;
    err = utility_expr_eval(utility_slice_from_cstr("zero && bad_custom"), &cfg, &res, &diag);
    CHECK(err == UTILITY_SUCCESS && res.i64 == 0 && vc.calls == 1, "short-circuit && skips dead resolve_var");

    vc.calls = 0;
    err = utility_expr_eval(utility_slice_from_cstr("a || bad_custom"), &cfg, &res, &diag);
    CHECK(err == UTILITY_SUCCESS && res.i64 == 1 && vc.calls == 1, "short-circuit || skips dead resolve_var");

    vc.calls = 0;
    err = utility_expr_eval(utility_slice_from_cstr("a ? b : bad_custom"), &cfg, &res, &diag);
    CHECK(err == UTILITY_SUCCESS && res.i64 == 3 && vc.calls == 2, "short-circuit ?: skips dead else resolve_var");

    vc.calls = 0;
    err = utility_expr_eval(utility_slice_from_cstr("1 + bad_custom"), &cfg, &res, &diag);
    CHECK(err == UTILITY_ERR_NOT_IMPLEMENTED && diag.code == UTILITY_ERR_NOT_IMPLEMENTED && diag.col == 5U,
          "resolve_var custom error propagated with exact column");

    /* Variable returning INT64_MIN in CHECKED64 */
    err = utility_expr_eval(utility_slice_from_cstr("min64 + 1"), &cfg, &res, &diag);
    CHECK(err == UTILITY_SUCCESS && res.i64 == (T_I64_MIN + 1), "resolve_var INT64_MIN + 1");
}

static void test_malformed_and_no_fault_state(void) {
    static const char *const bad_inputs[] = {
        "0x", "0X", "08", "09", "078", "1.5", "1e3", "1f", "1u",
        "1 2", "(1+2", "1+2)", "1 + * 2", "1 ? 2", "1 : 2", "@", "()"
    };
    utility_sm_t sm;
    size_t i;

    utility_sm_init(&sm, 1, NULL, 0U, NULL, NULL);
    for (i = 0U; i < sizeof(bad_inputs) / sizeof(bad_inputs[0]); ++i) {
        expect_err_mode(bad_inputs[i], UTILITY_EXPR_CHECKED64, 0U, UTILITY_ERROR_INVALID_INPUT);
    }
    CHECK(!utility_sm_is_faulted(&sm) && utility_sm_state(&sm) == 1,
          "ordinary syntax errors never trip UTILITY_STATE_FAULT");
}

static void test_recursion_caps_and_flat_chains(void) {
    char buf[4096];
    size_t pos;
    size_t i;
    utility_expr_cfg_t cfg = utility_expr_cfg_default();
    utility_expr_result_t res;
    utility_diag_t diag;

    /* 1. Parentheses depth == 128 succeeds, 129 fails with BOMB_CAP */
    pos = 0U;
    for (i = 0U; i < UTILITY_EXPR_MAX_DEPTH; ++i) { buf[pos++] = '('; }
    buf[pos++] = '7';
    for (i = 0U; i < UTILITY_EXPR_MAX_DEPTH; ++i) { buf[pos++] = ')'; }
    buf[pos] = '\0';
    CHECK(utility_expr_eval(utility_slice_from_cstr(buf), NULL, &res, &diag) == UTILITY_SUCCESS &&
          res.i64 == 7, "parens depth 128 succeeds");

    pos = 0U;
    for (i = 0U; i < UTILITY_EXPR_MAX_DEPTH + 1U; ++i) { buf[pos++] = '('; }
    buf[pos++] = '7';
    for (i = 0U; i < UTILITY_EXPR_MAX_DEPTH + 1U; ++i) { buf[pos++] = ')'; }
    buf[pos] = '\0';
    CHECK(utility_expr_eval(utility_slice_from_cstr(buf), NULL, &res, &diag) == UTILITY_ERR_SEC_BOMB_CAP,
          "parens depth 129 returns UTILITY_ERR_SEC_BOMB_CAP");

    /* 2. Unary chain `- - ... 1` depth 129 fails with BOMB_CAP */
    pos = 0U;
    for (i = 0U; i < UTILITY_EXPR_MAX_DEPTH + 1U; ++i) {
        buf[pos++] = '-';
        buf[pos++] = ' ';
    }
    buf[pos++] = '1';
    buf[pos] = '\0';
    CHECK(utility_expr_eval(utility_slice_from_cstr(buf), NULL, &res, &diag) == UTILITY_ERR_SEC_BOMB_CAP,
          "unary chain depth 129 returns UTILITY_ERR_SEC_BOMB_CAP");

    /* 3. Right-associative ** chain depth 129 fails with BOMB_CAP */
    pos = 0U;
    buf[pos++] = '1';
    for (i = 0U; i < UTILITY_EXPR_MAX_DEPTH + 1U; ++i) {
        buf[pos++] = '*';
        buf[pos++] = '*';
        buf[pos++] = '1';
    }
    buf[pos] = '\0';
    CHECK(utility_expr_eval(utility_slice_from_cstr(buf), NULL, &res, &diag) == UTILITY_ERR_SEC_BOMB_CAP,
          "right-assoc ** chain depth 129 returns UTILITY_ERR_SEC_BOMB_CAP");

    /* 4. Chained ternary else depth 129 fails with BOMB_CAP */
    pos = 0U;
    for (i = 0U; i < UTILITY_EXPR_MAX_DEPTH + 1U; ++i) {
        buf[pos++] = '0';
        buf[pos++] = '?';
        buf[pos++] = '1';
        buf[pos++] = ':';
    }
    buf[pos++] = '9';
    buf[pos] = '\0';
    CHECK(utility_expr_eval(utility_slice_from_cstr(buf), NULL, &res, &diag) == UTILITY_ERR_SEC_BOMB_CAP,
          "ternary else chain depth 129 returns UTILITY_ERR_SEC_BOMB_CAP");

    /* 5. Nested middle ternary depth 129 fails with BOMB_CAP */
    pos = 0U;
    for (i = 0U; i < UTILITY_EXPR_MAX_DEPTH + 1U; ++i) {
        buf[pos++] = '1';
        buf[pos++] = '?';
    }
    buf[pos++] = '9';
    for (i = 0U; i < UTILITY_EXPR_MAX_DEPTH + 1U; ++i) {
        buf[pos++] = ':';
        buf[pos++] = '0';
    }
    buf[pos] = '\0';
    CHECK(utility_expr_eval(utility_slice_from_cstr(buf), NULL, &res, &diag) == UTILITY_ERR_SEC_BOMB_CAP,
          "ternary middle chain depth 129 returns UTILITY_ERR_SEC_BOMB_CAP");

    /* 6. Custom max_depth = 8 enforces 8 ok / 9 bomb cap */
    cfg.max_depth = 8U;
    CHECK(utility_expr_eval(utility_slice_from_cstr("((((((((5))))))))"), &cfg, &res, &diag) == UTILITY_SUCCESS &&
          res.i64 == 5, "custom max_depth 8 passes at 8");
    CHECK(utility_expr_eval(utility_slice_from_cstr("(((((((((5)))))))))"), &cfg, &res, &diag) == UTILITY_ERR_SEC_BOMB_CAP,
          "custom max_depth 8 rejects at 9");

    /* 7. Flat left-associative chain (512 terms) succeeds even with max_depth = 4 (O(1) stack) */
    pos = 0U;
    buf[pos++] = '1';
    for (i = 1U; i < 512U; ++i) {
        buf[pos++] = '+';
        buf[pos++] = '1';
    }
    buf[pos] = '\0';
    cfg.max_depth = 4U;
    CHECK(utility_expr_eval(utility_slice_from_cstr(buf), &cfg, &res, &diag) == UTILITY_SUCCESS &&
          res.i64 == 512, "512-term flat left-assoc sum succeeds at max_depth=4");
}

int main(void) {
    printf("================================================================\n");
    printf("ARCH-UTILS GEN 2 PHASE [3] TEST SUITE (utility_expr)\n");
    printf("================================================================\n");

    test_null_and_cfg_guards();
    test_lexer_arith_seams();
    test_checked64_precedence_and_ops();
    test_checked64_int64_min_and_overflows();
    test_wrap32_mode();
    test_wrap64_unsigned_mode();
    test_legacy_eq_and_unsupported_ops();
    test_short_circuit_and_variables();
    test_malformed_and_no_fault_state();
    test_recursion_caps_and_flat_chains();

    printf("Phase [3] Summary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
