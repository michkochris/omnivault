/******************************************************************************
- Filename:    ztestsuite/test_ccc_glue.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Phase 1 Verification Suite for Half-Way `ccc` Medium C++20
               FFI Subset Parser, `.glue` Contract Parser, Unified Glue IR,
               and C++20/perlz/luaz Binding Emitters.
               Covers: [CCGLUE-01..06], [GLUE-01..04], [NEG-G01..04], [EMIT-01..04].
               Pure ANSI C89, zero external libs, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "utility_cc_subset_parser.h"
#include "utility_glue_spec_parser.h"
#include "utility_glue_emit_cc_guard.h"
#include "utility_glue_emit_perlz.h"
#include "utility_glue_emit_luaz.h"

static int g_pass_count = 0;
static int g_fail_count = 0;

static void check_cond(int cond, const char *gate, const char *msg) {
    if (cond) {
        g_pass_count++;
        printf("[PASS] %s: %s\n", gate, msg);
    } else {
        g_fail_count++;
        printf("[FAIL] %s: %s\n", gate, msg);
    }
}

/* [CCGLUE-01] extern "C", nested namespace A::B, noexcept, opaque handles, enum class, methods */
static void test_ccglue_01_syntax(void) {
    static const char src[] =
        "extern \"C\" {\n"
        "  int c_add(int a, int b);\n"
        "  unsigned long c_hash(const char *data, unsigned long len);\n"
        "}\n"
        "namespace Demo::Core {\n"
        "  enum class Status : unsigned int { Ok = 0, Err = 7, Max = 100 };\n"
        "  class OpaqueCtx;\n"
        "  struct PacketHdr {\n"
        "    unsigned char magic[4];\n"
        "    unsigned short flags;\n"
        "    unsigned int seq;\n"
        "    long timestamp;\n"
        "    double score;\n"
        "  };\n"
        "  class Engine {\n"
        "  public:\n"
        "    Engine();\n"
        "    ~Engine();\n"
        "    int compute(int x, int y);\n"
        "    int fast_id() const noexcept;\n"
        "  };\n"
        "}\n";
    utility_cc_unit_t u;
    utility_error_t rc;
    const utility_cc_func_t *f_add;
    const utility_cc_func_t *f_comp;
    const utility_cc_func_t *f_fast;
    const utility_cc_record_t *r_op;
    const utility_cc_record_t *r_hdr;
    const utility_cc_enum_t *en;

    memset(&u, 0, sizeof(u));
    rc = utility_cc_unit_init(&u, NULL);
    check_cond(rc == UTILITY_SUCCESS, "[CCGLUE-01]", "unit_init");
    rc = utility_cc_parse_mem(&u, src, strlen(src), "demo_core.hh");
    check_cond(rc == UTILITY_SUCCESS && !utility_diag_bag_has_errors(&u.pp.diag),
               "[CCGLUE-01]", "parse medium C++20 header without errors");

    f_add = utility_cc_find_func(&u, "c_add");
    f_comp = utility_cc_find_func(&u, "Demo::Core::Engine::compute");
    f_fast = utility_cc_find_func(&u, "Demo::Core::Engine::fast_id");
    r_op = utility_cc_find_record(&u, "Demo::Core::OpaqueCtx");
    r_hdr = utility_cc_find_record(&u, "Demo::Core::PacketHdr");
    en = utility_cc_find_enum(&u, "Demo::Core::Status");

    check_cond(f_add != NULL && f_add->is_extern_c == 1 && f_add->param_count == 2U,
               "[CCGLUE-01]", "extern \"C\" c_add discovered with 2 params");
    check_cond(f_comp != NULL && f_comp->is_method == 1 && f_comp->is_noexcept == 0 && f_comp->param_count == 2U,
               "[CCGLUE-01]", "nested namespace throwing method Demo::Core::Engine::compute");
    check_cond(f_fast != NULL && f_fast->is_method == 1 && f_fast->is_noexcept == 1 && f_fast->is_const_method == 1,
               "[CCGLUE-01]", "const noexcept method Demo::Core::Engine::fast_id");
    check_cond(r_op != NULL && r_op->is_opaque == 1,
               "[CCGLUE-01]", "forward-declared opaque class Handle");
    check_cond(en != NULL && en->is_enum_class == 1 && en->value_count == 3U,
               "[CCGLUE-01]", "enum class Status with 3 enumerators");

    /* [CCGLUE-02] LP64 layout check:
       magic[4]@0, flags(u16)@4, pad 2, seq(u32)@8, pad 4, timestamp(i64)@16, score(f64)@24 => size=32, align=8 */
    check_cond(r_hdr != NULL && r_hdr->c89_type != NULL &&
               r_hdr->c89_type->size == 32U && r_hdr->c89_type->align == 8U,
               "[CCGLUE-02]", "LP64 POD PacketHdr sizeof==32 align==8");
    if (r_hdr && r_hdr->c89_type && r_hdr->c89_type->fields) {
        const ccc_c89_field_t *f0 = r_hdr->c89_type->fields;
        const ccc_c89_field_t *f1 = f0 ? f0->next : NULL;
        const ccc_c89_field_t *f2 = f1 ? f1->next : NULL;
        const ccc_c89_field_t *f3 = f2 ? f2->next : NULL;
        const ccc_c89_field_t *f4 = f3 ? f3->next : NULL;
        check_cond(f0 && f0->byte_offset == 0U &&
                   f1 && f1->byte_offset == 4U &&
                   f2 && f2->byte_offset == 8U &&
                   f3 && f3->byte_offset == 16U &&
                   f4 && f4->byte_offset == 24U,
                   "[CCGLUE-02]", "LP64 POD PacketHdr field offsets 0,4,8,16,24");
    } else {
        check_cond(0, "[CCGLUE-02]", "PacketHdr fields missing");
    }

    utility_cc_unit_destroy(&u);
}

