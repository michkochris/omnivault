/******************************************************************************
- Filename:    test_omni_m4.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Strict ANSI C89 Unit & Adversarial Verification Suite for
               omni_m4 (POSIX m4 on Layer 0 arch-utils). Runs cleanly under
               both -O3 and -fsanitize=address,undefined (zero leaks, zero UB).
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "omnivault_m4.h"

static int g_pass = 0;
static int g_fail = 0;

static void check_eval_eq(const char *label, const char *input, const char *expected) {
    char *out = NULL;
    size_t out_len = 0U;
    int rc = omni_m4_eval_string(input, strlen(input), &out, &out_len, NULL);
    if (rc == 0 && out && strcmp(out, expected) == 0) {
        g_pass++;
    } else {
        g_fail++;
        fprintf(stderr, "  [FAIL] %s\n    rc=%d\n    expected: [%s]\n    got     : [%s]\n",
                label, rc, expected, out ? out : "(null)");
    }
    if (out) free(out);
}

static void check_eval_fails(const char *label, const char *input) {
    char *out = NULL;
    size_t out_len = 0U;
    int rc = omni_m4_eval_string(input, strlen(input), &out, &out_len, NULL);
    if (rc != 0) {
        g_pass++;
    } else {
        g_fail++;
        fprintf(stderr, "  [FAIL] %s (expected non-zero rc, got 0, out=[%s])\n",
                label, out ? out : "(null)");
    }
    if (out) free(out);
}

int main(void) {
    /* 1. Basic define, zero-arg user macro, positional $0..$9, $#, $*, $@ */
    check_eval_eq("basic zero-arg user macro",
                  "define(`FOO', `42')FOO",
                  "42");
    check_eval_eq("positional args $0..$3 and $#",
                  "define(`F', ``$0':$#:$1-$2-$3')F(a, b, c)",
                  "F:3:a-b-c");
    check_eval_eq("POSIX single-digit $10 == $1 + literal 0",
                  "define(`T', `$10')T(A,B,C,D,E,F,G,H,I,J)",
                  "A0");
    check_eval_eq("$* vs $@ quoting",
                  "define(`A', `X')define(`S', `$*')define(`Q', `$@')S(A,B)|Q(A,B)",
                  "X,B|X,B");

    /* 2. Paren-required built-ins pass through literally without '(' */
    check_eval_eq("paren-required built-ins pass through as prose",
                  "the len of an index in substr define eval",
                  "the len of an index in substr define eval");
    check_eval_eq("zero-arg built-in divnum works without '('",
                  "divnum",
                  "0");

    /* 3. Recursive argument expansion: expanded commas act as real delimiters */
    check_eval_eq("recursive arg expansion splits on expanded comma",
                  "define(`PAIR', `10, 20')define(`ADD2', `eval($1 + $2)')ADD2(PAIR)",
                  "30");
    check_eval_eq("self-undefine inside argument is UAF-safe",
                  "define(`F', `[$1]')F(undefine(`F')ok) F",
                  "[ok] F");

    /* 4. pushdef / popdef / undefine / ifdef / ifelse / shift */
    check_eval_eq("pushdef and popdef shadow stack",
                  "define(`X', `1')pushdef(`X', `2')X popdef(`X')X popdef(`X')X",
                  "2 1 X");
    check_eval_eq("ifdef true and false branches",
                  "define(`ON', `1')ifdef(`ON', `yes', `no')|ifdef(`OFF', `yes', `no')",
                  "yes|no");
    check_eval_eq("ifelse multi-branch and default",
                  "ifelse(a,b,1, c,c,2, 3)|ifelse(a,b,1, fallback)",
                  "2|fallback");
    check_eval_eq("shift drops first arg and quotes remainder",
                  "shift(one, two, three)",
                  "two,three");

    /* 5. dnl discards to newline while preserving dnl_foo identifiers */
    check_eval_eq("dnl discards to newline and preserves dnl_foo",
                  "dnl this is gone\ndnl_foo=1\n",
                  "dnl_foo=1\n");

    /* 6. changequote & changecom asymmetries + equal quotes + dynamic defn/$@ */
    check_eval_eq("changequote([, ]) + dynamic defn() + restore with 0 args",
                  "define(`M', `hello')changequote([, ])defn([M]) changequote()M",
                  "hello hello");
    check_eval_eq("changequote(,) disables quoting",
                  "define(`A', `1')changequote(,) `A' changequote() `A'",
                  " `1'  A");
    check_eval_eq("equal quote delimiters changequote(\", \") disable nesting",
                  "define(`A', `1')changequote(\", \")\"A\" \"A\"",
                  "A A");
    check_eval_eq("changecom() with 0 args DISABLES # comments",
                  "define(`X', `99')# X\nchangecom()# X\n",
                  "# X\n# 99\n");
    check_eval_eq("changecom(/*, */) block comments pass through verbatim",
                  "define(`X', `99')changecom(/*, */)/* X */ X",
                  "/* X */ 99");

    /* 7. eval(expr, radix, minwidth) with WRAP32 & sign-before-padding */
    check_eval_eq("eval precedence",
                  "eval(2 + 3 * 4)",
                  "14");
    check_eval_eq("eval negative sign before zero-padding (-0005)",
                  "eval(-5, 10, 4)",
                  "-0005");
    check_eval_eq("eval hex with minwidth",
                  "eval(255, 16, 4)",
                  "00ff");
    check_eval_eq("eval WRAP32 INT32_MIN / -1",
                  "eval(-2147483648 / -1)",
                  "-2147483648");
    check_eval_fails("eval invalid radix fails closed",
                     "eval(10, 99)");

    /* 8. incr, decr, len, index, substr, translit */
    check_eval_eq("incr and decr",
                  "incr(41),decr(43)",
                  "42,42");
    check_eval_eq("len, index, substr",
                  "len(omnivault)|index(omnivault, vault)|substr(omnivault, 4, 5)",
                  "9|4|vault");
    check_eval_eq("translit ranges, deletion, and literal hyphen",
                  "translit(abc-123, a-c-1, A-C_)",
                  "ABC_23");

    /* 9. divert / undivert verbatim (no rescan) + active-div no-op + EOF flush */
    check_eval_eq("divert(-1) discards and EOF flushes 1..9 in order",
                  "divert(2)TWO\ndivert(1)ONE\ndivert(-1)DROPPED\ndivert(0)ZERO\n",
                  "ZERO\nONE\nTWO\n");
    check_eval_eq("undivert(1) writes verbatim (no macro rescan) and clears 1",
                  "divert(1)FOO\ndivert(0)define(`FOO', `BAR')undivert(1)|undivert(1)",
                  "FOO\n|");
    check_eval_eq("undivert of active diversion is a safe no-op",
                  "divert(1)HI\nundivert(1)divert(0)OK\n",
                  "OK\nHI\n");

    /* 10. m4wrap rescanned BEFORE final EOF undivert of diversions 1..9 */
    check_eval_eq("m4wrap rescans before EOF diversion flush",
                  "divert(1)DIV1\ndivert(0)m4wrap(`WRAP|')MAIN|",
                  "MAIN|WRAP|DIV1\n");

    /* 11. Adversarial bomb caps: infinite recursion & recursive m4wrap fail closed */
    check_eval_fails("infinite macro recursion fails closed",
                     "define(`LOOP', `LOOP')LOOP");
    check_eval_fails("recursive m4wrap bomb fails closed",
                     "define(`B', `m4wrap(`B')')B");

    printf("OMNI_M4_TESTS: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
