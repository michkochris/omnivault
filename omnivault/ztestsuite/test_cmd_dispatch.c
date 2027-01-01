/******************************************************************************
- Filename:    ztestsuite/test_cmd_dispatch.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Phase 4 Verification Suite for Layer 0 Tcl-Style Command Glue
               (`utility_cmd_dispatch`):
               - [CMD-01]: Interned O(1) C89 command registration & invocation
               - [CMD-02]: 12-rule quoting ({...} verbatim, "..." $var & [nested])
               - [CMD-03]: Built-in set/if/while/proc/return/expr scripts
               - [CMD-04]: Hard recursion depth cap (64) fails closed cleanly
               Pure ANSI C89, zero fork(), zero -pthread, zero libdl.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "utility_cmd_dispatch.h"

static int g_pass = 0;
static int g_fail = 0;

static void check_cond(int cond, const char *gate, const char *msg) {
    if (cond) {
        g_pass++;
        printf("[PASS] %s: %s\n", gate, msg);
    } else {
        g_fail++;
        printf("[FAIL] %s: %s\n", gate, msg);
    }
}

static int host_add_cmd(void *ctx, size_t argc, const utility_slice_t *argv,
                        utility_arena_t *scratch, utility_slice_t *out_res) {
    long sum = 0;
    size_t i;
    char buf[64];
    void *p = NULL;
    int bonus = ctx ? *(int *)ctx : 0;

    for (i = 1U; i < argc; i++) {
        char tmp[64];
        size_t n = (argv[i].len < 63U) ? argv[i].len : 63U;
        memcpy(tmp, argv[i].data, n);
        tmp[n] = '\0';
        sum += strtol(tmp, NULL, 10);
    }
    sum += (long)bonus;
    sprintf(buf, "%ld", sum);
    if (utility_arena_alloc(scratch, strlen(buf) + 1U, &p) != UTILITY_SUCCESS) return -1;
    strcpy((char *)p, buf);
    out_res->data = (const char *)p;
    out_res->len = strlen(buf);
    return 0;
}

static int host_echo_cmd(void *ctx, size_t argc, const utility_slice_t *argv,
                         utility_arena_t *scratch, utility_slice_t *out_res) {
    char buf[256];
    size_t blen = 0U, i;
    void *p = NULL;
    (void)ctx;
    for (i = 1U; i < argc; i++) {
        if (i > 1U && blen + 1U < sizeof(buf)) buf[blen++] = '|';
        if (blen + argv[i].len + 1U < sizeof(buf)) {
            memcpy(buf + blen, argv[i].data, argv[i].len);
            blen += argv[i].len;
        }
    }
    buf[blen] = '\0';
    if (utility_arena_alloc(scratch, blen + 1U, &p) != UTILITY_SUCCESS) return -1;
    memcpy(p, buf, blen + 1U);
    out_res->data = (const char *)p;
    out_res->len = blen;
    return 0;
}

int main(void) {
    utility_cmd_interp_t it;
    utility_arena_t out_a;
    utility_slice_t res;
    int bonus = 2;

    printf("=== Phase 4 Verification Suite: Layer 0 Tcl-Style Command Glue ===\n");
    check_cond(utility_cmd_interp_init(&it) == UTILITY_SUCCESS, "[CMD-01]", "interp init");
    check_cond(utility_arena_init_heap(&out_a, 16384U, 0U) == UTILITY_SUCCESS, "[CMD-01]", "out arena init");
    check_cond(utility_cmd_register(&it, "add", host_add_cmd, &bonus) == UTILITY_SUCCESS &&
               utility_cmd_register(&it, "echo", host_echo_cmd, NULL) == UTILITY_SUCCESS,
               "[CMD-01]", "registered C89 commands into O(1) interned table");

    /* [CMD-02] Quoting: {...} verbatim, "..." with $var and [nested], # comments */
    {
        static const char s1[] =
            "# comment line\n"
            "set who world\n"
            "echo {literal $who [add 1 2]} \"hi $who [add 10 30]\"\n";
        check_cond(utility_cmd_eval(&it, s1, strlen(s1), &out_a, &res) == UTILITY_SUCCESS &&
                   utility_slice_eq_cstr(res, "literal $who [add 1 2]|hi world 42"),
                   "[CMD-02]", "verbatim {...}, \"$var [nested]\", and # comments exact");
    }

    /* [CMD-03] set + while + if/else + proc + return + recursion */
    {
        static const char s2[] =
            "proc fact {n} {\n"
            "  if {$n <= 1} { return 1 }\n"
            "  set prev [expr $n - 1]\n"
            "  set sub [fact $prev]\n"
            "  return [expr $n * $sub]\n"
            "}\n"
            "set i 1; set sum 0\n"
            "while {$i <= 5} { set sum [expr $sum + $i]; set i [expr $i + 1] }\n"
            "echo [fact 5] $sum\n";
        check_cond(utility_cmd_eval(&it, s2, strlen(s2), &out_a, &res) == UTILITY_SUCCESS &&
                   utility_slice_eq_cstr(res, "120|15"),
                   "[CMD-03]", "recursive proc fact(5)=120 + while loop sum(1..5)=15 exact");
    }

    /* [CMD-04] Hard recursion depth cap fails closed cleanly */
    {
        static const char s3[] =
            "proc inf {x} { return [inf [expr $x + 1]] }\n"
            "inf 0\n";
        check_cond(utility_cmd_eval(&it, s3, strlen(s3), &out_a, &res) == UTILITY_ERROR_SIZE_LIMIT,
                   "[CMD-04]", "unbounded recursion cleanly rejected at depth cap 64");
    }

    utility_arena_destroy(&out_a);
    utility_cmd_interp_destroy(&it);
    printf("=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