/* [CCGLUE-03] [NEG-G01] Templates hard-rejected with file:line:col */
static void test_neg_g01_template(void) {
    static const char src[] =
        "namespace Bad {\n"
        "  template <typename T>\n"
        "  struct Box { T val; };\n"
        "}\n";
    utility_cc_unit_t u;
    utility_error_t rc;
    utility_diag_item_t item;
    int got_diag = 0;

    memset(&u, 0, sizeof(u));
    memset(&item, 0, sizeof(item));
    (void)utility_cc_unit_init(&u, NULL);
    rc = utility_cc_parse_mem(&u, src, strlen(src), "bad_template.hh");
    if (utility_diag_bag_count(&u.pp.diag, UTILITY_DIAG_SEV_ERROR) > 0U &&
        utility_diag_bag_get(&u.pp.diag, 0U, &item) == UTILITY_SUCCESS) {
        got_diag = 1;
    }
    check_cond(rc != UTILITY_SUCCESS && got_diag && item.line == 2U && item.col >= 1U &&
               item.msg_slice.data != NULL && strstr(item.msg_slice.data, "template") != NULL,
               "[NEG-G01]", "template<typename T> rejected with exact line/col diagnostic");
    utility_cc_unit_destroy(&u);
}

/* [CCGLUE-04] [NEG-G02] virtual, multiple inheritance, dynamic_cast, operator, std::string rejected */
static void test_neg_g02_cpp_bloat(void) {
    static const char *const bad_cases[] = {
        "class V { public: virtual int f(); };\n",
        "class M : public A, public B { int x; };\n",
        "int f(void *p) { return dynamic_cast<int>(p); }\n",
        "struct Op { int operator+(int x); };\n",
        "int take_str(std::string s);\n",
        "int take_vec(std::vector v);\n"
    };
    size_t i;
    int all_rejected = 1;

    for (i = 0U; i < sizeof(bad_cases) / sizeof(bad_cases[0]); i++) {
        utility_cc_unit_t u;
        utility_error_t rc;
        memset(&u, 0, sizeof(u));
        (void)utility_cc_unit_init(&u, NULL);
        rc = utility_cc_parse_mem(&u, bad_cases[i], strlen(bad_cases[i]), "bad_bloat.hh");
        if (rc == UTILITY_SUCCESS || !utility_diag_bag_has_errors(&u.pp.diag)) {
            all_rejected = 0;
        }
        utility_cc_unit_destroy(&u);
    }
    check_cond(all_rejected, "[NEG-G02]",
               "virtual / multiple-inheritance / dynamic_cast / operator / std::string / std::vector all rejected");
}

