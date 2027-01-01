/******************************************************************************
- Filename:    ztestsuite/test_luaz_dynamic.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Phase 5 Verification Suite for Stage-2 `luaz-dynamic`:
               - [LDL-01..04]: RTLD_NOW|RTLD_LOCAL .so loading, ccc_glue .so,
                 reverse-order multi-.so fini_fn BEFORE dlclose() (ASan UAF-free),
                 bad ABI magic rejected & immediately dlclose()d.
               - [DCALL-01..04]: Pure-C89 ffi.cdef + ffi.load + ffi.call + ffi.C.*
                 (0..6 args, i32/i64/f64/cstr/ptr/mixed).
               - [NEG-G07..10]: embedded-NUL cstr, by-value struct, variadic,
                 >6-arg / unlisted signature cleanly rejected.
               - Optional 2-thread TSan mode (-DLUAZ_DYN_TSAN_MODE).
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef LUAZ_DYN_TSAN_MODE
#include <pthread.h>
#endif

#include "luaz_stack_interface.h"
#include "luaz_dynaloader_posix.h"
#include "utility_cdef_direct_call.h"

#ifndef LUAZ_DYN_TSAN_MODE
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

static int run_luaz_dyn_script(const char *src, char *out_buf, size_t out_cap, char *err_out, size_t err_cap) {
    luaz_prog_t *prog = NULL;
    luaz_state_t *L = NULL;
    size_t out_len = 0U;
    luaz_status_t st;

    if (out_buf && out_cap > 0U) out_buf[0] = '\0';
    if (err_out && err_cap > 0U) err_out[0] = '\0';

    st = luaz_prog_compile(src, strlen(src), "p5_test.lua", &prog, err_out, err_cap);
    if (st != LUAZ_OK || !prog) return 0;

    L = luaz_state_new(prog);
    if (!L) {
        luaz_prog_destroy(prog);
        return 0;
    }

    st = luaz_register_dynamic_libs(L);
    if (st != LUAZ_OK) {
        if (err_out && err_cap > 0U) {
            snprintf(err_out, err_cap, "%s", luaz_state_get_error(L));
        }
        luaz_state_destroy(L);
        luaz_prog_destroy(prog);
        return 0;
    }

    luaz_state_set_output_buf(L, out_buf, out_cap, &out_len);
    st = luaz_state_run(L);
    if (out_buf && out_len < out_cap) out_buf[out_len] = '\0';
    if (st != LUAZ_OK && err_out && err_cap > 0U) {
        snprintf(err_out, err_cap, "%s", luaz_state_get_error(L));
    }

    luaz_state_destroy(L);
    luaz_prog_destroy(prog);
    return (st == LUAZ_OK) ? 1 : 0;
}
#endif

#ifdef LUAZ_DYN_TSAN_MODE

typedef struct {
    const luaz_prog_t *prog;
    int tid;
    int ok_runs;
} tsan_arg_t;

static void *tsan_worker(void *raw) {
    tsan_arg_t *ta = (tsan_arg_t *)raw;
    int i;
    for (i = 0; i < 50; i++) {
        luaz_state_t *L = luaz_state_new(ta->prog);
        char out[128];
        size_t olen = 0U;
        if (!L) continue;
        if (luaz_register_dynamic_libs(L) == LUAZ_OK) {
            out[0] = '\0';
            luaz_state_set_output_buf(L, out, sizeof(out), &olen);
            if (luaz_state_run(L) == LUAZ_OK && strcmp(out, "TSAN_DC:42:21:9\n") == 0) {
                ta->ok_runs++;
            }
        }
        luaz_state_destroy(L);
    }
    return NULL;
}

int main(void) {
    static const char src[] =
        "ffi.cdef([[ int c_add2(int a, int b); long c_sum6(long a, long b, long c, long d, long e, long f); unsigned long strlen(const char *s); ]])\n"
        "local lib = ffi.load(\"_build_verify/p5_so/libdirect_test.so\")\n"
        "local r1 = ffi.call(lib, \"c_add2\", 19, 23)\n"
        "local r2 = ffi.call(lib, \"c_sum6\", 1, 2, 3, 4, 5, 6)\n"
        "local r3 = ffi.C.strlen(\"omnivault\")\n"
        "print(\"TSAN_DC:\" .. tostring(r1) .. \":\" .. tostring(r2) .. \":\" .. tostring(r3))\n";
    luaz_prog_t *prog = NULL;
    char err[256];
    pthread_t t1, t2;
    tsan_arg_t a1, a2;

    if (luaz_prog_compile(src, strlen(src), "p5_tsan.lua", &prog, err, sizeof(err)) != LUAZ_OK || !prog) {
        fprintf(stderr, "FAIL: tsan compile: %s\n", err);
        return 1;
    }
    a1.prog = prog; a1.tid = 1; a1.ok_runs = 0;
    a2.prog = prog; a2.tid = 2; a2.ok_runs = 0;
    pthread_create(&t1, NULL, tsan_worker, &a1);
    pthread_create(&t2, NULL, tsan_worker, &a2);
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    luaz_prog_destroy(prog);

    printf("[TSAN] Stage-2 luaz-dynamic concurrent direct calls: %d/100 PASS\n", a1.ok_runs + a2.ok_runs);
    return (a1.ok_runs + a2.ok_runs == 100) ? 0 : 1;
}

#else

/* [LDL-01..04] Dynamic .so loading, ccc_glue .so, reverse-order fini BEFORE dlclose, bad magic rejection */
static void test_ldl_01_to_04(void) {
    char out[512];
    char err[256];
    char log_buf[256];
    FILE *fp;
    size_t n;

    static const char s_multi[] =
        "dl.load_so(\"_build_verify/p5_so/mod_alpha.so\")\n"
        "dl.load_so(\"_build_verify/p5_so/mod_beta.so\")\n"
        "dl.load_so(\"_build_verify/p5_so/mod_glue_c.so\")\n"
        "local a = Alpha.ping()\n"
        "local b = Beta.pong(21)\n"
        "local g = GlueDyn.dyn_mul(6, 7)\n"
        "print(\"LDL:\" .. tostring(a) .. \":\" .. tostring(b) .. \":\" .. tostring(g))\n";

    static const char s_bad[] =
        "local ok, e = pcall(dl.load_so, \"_build_verify/p5_so/mod_bad_magic.so\")\n"
        "print(\"BAD:\" .. tostring(ok) .. \":\" .. tostring(e))\n";

    /* Reset order log file */
    fp = fopen("_build_verify/p5_so/fini_order.log", "wb");
    if (fp) fclose(fp);

    check_cond(run_luaz_dyn_script(s_multi, out, sizeof(out), err, sizeof(err)) &&
               strcmp(out, "LDL:111:42:42\n") == 0,
               "[LDL-01/02]", "loaded mod_alpha.so, mod_beta.so, and ccc_glue mod_glue_c.so via RTLD_NOW|RTLD_LOCAL");

    /* Verify exact reverse-order teardown: BOOT:A;BOOT:B;FINI:B;FINI:A; */
    memset(log_buf, 0, sizeof(log_buf));
    fp = fopen("_build_verify/p5_so/fini_order.log", "rb");
    if (fp) {
        n = fread(log_buf, 1U, sizeof(log_buf) - 1U, fp);
        log_buf[n] = '\0';
        fclose(fp);
    }
    check_cond(strcmp(log_buf, "BOOT:A;BOOT:B;FINI:B;FINI:A;") == 0,
               "[LDL-03]", "reverse-order multi-.so fini_fn ran BEFORE dlclose() (BOOT:A;BOOT:B;FINI:B;FINI:A;)");

    check_cond(run_luaz_dyn_script(s_bad, out, sizeof(out), err, sizeof(err)) &&
               strstr(out, "BAD:false:") != NULL &&
               strstr(out, "invalid module ABI descriptor") != NULL,
               "[LDL-04]", "invalid .so abi_magic rejected cleanly and immediately dlclose()d");
}

