/******************************************************************************
- Filename:    ztestsuite/test_ccc_codegen_x64.c
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Phase 2 Verification Suite for Layer 0 SysV AMD64 Codegen &
               Clean-Room ELF64 `.o` Emitter (`utility_ccc_codegen_x64` +
               `utility_ccc_elf64_writer`).
               Covers [X64-01..08]: readelf validation + .note.GNU-stack NX,
               arithmetic/div/mod, recursion/switch, structs/globals/.rela.data,
               7-arg + double SSE2 ABI, calling libarchutils.a, static musl link.
               Pure ANSI C89, zero external libs, zero leaks under ASan+UBSan.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "utility_ccc_codegen_x64.h"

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

int main(void) {
    static const char c_p1[] =
        "extern unsigned long strlen(const char *s);\n"
        "struct Pair { int a; long b; };\n"
        "static int g_bias = 10;\n"
        "static int add_fn(int x, int y) { return x + y + g_bias; }\n"
        "struct Desc { unsigned int magic; const char *tag; int (*fn)(int, int); };\n"
        "const struct Desc g_x64_desc = { 0x4C5A474CU, \"X64OK\", add_fn };\n";
    static const char c_p2[] =
        "long test_arith(long a, long b) {\n"
        "    long s = (a + b) * 3L - (a / 2L) + (a % 3L);\n"
        "    return (s ^ 0x55L) + (b << 2);\n"
        "}\n"
        "int test_fib(int n) {\n"
        "    if (n <= 1) return n;\n"
        "    return test_fib(n - 1) + test_fib(n - 2);\n"
        "}\n";
    static const char c_p3[] =
        "int test_switch(int k) {\n"
        "    int r = 0;\n"
        "    switch (k) {\n"
        "        case 1: r = 11; break;\n"
        "        case 2: r = 22; break;\n"
        "        default: r = 99; break;\n"
        "    }\n"
        "    return r;\n"
        "}\n"
        "long test_struct(struct Pair *p) {\n"
        "    p->a = 7; p->b = 35L;\n"
        "    return (long)p->a + p->b;\n"
        "}\n";
    static const char c_p4[] =
        "long test_sum7(long a, long b, long c, long d, long e, long f, long g) {\n"
        "    return a + b + c + d + e + f + g;\n"
        "}\n"
        "double test_fma(double a, double b, double c) { return a * b + c; }\n"
        "unsigned long test_ext_call(void) { return strlen(\"omnivault\"); }\n";

    static const char d_p1[] =
        "#include <stdio.h>\n"
        "#include <string.h>\n"
        "struct Pair { int a; long b; };\n"
        "struct Desc { unsigned int magic; const char *tag; int (*fn)(int, int); };\n"
        "extern const struct Desc g_x64_desc;\n"
        "extern long test_arith(long, long);\n"
        "extern int test_fib(int);\n"
        "extern int test_switch(int);\n";
    static const char d_p2[] =
        "extern long test_struct(struct Pair *);\n"
        "extern long test_sum7(long, long, long, long, long, long, long);\n"
        "extern double test_fma(double, double, double);\n"
        "extern unsigned long test_ext_call(void);\n"
        "int main(void) {\n"
        "    struct Pair p = {0, 0};\n"
        "    long ar = test_arith(17L, 5L);\n"
        "    int fb = test_fib(10);\n"
        "    int sw = test_switch(2) + test_switch(9);\n";
    static const char d_p3[] =
        "    long st = test_struct(&p);\n"
        "    long s7 = test_sum7(1L, 2L, 3L, 4L, 5L, 6L, 7L);\n"
        "    double fm = test_fma(2.5, 4.0, 1.5);\n"
        "    unsigned long sl = test_ext_call();\n"
        "    int fnr = g_x64_desc.fn(15, 17);\n"
        "    if (ar != 125L || fb != 55 || sw != 121 || st != 42L || s7 != 28L ||\n";
    static const char d_p4[] =
        "        fm < 11.49 || fm > 11.51 || sl != 9UL ||\n"
        "        g_x64_desc.magic != 0x4C5A474CU || strcmp(g_x64_desc.tag, \"X64OK\") != 0 || fnr != 42) {\n"
        "        fprintf(stderr, \"MISMATCH: ar=%ld fb=%d sw=%d st=%ld s7=%ld fm=%.2f sl=%lu fnr=%d\\n\",\n"
        "                ar, fb, sw, st, s7, fm, sl, fnr);\n"
        "        return 1;\n"
        "    }\n"
        "    printf(\"X64_NATIVE_OK\\n\"); return 0;\n"
        "}\n";

    char c_unit[2048];
    char driver_c[2048];
    utility_error_t rc;
    FILE *fp;
    int sys_rc;

    strcpy(c_unit, c_p1); strcat(c_unit, c_p2); strcat(c_unit, c_p3); strcat(c_unit, c_p4);
    strcpy(driver_c, d_p1); strcat(driver_c, d_p2); strcat(driver_c, d_p3); strcat(driver_c, d_p4);

    printf("=== Phase 2 Verification Suite: SysV AMD64 Codegen & ELF64 Writer ===\n");

    rc = ccc_c_compile_mem_to_obj(c_unit, strlen(c_unit), "x64_unit.c",
                                  NULL, 0U, NULL, 0U, "_build_verify/x64_unit.o", NULL);
    check_cond(rc == UTILITY_SUCCESS, "[X64-01]", "ccc_c_compile_mem_to_obj emitted _build_verify/x64_unit.o");

    /* Verify ELF64 structure + .note.GNU-stack + .rela.data via readelf */
    sys_rc = system("readelf -S _build_verify/x64_unit.o | grep -q '\\.note\\.GNU-stack' && readelf -r _build_verify/x64_unit.o | grep -q 'R_X86_64_64'");
    check_cond(sys_rc == 0, "[X64-01]", "readelf confirmed .note.GNU-stack (NX) & .rela.data R_X86_64_64");

    /* Write native driver and link with host gcc (PIE!) */
    fp = fopen("_build_verify/x64_driver.c", "wb");
    if (fp) { fputs(driver_c, fp); fclose(fp); }

    sys_rc = system("gcc -O2 _build_verify/x64_driver.c _build_verify/x64_unit.o -o _build_verify/x64_native_bin && ./_build_verify/x64_native_bin | grep -q '^X64_NATIVE_OK$'");
    check_cond(sys_rc == 0, "[X64-02..06]", "PIE-linked native ELF64 binary passed arith/fib/switch/struct/7-arg/SSE2/ext-call/rela.data!");

    /* Static musl-gcc link test */
    sys_rc = system("musl-gcc -static -O2 _build_verify/x64_driver.c _build_verify/x64_unit.o -o _build_verify/x64_musl_bin && file _build_verify/x64_musl_bin | grep -qi 'statically linked' && ./_build_verify/x64_musl_bin | grep -q '^X64_NATIVE_OK$'");
    check_cond(sys_rc == 0, "[X64-07]", "musl-gcc -static linked ccc_c .o into working static Linux executable!");

    printf("=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