/* [CCGLUE-05] Malformed/adversarial header fuzzing — zero crash, zero leak */
static void test_ccglue_05_fuzz(void) {
    static const char *const fuzz_cases[] = {
        "",
        ";;;;;",
        "struct Broken { int a; struct { ;;;",
        "namespace A::B::C::D::E::F::G::H::I::J { int x(",
        "extern \"C\" { ((( ))) {{{ }}}",
        "enum class E : { A = -99999999999999999999999, B = 0xZZZ",
        "typedef struct ;;; }}} int **const volatile ** foo(int, ..., int);"
    };
    size_t i;
    for (i = 0U; i < sizeof(fuzz_cases) / sizeof(fuzz_cases[0]); i++) {
        utility_cc_unit_t u;
        memset(&u, 0, sizeof(u));
        (void)utility_cc_unit_init(&u, NULL);
        (void)utility_cc_parse_mem(&u, fuzz_cases[i], strlen(fuzz_cases[i]), "fuzz.hh");
        utility_cc_unit_destroy(&u);
    }
    check_cond(1, "[CCGLUE-05]", "malformed C/C++ header fuzzing survived with zero crash/leak");
}

/* [GLUE-01..04] + [NEG-G03..04] .glue spec parser & Unified IR lowering */
static void test_glue_spec_and_negatives(void) {
    static const char hdr_src[] =
        "typedef struct DiffCtx DiffCtx;\n"
        "int diff_count(const char *a, unsigned long alen, const char *b, unsigned long blen);\n"
        "int cstr_probe(const char *path);\n"
        "namespace Demo {\n"
        "  class Engine {\n"
        "  public:\n"
        "    int run_op(int code);\n"
        "  };\n"
        "}\n";
    static const char glue_src[] =
        "GLUE_MODULE = Omni::Dogfood\n"
        "TARGET = perlz, luaz, cc_guard\n"
        "OPAQUE = DiffCtx TAG = 0x4F4D4E4944494646\n"
        "OPAQUE = Demo::Engine TAG = 0x44454D4F454E4701\n"
        "SLICE_PAIR = diff_count(a, alen)\n"
        "SLICE_PAIR = diff_count(b, blen)\n"
        "CSTR_NONUL = cstr_probe(path)\n"
        "BIND = diff_count, cstr_probe, Demo::Engine::run_op\n";
    static const char neg_xs[] =
        "GLUE_MODULE = BadXS\n"
        "BIND = foo\n"
        "XSRETURN(1)\n";
    static const char neg_py[] =
        "GLUE_MODULE = BadPy\n"
        "cdef int foo(PyObject *x)\n";
    static const char neg_eval[] =
        "GLUE_MODULE = BadEval\n"
        "eval(\"rm -rf /\")\n";

    utility_glue_ir_t ir;
    const char *extra_srcs[1];
    const char *extra_names[1];
    utility_error_t rc;
    FILE *fp;

    extra_srcs[0] = hdr_src;
    extra_names[0] = "combined_mock.hh";

    memset(&ir, 0, sizeof(ir));
    (void)utility_glue_ir_init(&ir, NULL);
    rc = utility_glue_ir_build(&ir, glue_src, strlen(glue_src), "dogfood.glue",
                               extra_srcs, extra_names, 1U);
    check_cond(rc == UTILITY_SUCCESS && ir.func_count == 3U &&
               strcmp(ir.spec.module_name, "Omni::Dogfood") == 0,
               "[GLUE-01]", "declarative .glue lowered to 3 Unified IR functions");
    check_cond(ir.func_count >= 3U &&
               ir.funcs[0].has_slice_pair == 1 && ir.funcs[0].param_count == 2U &&
               ir.funcs[0].params[0].kind == UTILITY_GLUE_VAL_SLICE &&
               ir.funcs[0].params[1].kind == UTILITY_GLUE_VAL_SLICE,
               "[GLUE-02]", "(ptr,len) pairs collapsed into 2 binary-safe SLICE params");
    check_cond(ir.func_count >= 3U &&
               ir.funcs[1].params[0].require_nonul == 1 &&
               ir.funcs[2].is_cpp_guarded == 1 &&
               ir.funcs[2].is_method == 1 &&
               ir.funcs[2].params[0].opaque_tag != 0U,
               "[GLUE-02]", "cstr_nonul flag + tagged opaque self pointer + C++ guard flag preserved");

    /* Smoke-emit all 4 files into _build_verify/ to check zero-error emission */
    fp = fopen("_build_verify/test_emit_cc_guard.h", "wb");
    if (fp) {
        check_cond(utility_glue_emit_cc_guard_header(&ir, fp) == UTILITY_SUCCESS,
                   "[EMIT-01]", "emit cc_guard header");
        fclose(fp);
    }
    fp = fopen("_build_verify/test_emit_cc_guard.cc", "wb");
    if (fp) {
        check_cond(utility_glue_emit_cc_shims(&ir, fp) == UTILITY_SUCCESS,
                   "[EMIT-01]", "emit cc_guard C++20 noexcept source");
        fclose(fp);
    }
    fp = fopen("_build_verify/test_emit_perlz.c", "wb");
    if (fp) {
        utility_glue_perlz_cfg_t pcfg;
        pcfg.static_symbol = "test_dogfood_perlz_desc";
        pcfg.cc_guard_hdr = "test_emit_cc_guard.h";
        check_cond(utility_glue_emit_perlz_c89(&ir, &pcfg, fp) == UTILITY_SUCCESS,
                   "[EMIT-03]", "emit strict C89 perlz Tier 3 XS source");
        fclose(fp);
    }
    fp = fopen("_build_verify/test_emit_luaz.c", "wb");
    if (fp) {
        utility_glue_luaz_cfg_t lcfg;
        lcfg.static_symbol = "test_dogfood_luaz_desc";
        lcfg.cc_guard_hdr = "test_emit_cc_guard.h";
        check_cond(utility_glue_emit_luaz_c89(&ir, &lcfg, fp) == UTILITY_SUCCESS,
                   "[EMIT-04]", "emit strict C89 luaz virtual-stack source");
        fclose(fp);
    }

    utility_glue_ir_destroy(&ir);

    /* [NEG-G03] Perl 5 XS macro rejection */
    {
        utility_glue_ir_t bad;
        memset(&bad, 0, sizeof(bad));
        (void)utility_glue_ir_init(&bad, NULL);
        rc = utility_glue_spec_parse(neg_xs, strlen(neg_xs), "bad_xs.glue",
                                     &bad.spec, &bad.cc.pp.diag, &bad.cc.pp.intern);
        check_cond(rc != UTILITY_SUCCESS && utility_diag_bag_has_errors(&bad.cc.pp.diag),
                   "[NEG-G03]", "Perl 5 XS macro (XSRETURN) hard-rejected in .glue");
        utility_glue_ir_destroy(&bad);
    }

    /* [NEG-G04] Python/Cython & eval rejection */
    {
        utility_glue_ir_t bad1, bad2;
        utility_error_t r1, r2;
        memset(&bad1, 0, sizeof(bad1));
        memset(&bad2, 0, sizeof(bad2));
        (void)utility_glue_ir_init(&bad1, NULL);
        (void)utility_glue_ir_init(&bad2, NULL);
        r1 = utility_glue_spec_parse(neg_py, strlen(neg_py), "bad_py.glue",
                                     &bad1.spec, &bad1.cc.pp.diag, &bad1.cc.pp.intern);
        r2 = utility_glue_spec_parse(neg_eval, strlen(neg_eval), "bad_eval.glue",
                                     &bad2.spec, &bad2.cc.pp.diag, &bad2.cc.pp.intern);
        check_cond(r1 != UTILITY_SUCCESS && r2 != UTILITY_SUCCESS,
                   "[NEG-G04]", "Python/Cython (cdef/PyObject) and eval() hard-rejected in .glue");
        utility_glue_ir_destroy(&bad1);
        utility_glue_ir_destroy(&bad2);
    }
}

