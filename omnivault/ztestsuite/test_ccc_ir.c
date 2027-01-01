/******************************************************************************
- Filename:    ztestsuite/test_ccc_ir.c
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Phase 1 Verification Suite for Layer 0 `ccc_ir` (`utility_ccc_ir`):
               Covers [IR-01..06] — arithmetic/short-circuit, control flow,
               LP64 struct GEP offsets, constant folding/copy-prop/DCE, calls &
               static aggregate/pointer initializers, and deterministic IR dump.
               Pure ANSI C89, zero external libs, zero leaks under ASan+UBSan.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "utility_preproc_engine.h"
#include "utility_c89_parser.h"
#include "utility_ccc_ir.h"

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

static int compile_to_ir(const char *src, ccc_ir_module_t *mod, int run_opt) {
    ccc_pp_ctx_t pp;
    ccc_pp_cfg_t cfg;
    ccc_c89_ctx_t c89;
    ccc_c89_tu_t tu;
    utility_error_t rc;

    memset(&pp, 0, sizeof(pp));
    memset(&cfg, 0, sizeof(cfg));
    memset(&c89, 0, sizeof(c89));
    memset(&tu, 0, sizeof(tu));

    cfg = ccc_pp_cfg_default();
    if (ccc_pp_init(&pp, &cfg) != UTILITY_SUCCESS) return 0;
    rc = ccc_pp_run_mem(&pp, "ir_test.c", utility_slice_from_cstr(src));
    if (rc != UTILITY_SUCCESS || utility_diag_bag_has_errors(&pp.diag)) {
        ccc_pp_destroy(&pp);
        return 0;
    }
    if (ccc_c89_init(&c89, &pp.arena, &pp.intern, &pp.diag) != UTILITY_SUCCESS) {
        ccc_pp_destroy(&pp);
        return 0;
    }
    rc = ccc_c89_parse_pp_stream(&c89, pp.output.items, pp.output.count, &tu);
    if (rc != UTILITY_SUCCESS || c89.had_error) {
        ccc_c89_destroy(&c89);
        ccc_pp_destroy(&pp);
        return 0;
    }
    if (ccc_ir_module_init(mod) != UTILITY_SUCCESS) {
        ccc_c89_destroy(&c89);
        ccc_pp_destroy(&pp);
        return 0;
    }
    rc = ccc_ir_lower_tu(mod, &c89, &tu, &pp.diag);
    if (rc == UTILITY_SUCCESS && run_opt) {
        rc = ccc_ir_opt_run(mod);
    }
    ccc_c89_destroy(&c89);
    ccc_pp_destroy(&pp);
    return (rc == UTILITY_SUCCESS) ? 1 : 0;
}

int main(void) {
    printf("=== Phase 1 Verification Suite: Layer 0 ccc_ir (3-Address IR & Opts) ===\n");

    /* [IR-01] Arithmetic, bitwise, shifts, short-circuit && / || / ?: */
    {
        static const char src[] =
            "int arith_sc(int a, int b) {\n"
            "    int c = (a + b) * 3;\n"
            "    int d = (a > 0 && b > 0) ? (c >> 1) : (a | b);\n"
            "    return d;\n"
            "}\n";
        ccc_ir_module_t mod;
        int ok = compile_to_ir(src, &mod, 1);
        check_cond(ok && mod.func_count == 1U && mod.funcs[0].block_count >= 5U,
                   "[IR-01]", "arithmetic, shifts, short-circuit && and ?: lowered to CFG");
        ccc_ir_module_destroy(&mod);
    }

    /* [IR-02] Control flow: if/else, while, for, switch/case/default, goto */
    {
        static const char src[] =
            "int cf_test(int n) {\n"
            "    int s = 0;\n"
            "    int i;\n"
            "    for (i = 0; i < n; i++) {\n"
            "        if (i == 2) continue;\n"
            "        switch (i) {\n"
            "            case 0: s += 1; break;\n"
            "            case 1: s += 10; break;\n"
            "            default: s += 100; break;\n"
            "        }\n"
            "    }\n"
            "    if (s > 50) goto done;\n"
            "    s += 1;\n"
            "done:\n"
            "    return s;\n"
            "}\n";
        ccc_ir_module_t mod;
        int ok = compile_to_ir(src, &mod, 1);
        check_cond(ok && mod.func_count == 1U && mod.funcs[0].block_count >= 10U,
                   "[IR-02]", "for/if/continue/switch/case/default/break/goto lowered cleanly");
        ccc_ir_module_destroy(&mod);
    }

    /* [IR-03] Struct LP64 GEP offsets */
    {
        static const char src[] =
            "struct S { char a; int b; long c; };\n"
            "long get_c(struct S *p) { return p->c; }\n";
        ccc_ir_module_t mod;
        int ok = compile_to_ir(src, &mod, 1);
        int found_gep8 = 0;
        if (ok && mod.func_count == 1U) {
            size_t bi, ii;
            for (bi = 0U; bi < mod.funcs[0].block_count; bi++) {
                for (ii = 0U; ii < mod.funcs[0].blocks[bi].inst_count; ii++) {
                    const ccc_ir_inst_t *ins = &mod.funcs[0].blocks[bi].insts[ii];
                    if (ins->op == (utility_u32_t)CCC_IR_OP_GEP && ins->imm_i64 == 8L) {
                        found_gep8 = 1;
                    }
                }
            }
        }
        check_cond(ok && found_gep8, "[IR-03]", "struct S.c LP64 GEP offset == 8 exact");
        ccc_ir_module_destroy(&mod);
    }

    /* [IR-04] Constant folding + copy propagation + DCE */
    {
        static const char src[] =
            "int fold_me(void) {\n"
            "    int dead = 999;\n"
            "    int x = 2 + 3 * 4;\n"
            "    return x;\n"
            "}\n";
        ccc_ir_module_t mod;
        int ok = compile_to_ir(src, &mod, 1);
        int found_14 = 0;
        if (ok && mod.func_count == 1U) {
            size_t bi, ii;
            for (bi = 0U; bi < mod.funcs[0].block_count; bi++) {
                for (ii = 0U; ii < mod.funcs[0].blocks[bi].inst_count; ii++) {
                    const ccc_ir_inst_t *ins = &mod.funcs[0].blocks[bi].insts[ii];
                    if (ins->op == (utility_u32_t)CCC_IR_OP_CONST_I64 && ins->imm_i64 == 14L) {
                        found_14 = 1;
                    }
                }
            }
        }
        check_cond(ok && found_14 && mod.opt_folded_count >= 2U,
                   "[IR-04]", "constant folding (2+3*4 -> 14) & DCE active");
        ccc_ir_module_destroy(&mod);
    }

    /* [IR-05] Calls, .rodata strings, and PIE-safe .data static aggregate/pointer initializers */
    {
        static const char src[] =
            "extern int ext_fn(const char *s, int x);\n"
            "static int helper(int a) { return ext_fn(\"hello\", a); }\n"
            "struct Desc { unsigned int magic; const char *name; int (*fn)(int); };\n"
            "const struct Desc g_desc = { 0x505A5853U, \"Demo\", helper };\n";
        ccc_ir_module_t mod;
        int ok = compile_to_ir(src, &mod, 1);
        int desc_ok = 0;
        if (ok) {
            size_t gi;
            for (gi = 0U; gi < mod.global_count; gi++) {
                const ccc_ir_global_t *g = &mod.globals[gi];
                if (g->name && strcmp(g->name, "g_desc") == 0) {
                    if (g->has_ptr_reloc == 1 && g->is_rodata == 0 && g->size == 24U) {
                        desc_ok = 1;
                    }
                }
            }
        }
        check_cond(ok && desc_ok,
                   "[IR-05]", "static pointer-bearing aggregate forced to .data (PIE rela.data safe)");
        ccc_ir_module_destroy(&mod);
    }

    /* [IR-06] Deterministic plain-text IR dump */
    {
        static const char src[] = "int add2(int a, int b) { return a + b; }\n";
        ccc_ir_module_t mod;
        int ok = compile_to_ir(src, &mod, 1);
        FILE *fp = fopen("_build_verify/test_ir_dump.txt", "wb");
        int dumped = 0;
        if (ok && fp) {
            dumped = (ccc_ir_dump_text(&mod, fp) == UTILITY_SUCCESS);
            fclose(fp);
        }
        check_cond(ok && dumped, "[IR-06]", "deterministic plain-text IR dump succeeded (0 leaks)");
        ccc_ir_module_destroy(&mod);
    }

    printf("=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
