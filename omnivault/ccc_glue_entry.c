/******************************************************************************
- Filename:    ccc_glue_entry.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Standalone `ccc_glue` CLI Driver (Clean-Room Mini-SWIG for C89 &
               Medium C++20 FFI Subset -> perlz Tier 3 XS, luaz virtual stack,
               and C++20 extern "C" noexcept shims + static_assert locks).
               ZERO libdl, ZERO -pthread, ZERO libstdc++.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "utility_glue_emit_cc_guard.h"
#include "utility_glue_emit_perlz.h"
#include "utility_glue_emit_luaz.h"
#include "utility_ccc_codegen_x64.h"

static int glue_use_color(FILE *out) {
    const char *no_color = getenv("NO_COLOR");
    if (no_color && no_color[0] != '\0') return 0;
    return isatty(fileno(out)) ? 1 : 0;
}

static void glue_print_help(FILE *out) {
    int col = glue_use_color(out);
    const char *c = col ? "\033[1;36m" : "";
    const char *w = col ? "\033[1;97m" : "";
    const char *r = col ? "\033[0m"    : "";

    fprintf(out, "%s[%s %sccc_glue_v1.0.0%s %s|%s %sClean-Room C89/C++20 Multi-VM Binding Generator%s %s|%s %sGPLv3%s %s]%s\n",
            c, r, w, r, c, r, w, r, c, r, w, r, c, r);
    fprintf(out, "\n%sUsage:%s\n", w, r);
    fprintf(out, "  %sccc_glue%s %s--spec <file.glue> [options]%s\n\n", c, r, w, r);
    fprintf(out, "%sOptions:%s\n", w, r);
    fprintf(out, "  %s--spec <file.glue>%s       %sDeclarative glue specification%s\n", c, r, w, r);
    fprintf(out, "  %s--check-cpp <file.hh>%s    %sValidate medium C++20 FFI header only%s\n", c, r, w, r);
    fprintf(out, "  %s-I <dir>%s                 %sAdd header include directory%s\n", c, r, w, r);
    fprintf(out, "  %s-isystem <dir>%s           %sAdd system include directory%s\n", c, r, w, r);
    fprintf(out, "  %s--emit-perlz <out.c>%s     %sEmit strict C89 perlz Tier 3 XS bindings%s\n", c, r, w, r);
    fprintf(out, "  %s--emit-luaz <out.c>%s      %sEmit strict C89 luaz virtual-stack bindings%s\n", c, r, w, r);
    fprintf(out, "  %s--compile-ccc%s            %sCompile emitted C89 bindings natively via ccc_c -> ELF64 .o%s\n", c, r, w, r);
    fprintf(out, "  %s--compile-perlz-obj <o>%s  %sEmit & natively compile perlz binding ELF64 .o%s\n", c, r, w, r);
    fprintf(out, "  %s--compile-luaz-obj <o>%s   %sEmit & natively compile luaz binding ELF64 .o%s\n", c, r, w, r);
    fprintf(out, "  %s--emit-cc-guard <out.cc>%s %sEmit C++20 extern \"C\" noexcept shims%s\n", c, r, w, r);
    fprintf(out, "  %s--emit-cc-header <out.h>%s %sEmit C89/C++20 guard header + static_asserts%s\n", c, r, w, r);
    fprintf(out, "  %s--static-symbol <sym>%s    %sOverride exported module descriptor symbol%s\n", c, r, w, r);
    fprintf(out, "  %s--cc-guard-hdr <name.h>%s  %sInclude path for C++ guard header in emitted .c%s\n", c, r, w, r);
    fprintf(out, "  %s-h, --help%s               %sShow this help message%s\n", c, r, w, r);
}

static char *glue_read_all_file(const char *path, size_t *out_len) {
    FILE *fp;
    long sz;
    char *buf;
    size_t n;

    fp = fopen(path, "rb");
    if (!fp) return NULL;
    if (fseek(fp, 0L, SEEK_END) != 0) { fclose(fp); return NULL; }
    sz = ftell(fp);
    if (sz < 0L || fseek(fp, 0L, SEEK_SET) != 0) { fclose(fp); return NULL; }
    buf = (char *)malloc((size_t)sz + 1U);
    if (!buf) { fclose(fp); return NULL; }
    n = (sz > 0L) ? fread(buf, 1U, (size_t)sz, fp) : 0U;
    buf[n] = '\0';
    fclose(fp);
    if (out_len) *out_len = n;
    return buf;
}

static void glue_print_diags(const utility_diag_bag_t *bag) {
    utility_u32_t i;
    char line[512];
    for (i = 0U; i < bag->count; i++) {
        if (utility_diag_bag_format_line(bag, i, line, sizeof(line), NULL) == UTILITY_SUCCESS) {
            fprintf(stderr, "%s\n", line);
        }
    }
}

int main(int argc, char **argv) {
    const char *spec_path = NULL;
    const char *check_cpp = NULL;
    const char *out_perlz = NULL;
    const char *out_luaz = NULL;
    const char *out_perlz_obj = NULL;
    const char *out_luaz_obj = NULL;
    const char *out_cc = NULL;
    const char *out_hdr = NULL;
    const char *static_sym = NULL;
    const char *cc_guard_hdr = NULL;
    int compile_ccc = 0;
    const char *inc_dirs[16];
    size_t inc_count = 0U;
    const char *sys_dirs[16];
    size_t sys_count = 0U;
    int i;
    ccc_pp_cfg_t pp_cfg;

    if (argc < 2) {
        glue_print_help(stdout);
        return 1;
    }

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            glue_print_help(stdout);
            return 0;
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--version") == 0) {
            fprintf(stdout, "ccc_glue_v1.0.0\n");
            return 0;
        } else if (strcmp(argv[i], "--spec") == 0 && i + 1 < argc) {
            spec_path = argv[++i];
        } else if (strcmp(argv[i], "--check-cpp") == 0 && i + 1 < argc) {
            check_cpp = argv[++i];
        } else if (strcmp(argv[i], "--emit-perlz") == 0 && i + 1 < argc) {
            out_perlz = argv[++i];
        } else if (strcmp(argv[i], "--emit-luaz") == 0 && i + 1 < argc) {
            out_luaz = argv[++i];
        } else if (strcmp(argv[i], "--compile-ccc") == 0) {
            compile_ccc = 1;
        } else if (strcmp(argv[i], "--compile-perlz-obj") == 0 && i + 1 < argc) {
            out_perlz_obj = argv[++i];
            compile_ccc = 1;
        } else if (strcmp(argv[i], "--compile-luaz-obj") == 0 && i + 1 < argc) {
            out_luaz_obj = argv[++i];
            compile_ccc = 1;
        } else if (strcmp(argv[i], "--emit-cc-guard") == 0 && i + 1 < argc) {
            out_cc = argv[++i];
        } else if (strcmp(argv[i], "--emit-cc-header") == 0 && i + 1 < argc) {
            out_hdr = argv[++i];
        } else if (strcmp(argv[i], "--static-symbol") == 0 && i + 1 < argc) {
            static_sym = argv[++i];
        } else if (strcmp(argv[i], "--cc-guard-hdr") == 0 && i + 1 < argc) {
            cc_guard_hdr = argv[++i];
        } else if (strcmp(argv[i], "-I") == 0 && i + 1 < argc) {
            if (inc_count < 16U) inc_dirs[inc_count++] = argv[++i];
        } else if (strncmp(argv[i], "-I", 2U) == 0 && argv[i][2] != '\0') {
            if (inc_count < 16U) inc_dirs[inc_count++] = argv[i] + 2U;
        } else if (strcmp(argv[i], "-isystem") == 0 && i + 1 < argc) {
            if (sys_count < 16U) sys_dirs[sys_count++] = argv[++i];
        }
    }

    pp_cfg = ccc_pp_cfg_default();

    if (check_cpp) {
        utility_cc_unit_t u;
        size_t j;
        utility_error_t err;
        if (utility_cc_unit_init(&u, &pp_cfg) != UTILITY_SUCCESS) return 2;
        for (j = 0U; j < inc_count; j++) (void)ccc_pp_add_include_dir(&u.pp, inc_dirs[j]);
        for (j = 0U; j < sys_count; j++) (void)ccc_pp_add_sys_dir(&u.pp, sys_dirs[j]);
        err = utility_cc_parse_file(&u, check_cpp);
        if (err != UTILITY_SUCCESS) {
            glue_print_diags(&u.pp.diag);
            utility_cc_unit_destroy(&u);
            return 1;
        }
        fprintf(stdout, "ccc_glue: OK (%lu funcs, %lu records, %lu enums)\n",
                (unsigned long)u.func_count, (unsigned long)u.record_count, (unsigned long)u.enum_count);
        utility_cc_unit_destroy(&u);
        return 0;
    }

    if (!spec_path) {
        fprintf(stderr, "ccc_glue: missing --spec <file.glue>\n");
        return 1;
    }

    {
        utility_glue_ir_t ir;
        char *spec_buf;
        size_t spec_len = 0U;
        size_t j;
        utility_error_t err;
        int rc = 0;

        spec_buf = glue_read_all_file(spec_path, &spec_len);
        if (!spec_buf) {
            fprintf(stderr, "ccc_glue: failed to read spec '%s'\n", spec_path);
            return 1;
        }
        if (utility_glue_ir_init(&ir, &pp_cfg) != UTILITY_SUCCESS) {
            free(spec_buf);
            return 2;
        }
        for (j = 0U; j < inc_count; j++) (void)ccc_pp_add_include_dir(&ir.cc.pp, inc_dirs[j]);
        for (j = 0U; j < sys_count; j++) (void)ccc_pp_add_sys_dir(&ir.cc.pp, sys_dirs[j]);

        err = utility_glue_ir_build(&ir, spec_buf, spec_len, spec_path, NULL, NULL, 0U);
        free(spec_buf);
        if (err != UTILITY_SUCCESS) {
            glue_print_diags(&ir.cc.pp.diag);
            utility_glue_ir_destroy(&ir);
            return 1;
        }

        if (out_hdr) {
            FILE *fp = fopen(out_hdr, "wb");
            if (!fp || utility_glue_emit_cc_guard_header(&ir, fp) != UTILITY_SUCCESS) rc = 1;
            if (fp) fclose(fp);
        }
        if (rc == 0 && out_cc) {
            FILE *fp = fopen(out_cc, "wb");
            if (!fp || utility_glue_emit_cc_shims(&ir, fp) != UTILITY_SUCCESS) rc = 1;
            if (fp) fclose(fp);
        }
        if (rc == 0 && out_perlz) {
            FILE *fp = fopen(out_perlz, "wb");
            utility_glue_perlz_cfg_t pcfg;
            pcfg.static_symbol = static_sym;
            pcfg.cc_guard_hdr = cc_guard_hdr;
            if (!fp || utility_glue_emit_perlz_c89(&ir, &pcfg, fp) != UTILITY_SUCCESS) rc = 1;
            if (fp) fclose(fp);
            if (rc == 0 && compile_ccc && out_perlz_obj) {
                if (ccc_c_compile_file_to_obj(out_perlz, inc_dirs, inc_count,
                                              sys_dirs, sys_count, out_perlz_obj, NULL) != UTILITY_SUCCESS) {
                    fprintf(stderr, "ccc_glue: ccc_c native compile failed for '%s'\n", out_perlz);
                    rc = 1;
                }
            }
        }
        if (rc == 0 && out_luaz) {
            FILE *fp = fopen(out_luaz, "wb");
            utility_glue_luaz_cfg_t lcfg;
            lcfg.static_symbol = static_sym;
            lcfg.cc_guard_hdr = cc_guard_hdr;
            if (!fp || utility_glue_emit_luaz_c89(&ir, &lcfg, fp) != UTILITY_SUCCESS) rc = 1;
            if (fp) fclose(fp);
            if (rc == 0 && compile_ccc && out_luaz_obj) {
                if (ccc_c_compile_file_to_obj(out_luaz, inc_dirs, inc_count,
                                              sys_dirs, sys_count, out_luaz_obj, NULL) != UTILITY_SUCCESS) {
                    fprintf(stderr, "ccc_glue: ccc_c native compile failed for '%s'\n", out_luaz);
                    rc = 1;
                }
            }
        }

        utility_glue_ir_destroy(&ir);
        return rc;
    }
}