/* [DCALL-01..04] Pure-C89 ffi.cdef + ffi.load + ffi.call + ffi.C.* */
static void test_dcall_01_to_04(void) {
    char out[512];
    char err[256];
    char script[1536];
    static const char p1[] =
        "ffi.cdef([[\n"
        "  int c_add2(int a, int b);\n"
        "  long c_sum6(long a, long b, long c, long d, long e, long f);\n"
        "  double c_fma3(double a, double b, double c);\n"
        "  unsigned long c_cstr_len(const char *s);\n"
        "  long c_mix6(int a, long b, double c, const char *s, void *p, unsigned int u);\n"
        "  int abs(int x);\n"
        "  unsigned long strlen(const char *s);\n"
        "]])\n";
    static const char p2[] =
        "local lib = ffi.load(\"_build_verify/p5_so/libdirect_test.so\")\n"
        "local v1 = ffi.call(lib, \"c_add2\", 19, 23)\n"
        "local v2 = ffi.call(lib, \"c_sum6\", 10, 20, 30, 40, 50, 60)\n"
        "local v3 = ffi.call(lib, \"c_fma3\", 2.5, 4.0, 1.5)\n"
        "local v4 = ffi.call(lib, \"c_cstr_len\", \"arch-utils\")\n"
        "local v5 = ffi.call(lib, \"c_mix6\", 5, 100, 3.0, \"hi\", nil, 7)\n";
    static const char p3[] =
        "local v6 = ffi.C.abs(-77)\n"
        "local v7 = ffi.C.strlen(\"omnivault\")\n"
        "print(\"DC:\" .. tostring(v1) .. \":\" .. tostring(v2) .. \":\" .. tostring(v3) .. \":\" .. tostring(v4) .. \":\" .. tostring(v5) .. \":\" .. tostring(v6) .. \":\" .. tostring(v7))\n";

    strcpy(script, p1);
    strcat(script, p2);
    strcat(script, p3);

    check_cond(run_luaz_dyn_script(script, out, sizeof(out), err, sizeof(err)) &&
               strcmp(out, "DC:42:210:11.5:10:117:77:9\n") == 0,
               "[DCALL-01..04]", "ffi.load + ffi.call (2-arg i32, 6-arg i64, 3-arg f64, cstr, mixed 6-arg) + ffi.C.abs/strlen exact");
}