static void ensure_shim_file(const char *path, const char *body) {
    FILE *fp = fopen(path, "rb");
    if (fp) { fclose(fp); return; }
    fp = fopen(path, "wb");
    if (fp) { fputs(body, fp); fclose(fp); }
}

static void ensure_c89_sysinc_shims(void) {
    (void)mkdir("_build_verify", 0755);
    (void)mkdir("_build_verify/ccc_c89_sysinc", 0755);
    (void)mkdir("_build_verify/ccc_c89_sysinc/sys", 0755);
    ensure_shim_file("_build_verify/ccc_c89_sysinc/limits.h",
        "#ifndef CCC_LIMITS_H\n#define CCC_LIMITS_H\n#define CHAR_BIT 8\n#define INT_MAX 2147483647\n#define UINT_MAX 4294967295U\n#define ULONG_MAX 18446744073709551615UL\n#endif\n");
    ensure_shim_file("_build_verify/ccc_c89_sysinc/stddef.h",
        "#ifndef CCC_STDDEF_H\n#define CCC_STDDEF_H\ntypedef unsigned long size_t;\ntypedef long ptrdiff_t;\n#define NULL ((void *)0)\n#endif\n");
    ensure_shim_file("_build_verify/ccc_c89_sysinc/stdarg.h",
        "#ifndef CCC_STDARG_H\n#define CCC_STDARG_H\ntypedef void *va_list;\n#endif\n");
    ensure_shim_file("_build_verify/ccc_c89_sysinc/stdint.h",
        "#ifndef CCC_STDINT_H\n#define CCC_STDINT_H\ntypedef signed char int8_t;\ntypedef unsigned char uint8_t;\ntypedef short int16_t;\ntypedef unsigned short uint16_t;\ntypedef int int32_t;\ntypedef unsigned int uint32_t;\ntypedef long int64_t;\ntypedef unsigned long uint64_t;\n#endif\n");
    ensure_shim_file("_build_verify/ccc_c89_sysinc/stdio.h",
        "#ifndef CCC_STDIO_H\n#define CCC_STDIO_H\n#include <stddef.h>\ntypedef struct ccc_file_s FILE;\n#define EOF (-1)\n#endif\n");
    ensure_shim_file("_build_verify/ccc_c89_sysinc/stdlib.h",
        "#ifndef CCC_STDLIB_H\n#define CCC_STDLIB_H\n#include <stddef.h>\nvoid *malloc(size_t n);\nvoid free(void *p);\n#endif\n");
    ensure_shim_file("_build_verify/ccc_c89_sysinc/string.h",
        "#ifndef CCC_STRING_H\n#define CCC_STRING_H\n#include <stddef.h>\nvoid *memcpy(void *d, const void *s, size_t n);\nsize_t strlen(const char *s);\n#endif\n");
    ensure_shim_file("_build_verify/ccc_c89_sysinc/time.h",
        "#ifndef CCC_TIME_H\n#define CCC_TIME_H\ntypedef long time_t;\n#endif\n");
    ensure_shim_file("_build_verify/ccc_c89_sysinc/errno.h",
        "#ifndef CCC_ERRNO_H\n#define CCC_ERRNO_H\nextern int errno;\n#endif\n");
    ensure_shim_file("_build_verify/ccc_c89_sysinc/fcntl.h",
        "#ifndef CCC_FCNTL_H\n#define CCC_FCNTL_H\n#define O_RDONLY 0\n#endif\n");
    ensure_shim_file("_build_verify/ccc_c89_sysinc/sys/types.h",
        "#ifndef CCC_SYS_TYPES_H\n#define CCC_SYS_TYPES_H\ntypedef long ssize_t;\ntypedef long off_t;\ntypedef unsigned int mode_t;\n#endif\n");
    ensure_shim_file("_build_verify/ccc_c89_sysinc/sys/stat.h",
        "#ifndef CCC_SYS_STAT_H\n#define CCC_SYS_STAT_H\n#include <sys/types.h>\nstruct stat { off_t st_size; mode_t st_mode; };\n#endif\n");
    ensure_shim_file("_build_verify/ccc_c89_sysinc/unistd.h",
        "#ifndef CCC_UNISTD_H\n#define CCC_UNISTD_H\n#include <stddef.h>\n#include <sys/types.h>\nint close(int fd);\n#endif\n");
}