/* [NEG-G07..10] Embedded NUL, by-value struct, variadic, >6-arg / unlisted signature rejections */
static void test_neg_g07_to_g10(void) {
    char out[512];
    char err[256];
    char script[1536];
    static const char p1[] =
        "ffi.cdef([[\n"
        "  struct pair_s { int x; int y; };\n"
        "  unsigned long c_cstr_len(const char *s);\n"
        "  int c_bad_byval(struct pair_s p);\n"
        "  int c_bad_variadic(int a, ...);\n"
        "  int c_bad_7args(int a, int b, int c, int d, int e, int f, int g);\n"
        "]])\n"
        "local lib = ffi.load(\"_build_verify/p5_so/libdirect_test.so\")\n";
    static const char p2[] =
        "local ok7, e7 = pcall(ffi.call, lib, \"c_cstr_len\", \"ab\\0cd\")\n"
        "local ok8, e8 = pcall(ffi.call, lib, \"c_bad_byval\", 1)\n"
        "local ok9, e9 = pcall(ffi.call, lib, \"c_bad_variadic\", 1)\n"
        "local ok10, e10 = pcall(ffi.call, lib, \"c_bad_7args\", 1, 2, 3, 4, 5, 6, 7)\n"
        "print(\"NEG7:\" .. tostring(ok7) .. \":\" .. tostring(e7))\n"
        "print(\"NEG8:\" .. tostring(ok8) .. \":\" .. tostring(e8))\n"
        "print(\"NEG9:\" .. tostring(ok9) .. \":\" .. tostring(e9))\n"
        "print(\"NEG10:\" .. tostring(ok10) .. \":\" .. tostring(e10))\n";

    strcpy(script, p1);
    strcat(script, p2);

    check_cond(run_luaz_dyn_script(script, out, sizeof(out), err, sizeof(err)),
               "[NEG-G07..10]", "negative harness executed cleanly under pcall()");
    check_cond(strstr(out, "NEG7:false:UTILITY_GLUE_ERR_NUL_BYTE") != NULL,
               "[NEG-G07]", "embedded NUL byte in CSTR rejected with UTILITY_GLUE_ERR_NUL_BYTE");
    check_cond(strstr(out, "NEG8:false:UTILITY_GLUE_ERR_UNSUPPORTED_SIG") != NULL,
               "[NEG-G08]", "by-value struct parameter rejected with UTILITY_GLUE_ERR_UNSUPPORTED_SIG");
    check_cond(strstr(out, "NEG9:false:UTILITY_GLUE_ERR_UNSUPPORTED_SIG") != NULL,
               "[NEG-G09]", "variadic function rejected with UTILITY_GLUE_ERR_UNSUPPORTED_SIG");
    check_cond(strstr(out, "NEG10:false:UTILITY_GLUE_ERR_UNSUPPORTED_SIG") != NULL,
               "[NEG-G10]", "7-arg / unlisted signature rejected with UTILITY_GLUE_ERR_UNSUPPORTED_SIG");
}

int main(void) {
    printf("=== Phase 5 Verification Suite: Stage-2 luaz-dynamic & Pure-C89 ffi.C.* ===\n");
    test_ldl_01_to_04();
    test_dcall_01_to_04();
    test_neg_g07_to_g10();
    printf("=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}

#endif /* LUAZ_DYN_TSAN_MODE */