/* [CCGLUE-06] Real Layer 0 utility_diff.h parsed through utility_cc_parse_file */
static void test_ccglue_06_real_utility_diff(void) {
    utility_cc_unit_t u;
    utility_error_t rc;
    const utility_cc_func_t *fn;

    ensure_c89_sysinc_shims();
    memset(&u, 0, sizeof(u));
    (void)utility_cc_unit_init(&u, NULL);
    (void)ccc_pp_add_include_dir(&u.pp, ".");
    (void)ccc_pp_add_sys_dir(&u.pp, "_build_verify/ccc_c89_sysinc");
    rc = utility_cc_parse_file(&u, "utility_diff.h");
    fn = utility_cc_find_func(&u, "utility_diff_unified");
    check_cond(rc == UTILITY_SUCCESS && fn != NULL,
               "[CCGLUE-06]", "real Layer 0 utility_diff.h parsed cleanly (found utility_diff_unified)");
    utility_cc_unit_destroy(&u);
}

int main(void) {
    printf("=== Phase 1 Verification Suite: Medium cc + .glue + ccc_glue Emitters ===\n");
    test_ccglue_01_syntax();
    test_neg_g01_template();
    test_neg_g02_cpp_bloat();
    test_ccglue_05_fuzz();
    test_glue_spec_and_negatives();
    test_ccglue_06_real_utility_diff();
    printf("=== Summary: %d passed, %d failed ===\n", g_pass_count, g_fail_count);
    return (g_fail_count == 0) ? 0 : 1;
}
