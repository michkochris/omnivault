/******************************************************************************
- Filename:    arch_utils_main.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-22
- Description: Standalone multi-call Layer 0 arch-utils CLI entrypoint sharing
               the pure C89 matter core and generic tri-distro package surface
               (deb-pkg, rpm-pkg, arch-pkg).
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "utility_nullmatter.h"
#include "utility_config.h"
#include "utility_tri_pkg.h"
#include "utility_resolver.h"
#include "utility_psychic.h"
#include "utility_network.h"
#include "utility_tls13.h"
#include "utility_aderegt_lens.h"
#include "compiler_frontend.h"
#include "omnivault_m4.h"
#ifdef ARCH_UTILS_EMBED_PERLZ
#include "perlz_api_abi.h"

extern int perlz_main(int argc, char **argv);
#endif

static const char *base_name(const char *path) {
    const char *slash;
    if (!path) {
        return "";
    }
    slash = strrchr(path, '/');
    return slash ? (slash + 1) : path;
}

static int is_psychic_doctor_cmd(const char *tok) {
    if (!tok) return 0;
    return (strcmp(tok, "psychic-doctor") == 0 || strcmp(tok, "doctor") == 0) ? 1 : 0;
}

static int parse_distro_token(const char *tok, utility_distro_id_t *out_distro, const char **out_label) {
    if (!tok || !out_distro) return 0;
    if (strcmp(tok, "deb-pkg") == 0 || strcmp(tok, "deb") == 0 || strcmp(tok, "--deb-pkg") == 0 || strcmp(tok, "--deb") == 0) {
        *out_distro = UTILITY_DISTRO_DEBIAN;
        if (out_label) *out_label = "deb-pkg";
        return 1;
    }
    if (strcmp(tok, "rpm-pkg") == 0 || strcmp(tok, "rpm") == 0 || strcmp(tok, "--rpm-pkg") == 0 || strcmp(tok, "--rpm") == 0) {
        *out_distro = UTILITY_DISTRO_FEDORA;
        if (out_label) *out_label = "rpm-pkg";
        return 1;
    }
    if (strcmp(tok, "arch-pkg") == 0 || strcmp(tok, "arch") == 0 || strcmp(tok, "--arch-pkg") == 0 || strcmp(tok, "--arch") == 0) {
        *out_distro = UTILITY_DISTRO_ARCH;
        if (out_label) *out_label = "arch-pkg";
        return 1;
    }
    return 0;
}

typedef struct {
    const utility_ui_theme_t *theme;
    const char               *label;
} cli_progress_ctx_t;

static void cli_on_progress(uint64_t done, uint64_t total, void *ctx) {
    cli_progress_ctx_t *pctx = (cli_progress_ctx_t *)ctx;
    double pct = 0.0;
    if (!pctx) return;
    if (total > 0) {
        pct = (double)done * 100.0 / (double)total;
    } else if (done > 0) {
        pct = 50.0;
    }
    utility_ui_print_progress_line(pctx->theme, stdout, pctx->label, pct, 0);
}

static int cli_ac_print_cb(const char *name, void *ctx) {
    (void)ctx;
    printf("%s\n", name);
    return 0;
}

#define CLI_MAX_BATCH_PKGS 64

typedef struct {
    const utility_repo_paths_t *paths;
    utility_distro_id_t         distro;
    char                        names[CLI_MAX_BATCH_PKGS][UTILITY_PKG_NAME_MAX];
    char                        cur_vers[CLI_MAX_BATCH_PKGS][UTILITY_PKG_VER_MAX];
    char                        new_vers[CLI_MAX_BATCH_PKGS][UTILITY_PKG_VER_MAX];
    size_t                      count;
} cli_upgrade_scan_ctx_t;

static int cli_upgrade_scan_cb(const char *name, void *ctx) {
    cli_upgrade_scan_ctx_t *u = (cli_upgrade_scan_ctx_t *)ctx;
    utility_installed_record_t irec;
    utility_pkg_record_t prec;

    if (!u || !name || u->count >= CLI_MAX_BATCH_PKGS) {
        return 0;
    }
    if (utility_installed_pkg_lookup(u->paths->installed_pkg_bin, name, &irec) != UTILITY_SUCCESS) {
        return 0;
    }
    if (utility_pkginfo_lookup(u->paths->pkginfo_bin, name, &prec) != UTILITY_SUCCESS) {
        return 0;
    }
    {
        int vcmp = 0;
        if (utility_tri_vercmp_ex(u->distro, irec.version, prec.version, &vcmp) == UTILITY_SUCCESS &&
            vcmp < 0) {
            size_t nlen = strlen(name);
            size_t clen = strlen(irec.version);
            size_t plen = strlen(prec.version);
            if (nlen >= UTILITY_PKG_NAME_MAX) nlen = UTILITY_PKG_NAME_MAX - 1U;
            if (clen >= UTILITY_PKG_VER_MAX)  clen = UTILITY_PKG_VER_MAX - 1U;
            if (plen >= UTILITY_PKG_VER_MAX)  plen = UTILITY_PKG_VER_MAX - 1U;
            memcpy(u->names[u->count], name, nlen);
            u->names[u->count][nlen] = '\0';
            memcpy(u->cur_vers[u->count], irec.version, clen);
            u->cur_vers[u->count][clen] = '\0';
            memcpy(u->new_vers[u->count], prec.version, plen);
            u->new_vers[u->count][plen] = '\0';
            u->count++;
        }
    }
    return 0;
}

static int au_use_color(FILE *out) {
    const char *no_color = getenv("NO_COLOR");
    if (no_color != NULL && no_color[0] != '\0') {
        return 0;
    }
    return isatty(fileno(out)) ? 1 : 0;
}

static void au_print_banner(FILE *out) {
    int color = au_use_color(out);
    const char *c_hi  = color ? "\033[1;36m" : "";
    const char *c_wht = color ? "\033[1;37m" : "";
    const char *c_rst = color ? "\033[0m"    : "";

    fprintf(out, "%s   /\\%s\n", c_wht, c_rst);
    fprintf(out, "%s  /__\\%s     %s_   _  _ |_        _|_ . |  _%s\n",
            c_wht, c_rst, c_hi, c_rst);
    fprintf(out, "%s /   |\\%s   %s(_| |  (_ | | - |_|  |_ | | _>%s\n",
            c_hi, c_rst, c_hi, c_rst);
    fprintf(out, "%s/____|_\\%s\n", c_hi, c_rst);
    fprintf(out, "%s[ %sarch-utils%s | %sLayer 0 Metal Floor (-Werror)%s | %spure ANSI C89%s | %sGPLv3%s ]%s\n",
            c_hi, c_wht, c_hi, c_wht, c_hi, c_wht, c_hi, c_wht, c_hi, c_rst);
}

static void au_print_help(FILE *out) {
    int color = au_use_color(out);
    const char *c_hi  = color ? "\033[1;36m" : "";
    const char *c_blu = color ? "\033[1;34m" : "";
    const char *c_wht = color ? "\033[1;37m" : "";
    const char *c_rst = color ? "\033[0m"    : "";

    au_print_banner(out);
    fprintf(out, "\n%sUsage:%s %sarch-utils%s %s[global-opts] <command> [args...]%s\n\n",
            c_wht, c_rst, c_hi, c_rst, c_wht, c_rst);

    fprintf(out, "%sGlobal Options:%s\n", c_blu, c_rst);
    fprintf(out, "  %s--root=<dir>%s, %s--sysroot=<dir>%s   %starget install root / rescue sysroot%s\n",
            c_hi, c_rst, c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s--config=<path>%s                 %scustom arch-utils-config file%s\n",
            c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s--target=<arch>[:<triplet>]%s     %scross-arch target (e.g. arm64)%s\n",
            c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s--allow-live-root%s               %spermit writes to live '/'%s\n",
            c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s-v, --version%s                   %sprint version%s\n",
            c_hi, c_rst, c_wht, c_rst);
    fprintf(out, "  %s-h, --help%s                      %sprint this help%s\n\n",
            c_hi, c_rst, c_wht, c_rst);

    fprintf(out, "%sTri-Distro Package Recovery%s %s(%sdeb-pkg%s | %srpm-pkg%s | %sarch-pkg%s):%s\n",
            c_blu, c_rst, c_wht, c_hi, c_wht, c_hi, c_wht, c_hi, c_wht, c_rst);
    fprintf(out, "  %s--update%s  %s--sync%s  %s--install%s  %s--upgrade%s  %s--uninstall%s  %s--extract%s\n",
            c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst);
    fprintf(out, "  %sresolve-tree%s  %spsychic-doctor%s  %s--status%s   %s(run `<pkg-cmd> --help` for full options)%s\n\n",
            c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_wht, c_rst);

    fprintf(out, "%sSystem Rescue & Diagnostics:%s\n", c_blu, c_rst);
    fprintf(out, "  %spsychic-doctor%s  %saudit/repair usr-merge, ld.so, ELF, & package DBs (alias: doctor)%s\n\n",
            c_hi, c_rst, c_wht, c_rst);

    fprintf(out, "%sArchives & Compression:%s\n", c_blu, c_rst);
    fprintf(out, "  %sar%s | %star%s | %sgzip%s | %sxz%s | %szstd%s\n\n",
            c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst);

    fprintf(out, "%sCoreutils, Text & Build Tools:%s\n", c_blu, c_rst);
    fprintf(out, "  %smkdir%s | %srm%s | %scp%s | %sln%s | %schmod%s | %schown%s | %stouch%s | %sreadlink%s\n",
            c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst,
            c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst);
#ifdef ARCH_UTILS_EMBED_PERLZ
    fprintf(out, "  %smd5sum%s | %ssha256sum%s | %sdiff%s | %spatch%s | %sgrep%s | %segrep%s | %sfgrep%s | %sexpr%s | %sm4%s | %sperlz%s\n\n",
            c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst,
            c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst,
            c_hi, c_rst, c_hi, c_rst);
#else
    fprintf(out, "  %smd5sum%s | %ssha256sum%s | %sdiff%s | %spatch%s | %sgrep%s | %segrep%s | %sfgrep%s | %sexpr%s | %sm4%s\n\n",
            c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst,
            c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst);
#endif

    fprintf(out, "%sCCC Lexer/Parser Frontends:%s\n", c_blu, c_rst);
    fprintf(out, "  %sccc_c%s | %sccc_cc%s | %sccc_java%s | %sccc_fortran%s | %sccc_go%s | %sccc_rust%s | %sccc_zig%s | %sccc_ada%s | %sccc_cobol%s | %sccc_xs%s | %sa-de-regt%s\n",
            c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst,
            c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst, c_hi, c_rst,
            c_hi, c_rst);
}

static int run_aderegt_cli(int argc, char **argv) {
    int color = au_use_color(stdout);
    const ade_color_theme_t *th;
    const char *sub;
    int perl_mode = 1;
    const char *path = NULL;
    int i;

    if (argc < 2 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        th = ade_color_theme_get(color);
        printf("%s==============================================================%s\n", th->cyan_bold, th->reset);
        printf("  %sarch-utils a-de-regt%s  %sLayer 0 Structural Scanner & Color Lens%s\n",
               th->cyan_bold, th->reset, th->white_bold, th->reset);
        printf("%s==============================================================%s\n", th->cyan_bold, th->reset);
        printf("Usage:\n");
        printf("  arch-utils a-de-regt scan [--perl|--c89] [--no-color|--force-color] <file|->\n");
        printf("  arch-utils a-de-regt stream [--no-color|--force-color] [file|-]\n");
        return 0;
    }

    sub = argv[1];
    for (i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--perl") == 0) {
            perl_mode = 1;
        } else if (strcmp(argv[i], "--c89") == 0) {
            perl_mode = 0;
        } else if (strcmp(argv[i], "--no-color") == 0) {
            color = 0;
        } else if (strcmp(argv[i], "--force-color") == 0) {
            color = 1;
        } else if (path == NULL) {
            path = argv[i];
        }
    }

    if (strcmp(sub, "stream") == 0) {
        FILE *fp = stdin;
        int is_file = 0;
        char line_buf[4096];

        if (path != NULL && strcmp(path, "-") != 0) {
            fp = fopen(path, "rb");
            if (fp == NULL) {
                fprintf(stderr, "a-de-regt stream: cannot open '%s'\n", path);
                return 1;
            }
            is_file = 1;
        }
        while (fgets(line_buf, (int)sizeof(line_buf), fp) != NULL) {
            utility_slice_t sl;
            sl.data = line_buf;
            sl.len  = strlen(line_buf);
            ade_lens_stream_line(stdout, sl, color);
        }
        fflush(stdout);
        if (is_file) {
            fclose(fp);
        }
        return 0;
    }

    if (strcmp(sub, "scan") == 0) {
        FILE *fp = stdin;
        int is_file = 0;
        char *buf = NULL;
        size_t cap = 65536U;
        size_t len = 0U;
        size_t nread;
        utility_slice_t sl;
        ade_lens_scan_report_t rep;

        if (path != NULL && strcmp(path, "-") != 0) {
            fp = fopen(path, "rb");
            if (fp == NULL) {
                fprintf(stderr, "a-de-regt scan: cannot open '%s'\n", path);
                return 1;
            }
            is_file = 1;
        }
        buf = (char *)malloc(cap);
        if (buf == NULL) {
            if (is_file) fclose(fp);
            return 1;
        }
        while ((nread = fread(buf + len, 1U, cap - len, fp)) > 0U) {
            len += nread;
            if (len == cap) {
                char *nb;
                if (cap >= 8U * 1024U * 1024U) break;
                cap *= 2U;
                nb = (char *)realloc(buf, cap);
                if (nb == NULL) {
                    free(buf);
                    if (is_file) fclose(fp);
                    return 1;
                }
                buf = nb;
            }
        }
        if (is_file) {
            fclose(fp);
        }
        sl.data = buf;
        sl.len  = len;
        (void)ade_lens_scan_struct(sl, perl_mode, &rep);
        ade_lens_print_report(stdout, path ? path : "<stdin>", &rep, color);
        free(buf);
        return rep.balanced ? 0 : 1;
    }

    fprintf(stderr, "a-de-regt: unknown subcommand '%s' (try -h)\n", sub);
    return 1;
}

static void print_tri_pkg_usage(const char *distro_label) {
    int color = au_use_color(stdout);
    const char *c_hi  = color ? "\033[1;36m" : "";
    const char *c_blu = color ? "\033[1;34m" : "";
    const char *c_wht = color ? "\033[1;37m" : "";
    const char *c_rst = color ? "\033[0m"    : "";
    const char *d = distro_label ? distro_label : "deb-pkg";

    printf("%sUsage:%s %sarch-utils %s%s %s[options] <subcommand> [args...]%s\n\n",
           c_wht, c_rst, c_hi, d, c_rst, c_wht, c_rst);
    printf("%sOptions:%s\n", c_blu, c_rst);
    printf("  %s--config=<path>%s             %sload custom arch-utils-config file%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %s--root=<dir>%s, %s--sysroot=<d>%s %starget install root / rescue sysroot%s\n", c_hi, c_rst, c_hi, c_rst, c_wht, c_rst);
    printf("  %s--target=<arch>[:<triplet>]%s %scross-arch target (e.g. arm64:aarch64-linux-gnu)%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %s--mirror=<url>%s              %soverride repository mirror URL%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %s--no-deps%s                   %sdisable dependency resolution (single-pkg)%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %s--with-deps%s                 %senable minimal-rescue deps on live root '/'%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %s--full-deps%s                 %sresolve full transitive closure%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %s--strict-deps%s               %sfail closed on unindexed/mismatched deps%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %s--max-depth=<N>%s             %sresolver DFS depth limit (default 16, max 32)%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %s--dry-run%s                   %spreview install/upgrade without writing%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %s--allow-live-root%s           %spermit live '/' writes (requires %s=1)%s\n\n",
           c_hi, c_rst, c_wht, UTILITY_LIVE_ROOT_ENV_VAR, c_rst);
    printf("%sSubcommands:%s\n", c_blu, c_rst);
    printf("  %s--update%s | %supdate [file]%s    %ssync remote repo index (or index local file)%s\n", c_hi, c_rst, c_hi, c_rst, c_wht, c_rst);
    printf("  %s--sync%s   | %ssync%s             %simport host installed pkgs into target DB%s\n", c_hi, c_rst, c_hi, c_rst, c_wht, c_rst);
    printf("  %sresolve-tree%s | %sdepends <p>%s  %sshow dependency tree & rescue install plan%s\n", c_hi, c_rst, c_hi, c_rst, c_wht, c_rst);
    printf("  %s--install%s | %s-i <pkg...>%s     %sinstall packages (auto minimal-rescue deps)%s\n", c_hi, c_rst, c_hi, c_rst, c_wht, c_rst);
    printf("  %s--upgrade [--dry-run]%s       %supgrade outdated packages against repo index%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %s--uninstall <pkg>%s           %sLIFO uninstall package & update installed DB%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %s--extract <file> <dest>%s     %sextract package payload into destination dir%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %spsychic-doctor [options...]%s %saudit/repair usr-merge, ld.so, ELF & DB (alias: doctor)%s\n", c_hi, c_rst, c_wht, c_rst);
    printf("  %s--status%s                    %sshow resolved config, target arch & DB paths%s\n", c_hi, c_rst, c_wht, c_rst);
}

static int run_tri_pkg_cli(
    const char *invoked_tool,
    utility_distro_id_t distro,
    const char *distro_label,
    const char *pre_config,
    const char *pre_root,
    const char *pre_target,
    int pre_allow_live,
    int argc,
    char **argv
) {
    utility_tri_cfg_t cfg;
    utility_repo_paths_t paths;
    utility_ui_theme_t theme;
    const utility_tri_repo_ops_t *ops;
    const char *config_path = pre_config;
    const char *explicit_root = pre_root;
    const char *target_spec = pre_target;
    const char *explicit_mirror = NULL;
    int allow_live = pre_allow_live;
    int dry_run = 0;
    int flag_no_deps = 0;
    int flag_with_deps = 0;
    int flag_full_deps = 0;
    int flag_strict_deps = 0;
    uint32_t flag_max_depth = UTILITY_RESOLVER_DEFAULT_DEPTH;
    const char *subcmd = NULL;
    const char *pos_args[CLI_MAX_BATCH_PKGS];
    int pos_count = 0;
    int i;
    utility_error_t rc;

    utility_ui_theme_arch_utils(&theme);

    /* Fast config-free intercept for `<deb|rpm|arch> [opts...] doctor [opts...]` */
    {
        int doc_idx = -1;
        for (i = 0; i < argc; i++) {
            if (is_psychic_doctor_cmd(argv[i])) {
                doc_idx = i;
                break;
            }
        }
        if (doc_idx >= 0) {
            uint32_t pd = (distro == UTILITY_DISTRO_FEDORA) ? UTILITY_PSYCHIC_DISTRO_RPM :
                          (distro == UTILITY_DISTRO_ARCH)   ? UTILITY_PSYCHIC_DISTRO_ARCH :
                                                              UTILITY_PSYCHIC_DISTRO_DEB;
            char *doc_argv[CLI_MAX_BATCH_PKGS];
            int doc_argc = 0;
            for (i = 0; i < argc && doc_argc < CLI_MAX_BATCH_PKGS; i++) {
                if (i == doc_idx) {
                    continue;
                }
                doc_argv[doc_argc++] = argv[i];
            }
            return utility_psychic_cmd_doctor(pd, explicit_root, allow_live, doc_argc, doc_argv);
        }
    }

    for (i = 0; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            print_tri_pkg_usage(distro_label);
            return 0;
        } else if (strncmp(a, "--config=", 9) == 0) {
            config_path = a + 9;
        } else if (strcmp(a, "--config") == 0 && i + 1 < argc) {
            config_path = argv[++i];
        } else if (strncmp(a, "--root=", 7) == 0) {
            explicit_root = a + 7;
        } else if (strcmp(a, "--root") == 0 && i + 1 < argc) {
            explicit_root = argv[++i];
        } else if (strncmp(a, "--sysroot=", 10) == 0) {
            explicit_root = a + 10;
        } else if (strcmp(a, "--sysroot") == 0 && i + 1 < argc) {
            explicit_root = argv[++i];
        } else if (strncmp(a, "--target=", 9) == 0) {
            target_spec = a + 9;
        } else if (strcmp(a, "--target") == 0 && i + 1 < argc) {
            target_spec = argv[++i];
        } else if (strncmp(a, "--target", 8) == 0 && a[8] != '\0') {
            target_spec = a + 8;
        } else if (strncmp(a, "--mirror=", 9) == 0) {
            explicit_mirror = a + 9;
        } else if (strcmp(a, "--allow-live-root") == 0) {
            allow_live = 1;
        } else if (strcmp(a, "--dry-run") == 0) {
            dry_run = 1;
        } else if (strcmp(a, "--no-deps") == 0) {
            flag_no_deps = 1;
        } else if (strcmp(a, "--with-deps") == 0) {
            flag_with_deps = 1;
        } else if (strcmp(a, "--full-deps") == 0) {
            flag_full_deps = 1;
        } else if (strcmp(a, "--strict-deps") == 0) {
            flag_strict_deps = 1;
        } else if (strncmp(a, "--max-depth=", 12) == 0) {
            unsigned long dv = strtoul(a + 12, NULL, 10);
            if (dv > 0UL) flag_max_depth = (uint32_t)dv;
        } else if (strcmp(a, "--max-depth") == 0 && i + 1 < argc) {
            unsigned long dv = strtoul(argv[++i], NULL, 10);
            if (dv > 0UL) flag_max_depth = (uint32_t)dv;
        } else if (!subcmd) {
            subcmd = a;
        } else if (pos_count < CLI_MAX_BATCH_PKGS) {
            pos_args[pos_count++] = a;
        }
    }

    if (!subcmd) {
        print_tri_pkg_usage(distro_label);
        return 0;
    }

    if (strcmp(subcmd, "--completion-script") == 0 || strcmp(subcmd, "completion-script") == 0) {
        utility_tri_pkg_print_completion_script(
            (invoked_tool && invoked_tool[0] != '\0') ? invoked_tool : "arch-utils",
            stdout
        );
        return 0;
    }

    if (config_path) {
        rc = utility_tri_cfg_load_file(&cfg, config_path);
    } else {
        rc = utility_tri_cfg_load_default(&cfg);
    }
    if (rc != UTILITY_SUCCESS) {
        fprintf(stderr, "%s Error: failed to load config (%d)\n", theme.banner_prefix, (int)rc);
        return 1;
    }

    if (target_spec) {
        rc = utility_tri_cfg_set_target_spec(&cfg, target_spec, explicit_root ? 0 : 1);
        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "%s Error: invalid --target specification '%s'\n",
                    theme.banner_prefix, target_spec);
            return 1;
        }
    }
    if (explicit_root) {
        rc = utility_tri_cfg_set_cli_root(&cfg, explicit_root);
        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "%s Error: invalid or unsafe --root path '%s' (code %d)\n",
                    theme.banner_prefix, explicit_root, (int)rc);
            return 1;
        }
    }
    if (explicit_mirror) {
        const char *mkey = (distro == UTILITY_DISTRO_FEDORA) ? "fedora_mirror_url" :
                           (distro == UTILITY_DISTRO_ARCH)   ? "arch_mirror_url" :
                                                               "mirror_url";
        rc = utility_tri_cfg_set_kv(&cfg, mkey, explicit_mirror, NULL);
        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "%s Error: invalid --mirror URL '%s'\n",
                    theme.banner_prefix, explicit_mirror);
            return 1;
        }
    }
    if (allow_live) {
        cfg.allow_live_root = 1;
    }

    rc = utility_tri_cfg_resolve_paths(&cfg, distro, &paths);
    if (rc != UTILITY_SUCCESS) {
        fprintf(stderr, "%s Error: failed to resolve distro paths (%d)\n",
                theme.banner_prefix, (int)rc);
        return 1;
    }

    ops = utility_tri_pkg_get_ops(distro);
    if (!ops) {
        fprintf(stderr, "%s Error: unknown distro backend\n", theme.banner_prefix);
        return 1;
    }

    if (strcmp(subcmd, "--status") == 0 || strcmp(subcmd, "status") == 0 ||
        strcmp(subcmd, "info") == 0) {
        printf("%s Distro:      %s (%s)\n", theme.banner_prefix, distro_label, ops->name);
        printf("%s Target Arch: %s\n", theme.banner_prefix, cfg.target_arch);
        printf("%s Target Root: %s\n", theme.banner_prefix, cfg.target_root);
        printf("%s Host Sync:   %s\n", theme.banner_prefix,
               utility_tri_cfg_host_sync_enabled(&cfg, distro) ? "yes" : "no");
        printf("%s Distro DB:   %s\n", theme.banner_prefix, paths.base_dir);
        printf("%s Repo Index:  %s\n", theme.banner_prefix, paths.pkginfo_bin);
        printf("%s Deps Index:  %s\n", theme.banner_prefix, paths.pkgdeps_bin);
        printf("%s Installed:   %s\n", theme.banner_prefix, paths.installed_pkg_bin);
        return 0;
    }

    if (strcmp(subcmd, "resolve-tree") == 0 || strcmp(subcmd, "--resolve-tree") == 0 ||
        strcmp(subcmd, "depends") == 0 || strcmp(subcmd, "--depends") == 0) {
        utility_resolver_opts_t ropts;
        utility_resolve_plan_t plan;

        if (pos_count < 1) {
            fprintf(stderr, "%s Usage: arch-utils %s resolve-tree [--full-deps] [--strict-deps] <pkg...>\n",
                    theme.banner_prefix, distro_label);
            return 1;
        }
        utility_resolver_opts_init(&ropts);
        ropts.mode = flag_no_deps ? UTILITY_RESOLVE_MODE_NONE :
                     flag_full_deps ? UTILITY_RESOLVE_MODE_FULL :
                                      UTILITY_RESOLVE_MODE_MINIMAL;
        ropts.max_depth = flag_max_depth;
        ropts.strict_deps = flag_strict_deps ? 1 : 0;

        rc = utility_resolver_resolve(&cfg, distro, pos_args, (size_t)pos_count, &ropts, &plan);
        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "%s Error: dependency resolution failed (code %d)\n",
                    theme.banner_prefix, (int)rc);
            return 1;
        }
        utility_resolver_print_tree(&theme, &plan, stdout);
        utility_resolver_print_plan(&theme, &plan, cfg.target_root, stdout);
        utility_resolver_plan_free(&plan);
        return 0;
    }

    if (strcmp(subcmd, "--sync") == 0 || strcmp(subcmd, "sync") == 0) {
        uint32_t pkg_count = 0;
        int is_live_root = (strcmp(cfg.target_root, "/") == 0) ? 1 : 0;

        if (is_live_root && !utility_tri_cfg_host_sync_enabled(&cfg, distro)) {
            printf("%s %s host sync disabled (*_host=no) for live root '/'.\n",
                   theme.banner_prefix, distro_label);
            return 0;
        }
        if (!ops->sync_host) {
            fprintf(stderr, "%s Error: %s host sync not implemented\n",
                    theme.banner_prefix, distro_label);
            return 1;
        }
        rc = ops->sync_host(&cfg, &pkg_count);
        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "%s Error: %s host sync failed (code %d)\n",
                    theme.banner_prefix, distro_label, (int)rc);
            return 1;
        }
        printf("%s Synced %lu host %s package(s) into %s\n",
               theme.banner_prefix, (unsigned long)pkg_count, distro_label,
               paths.installed_pkg_bin);
        return 0;
    }

    if (strcmp(subcmd, "--update") == 0 || strcmp(subcmd, "update") == 0) {
        uint32_t pkg_count = 0;
        cli_progress_ctx_t pctx;

        utility_ui_print_update_start(&theme, stdout, distro_label, cfg.target_arch);
        pctx.theme = &theme;
        pctx.label = distro_label;

        if (pos_count >= 1) {
            utility_ui_print_progress_line(&theme, stdout, distro_label, 25.0, 0);
            rc = ops->index_from_file(&cfg, pos_args[0], &pkg_count);
            if (rc == UTILITY_SUCCESS) {
                utility_ui_print_progress_line(&theme, stdout, distro_label, 100.0, 1);
            } else {
                fprintf(stdout, "\n");
            }
        } else {
            rc = ops->sync_index(&cfg, cli_on_progress, &pctx, &pkg_count);
            if (rc == UTILITY_SUCCESS) {
                utility_ui_print_progress_line(&theme, stdout, distro_label, 100.0, 1);
            } else {
                fprintf(stdout, "\n");
            }
        }

        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "%s Error: %s update failed (code %d)\n",
                    theme.banner_prefix, distro_label, (int)rc);
            return 1;
        }
        utility_ui_print_update_complete(&theme, stdout, pkg_count, paths.base_dir);
        return 0;
    }

    if (strcmp(subcmd, "--complete") == 0 || strcmp(subcmd, "complete") == 0) {
        const char *prefix = (pos_count >= 1) ? pos_args[0] : "";
        size_t matches = 0;
        rc = utility_ac_query(paths.autocomplete_bin, prefix, 64, cli_ac_print_cb, NULL, &matches);
        return (rc == UTILITY_SUCCESS) ? 0 : 1;
    }

    if (strcmp(subcmd, "--complete-line") == 0 || strcmp(subcmd, "complete-line") == 0) {
        const char *cline = (pos_count >= 1) ? pos_args[0] : getenv("COMP_LINE");
        const char *cpoint_s = getenv("COMP_POINT");
        size_t cpoint = cline ? strlen(cline) : 0U;
        if (cpoint_s && cpoint_s[0] != '\0') {
            cpoint = (size_t)strtoul(cpoint_s, NULL, 10);
        }
        rc = utility_tri_pkg_complete_line(
            &cfg, distro, UTILITY_COMPLETE_MODE_ARCHUTILS, cline, cpoint, 99, stdout
        );
        return (rc == UTILITY_SUCCESS) ? 0 : 1;
    }

    if (strcmp(subcmd, "--complete-installed") == 0 || strcmp(subcmd, "complete-installed") == 0) {
        const char *prefix = (pos_count >= 1) ? pos_args[0] : "";
        size_t matches = 0;
        rc = utility_ac_query(paths.installed_autocomplete_bin, prefix, 64, cli_ac_print_cb, NULL, &matches);
        return (rc == UTILITY_SUCCESS) ? 0 : 1;
    }

    if (strcmp(subcmd, "--extract") == 0 || strcmp(subcmd, "extract") == 0) {
        if (pos_count < 2) {
            fprintf(stderr, "%s Usage: arch-utils %s --extract <pkg_file> <dest_dir>\n",
                    theme.banner_prefix, distro_label);
            return 1;
        }
        rc = utility_tri_cfg_set_cli_root(&cfg, pos_args[1]);
        if (rc != UTILITY_SUCCESS) return 1;
        rc = ops->install_primitive(&cfg, pos_args[0], NULL, cfg.arch);
        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "%s Error: extract failed (code %d)\n", theme.banner_prefix, (int)rc);
            return 1;
        }
        printf("%s Extracted %s into %s\n", theme.banner_prefix, pos_args[0], pos_args[1]);
        return 0;
    }

    if (strcmp(subcmd, "--upgrade") == 0 || strcmp(subcmd, "upgrade") == 0) {
        cli_upgrade_scan_ctx_t *uctx;
        size_t matches = 0;
        size_t k;
        char stage_buf[128];

        uctx = (cli_upgrade_scan_ctx_t *)calloc(1U, sizeof(*uctx));
        if (!uctx) {
            return 1;
        }
        uctx->paths = &paths;
        uctx->distro = distro;

        utility_ui_print_batch_header(&theme, stdout, distro_label,
                                      dry_run ? "upgrade dry-run" : "batch upgrade",
                                      cfg.target_root);
        utility_ui_print_batch_stage(&theme, stdout, "Scanning installed DB against repo index ...");
        (void)utility_ac_query(paths.installed_autocomplete_bin, "", 50000U,
                               cli_upgrade_scan_cb, uctx, &matches);

        if (uctx->count == 0U) {
            utility_ui_print_batch_complete(&theme, stdout, 0U, 0U);
            free(uctx);
            return 0;
        }

        for (k = 0U; k < uctx->count; k++) {
            utility_ui_print_batch_row(&theme, stdout, uctx->names[k],
                                       uctx->cur_vers[k], uctx->new_vers[k], "UPGRADE");
        }
        if (dry_run) {
            sprintf(stage_buf, "Dry-run complete: %lu upgrade(s) available.",
                    (unsigned long)uctx->count);
            utility_ui_print_batch_stage(&theme, stdout, stage_buf);
            free(uctx);
            return 0;
        }

        /* Execute batch upgrade via download + install pipeline */
        {
            const char *names[CLI_MAX_BATCH_PKGS];
            utility_dl_job_t *jobs = (utility_dl_job_t *)calloc(uctx->count, sizeof(utility_dl_job_t));
            char (*url_bufs)[UTILITY_CFG_URL_MAX] = (char (*)[UTILITY_CFG_URL_MAX])calloc(uctx->count, UTILITY_CFG_URL_MAX);
            char (*dest_bufs)[UTILITY_CFG_PATH_MAX] = (char (*)[UTILITY_CFG_PATH_MAX])calloc(uctx->count, UTILITY_CFG_PATH_MAX);
            char (*sha_bufs)[65] = (char (*)[65])calloc(uctx->count, 65U);
            size_t job_count = 0U;
            uint32_t ok_cnt = 0U;
            uint32_t err_cnt = 0U;

            if (!jobs || !url_bufs || !dest_bufs || !sha_bufs) {
                free(jobs); free(url_bufs); free(dest_bufs); free(sha_bufs); free(uctx);
                return 1;
            }
            for (k = 0U; k < uctx->count; k++) {
                names[k] = uctx->names[k];
            }
            rc = ops->build_download_jobs(&cfg, names, uctx->count, jobs, url_bufs, dest_bufs, sha_bufs, &job_count);
            if (rc != UTILITY_SUCCESS || job_count == 0U) {
                uint32_t ucnt = (uint32_t)uctx->count;
                free(jobs); free(url_bufs); free(dest_bufs); free(sha_bufs); free(uctx);
                utility_ui_print_batch_complete(&theme, stdout, 0U, ucnt);
                return 1;
            }
            sprintf(stage_buf, "Fetching %lu package(s) ...", (unsigned long)job_count);
            utility_ui_print_batch_stage(&theme, stdout, stage_buf);
            rc = utility_repo_download_multiple(&cfg, jobs, job_count, NULL, NULL);
            if (rc != UTILITY_SUCCESS) {
                free(jobs); free(url_bufs); free(dest_bufs); free(sha_bufs); free(uctx);
                utility_ui_print_batch_complete(&theme, stdout, 0U, (uint32_t)job_count);
                return 1;
            }
            utility_ui_print_batch_stage(&theme, stdout, "Verifying SHA-256 / signatures ...");
            utility_ui_print_batch_stage(&theme, stdout, "Extracting to target root ...");
            for (k = 0U; k < job_count; k++) {
                rc = ops->install_primitive(&cfg, dest_bufs[k],
                                            sha_bufs[k][0] ? sha_bufs[k] : NULL, cfg.arch);
                if (rc == UTILITY_SUCCESS) ok_cnt++; else err_cnt++;
            }
            utility_ui_print_batch_stage(&theme, stdout, "Updating isolated installed_pkg.bin ...");
            utility_ui_print_batch_complete(&theme, stdout, ok_cnt, err_cnt);
            free(jobs); free(url_bufs); free(dest_bufs); free(sha_bufs); free(uctx);
            return (err_cnt == 0U) ? 0 : 1;
        }
    }

    if (strcmp(subcmd, "--install") == 0 || strcmp(subcmd, "install") == 0 ||
        strcmp(subcmd, "-i") == 0) {
        int is_local[CLI_MAX_BATCH_PKGS];
        const char *remote_req[CLI_MAX_BATCH_PKGS];
        size_t remote_req_count = 0U;
        const char **remote_names = NULL;
        size_t remote_count = 0U;
        size_t local_count = 0U;
        uint32_t ok_cnt = 0U;
        uint32_t err_cnt = 0U;
        char stage_buf[128];
        int is_alt_root = (strcmp(cfg.target_root, "/") != 0) ? 1 : 0;
        uint32_t eff_dep_mode;
        utility_resolve_plan_t plan;
        int has_plan = 0;
        int k;

        if (pos_count < 1) {
            fprintf(stderr, "%s Usage: arch-utils %s --install <pkg_or_file> [pkg2 ...]\n",
                    theme.banner_prefix, distro_label);
            return 1;
        }

        if (flag_no_deps) {
            eff_dep_mode = UTILITY_RESOLVE_MODE_NONE;
        } else if (flag_full_deps) {
            eff_dep_mode = UTILITY_RESOLVE_MODE_FULL;
        } else if (flag_with_deps || is_alt_root) {
            eff_dep_mode = UTILITY_RESOLVE_MODE_MINIMAL;
        } else {
            eff_dep_mode = UTILITY_RESOLVE_MODE_NONE;
        }

        memset(&plan, 0, sizeof(plan));
        utility_ui_print_batch_header(&theme, stdout, distro_label,
                                      dry_run ? "install dry-run" : "batch install",
                                      cfg.target_root);

        for (k = 0; k < pos_count; k++) {
            struct stat st;
            is_local[k] = 0;
            if (stat(pos_args[k], &st) == 0 && S_ISREG(st.st_mode)) {
                is_local[k] = 1;
                local_count++;
                utility_ui_print_batch_row(&theme, stdout, base_name(pos_args[k]),
                                           "(local)", "(file)", "INSTALL");
            } else {
                remote_req[remote_req_count++] = pos_args[k];
            }
        }

        /* Phase 1: Resolve minimal-rescue dependency closure (or primitive single-pkg) */
        if (remote_req_count > 0U && eff_dep_mode != UTILITY_RESOLVE_MODE_NONE) {
            utility_resolver_opts_t ropts;
            size_t pi;
            utility_resolver_opts_init(&ropts);
            ropts.mode = eff_dep_mode;
            ropts.max_depth = flag_max_depth;
            ropts.strict_deps = flag_strict_deps ? 1 : 0;

            sprintf(stage_buf, "Resolving minimal-rescue closure (%lu target(s)) ...",
                    (unsigned long)remote_req_count);
            utility_ui_print_batch_stage(&theme, stdout, stage_buf);

            rc = utility_resolver_resolve(&cfg, distro, remote_req, remote_req_count, &ropts, &plan);
            if (rc != UTILITY_SUCCESS) {
                fprintf(stderr, "%s Error: dependency resolution failed (code %d)\n",
                        theme.banner_prefix, (int)rc);
                return 1;
            }
            has_plan = 1;
            if (dry_run) {
                utility_resolver_print_tree(&theme, &plan, stdout);
            }
            utility_resolver_print_plan(&theme, &plan, cfg.target_root, stdout);

            if (plan.install_count > 0U) {
                remote_names = (const char **)malloc(plan.install_count * sizeof(const char *));
                if (!remote_names) {
                    utility_resolver_plan_free(&plan);
                    return 1;
                }
                for (pi = 0U; pi < plan.install_count; pi++) {
                    utility_installed_record_t irec;
                    const char *cur_v = "(none)";
                    const char *act = "INSTALL";
                    int skip_same = 0;

                    if (utility_installed_pkg_lookup(
                            paths.installed_pkg_bin, plan.install_order[pi].name, &irec) == UTILITY_SUCCESS) {
                        int cmp = 0;
                        utility_error_t vrc = utility_tri_vercmp_ex(
                            distro, irec.version, plan.install_order[pi].version, &cmp
                        );
                        cur_v = irec.version;
                        if (vrc != UTILITY_SUCCESS) {
                            fprintf(stderr, "%s Error: malformed version string comparing '%s' vs '%s' (code %d)\n",
                                    theme.banner_prefix, irec.version, plan.install_order[pi].version, (int)vrc);
                            free((void *)remote_names);
                            utility_resolver_plan_free(&plan);
                            return 1;
                        }
                        if (cmp < 0) act = "UPGRADE";
                        else if (cmp > 0) act = "DOWNGRADE";
                        else {
                            act = "SAME";
                            skip_same = 1;
                        }
                    }
                    utility_ui_print_batch_row(&theme, stdout, plan.install_order[pi].name,
                                               cur_v, plan.install_order[pi].version, act);
                    if (!skip_same) {
                        remote_names[remote_count++] = plan.install_order[pi].name;
                    }
                }
            }
        } else if (remote_req_count > 0U) {
            size_t ri;
            sprintf(stage_buf, "Resolving primitive batch (%lu requested) ...",
                    (unsigned long)remote_req_count);
            utility_ui_print_batch_stage(&theme, stdout, stage_buf);
            remote_names = (const char **)malloc(remote_req_count * sizeof(const char *));
            if (!remote_names) {
                return 1;
            }
            for (ri = 0U; ri < remote_req_count; ri++) {
                utility_pkg_record_t prec;
                utility_installed_record_t irec;
                const char *cur_v = "(none)";
                const char *act = "INSTALL";
                int skip_same = 0;

                rc = utility_pkginfo_lookup(paths.pkginfo_bin, remote_req[ri], &prec);
                if (rc != UTILITY_SUCCESS) {
                    fprintf(stderr, "%s Error: package '%s' not found in %s (code %d)\n",
                            theme.banner_prefix, remote_req[ri], paths.pkginfo_bin, (int)rc);
                    free((void *)remote_names);
                    return 1;
                }
                if (utility_installed_pkg_lookup(paths.installed_pkg_bin, remote_req[ri], &irec) == UTILITY_SUCCESS) {
                    int cmp = 0;
                    utility_error_t vrc = utility_tri_vercmp_ex(distro, irec.version, prec.version, &cmp);
                    cur_v = irec.version;
                    if (vrc != UTILITY_SUCCESS) {
                        fprintf(stderr, "%s Error: malformed version string comparing '%s' vs '%s' (code %d)\n",
                                theme.banner_prefix, irec.version, prec.version, (int)vrc);
                        free((void *)remote_names);
                        return 1;
                    }
                    if (cmp < 0) act = "UPGRADE";
                    else if (cmp > 0) act = "DOWNGRADE";
                    else {
                        act = "SAME";
                        skip_same = 1;
                    }
                }
                utility_ui_print_batch_row(&theme, stdout, remote_req[ri], cur_v, prec.version, act);
                if (!skip_same) {
                    remote_names[remote_count++] = remote_req[ri];
                }
            }
        }

        if (dry_run) {
            sprintf(stage_buf, "Dry-run complete: %lu remote + %lu local package(s) scheduled.",
                    (unsigned long)remote_count, (unsigned long)local_count);
            utility_ui_print_batch_stage(&theme, stdout, stage_buf);
            free((void *)remote_names);
            if (has_plan) utility_resolver_plan_free(&plan);
            return 0;
        }

        /* Phase 2: Batch-fetch and extract remote packages strictly in Stage 0 -> 1 -> 2 order */
        if (remote_count > 0U) {
            utility_dl_job_t *jobs = (utility_dl_job_t *)calloc(remote_count, sizeof(utility_dl_job_t));
            char (*url_bufs)[UTILITY_CFG_URL_MAX] = (char (*)[UTILITY_CFG_URL_MAX])calloc(remote_count, UTILITY_CFG_URL_MAX);
            char (*dest_bufs)[UTILITY_CFG_PATH_MAX] = (char (*)[UTILITY_CFG_PATH_MAX])calloc(remote_count, UTILITY_CFG_PATH_MAX);
            char (*sha_bufs)[65] = (char (*)[65])calloc(remote_count, 65U);
            size_t job_count = 0U;
            size_t j;

            if (!jobs || !url_bufs || !dest_bufs || !sha_bufs) {
                free(jobs); free(url_bufs); free(dest_bufs); free(sha_bufs);
                free((void *)remote_names);
                if (has_plan) utility_resolver_plan_free(&plan);
                return 1;
            }
            rc = ops->build_download_jobs(&cfg, remote_names, remote_count,
                                          jobs, url_bufs, dest_bufs, sha_bufs, &job_count);
            if (rc != UTILITY_SUCCESS || job_count == 0U) {
                fprintf(stderr, "%s Error: failed to build download jobs (code %d)\n",
                        theme.banner_prefix, (int)rc);
                free(jobs); free(url_bufs); free(dest_bufs); free(sha_bufs);
                free((void *)remote_names);
                if (has_plan) utility_resolver_plan_free(&plan);
                return 1;
            }
            sprintf(stage_buf, "Fetching %lu package(s) ...", (unsigned long)job_count);
            utility_ui_print_batch_stage(&theme, stdout, stage_buf);
            rc = utility_repo_download_multiple(&cfg, jobs, job_count, NULL, NULL);
            if (rc != UTILITY_SUCCESS) {
                fprintf(stderr, "%s Error: batch download failed (code %d)\n",
                        theme.banner_prefix, (int)rc);
                free(jobs); free(url_bufs); free(dest_bufs); free(sha_bufs);
                free((void *)remote_names);
                if (has_plan) utility_resolver_plan_free(&plan);
                return 1;
            }
            utility_ui_print_batch_stage(&theme, stdout, "Verifying SHA-256 / signatures ...");
            utility_ui_print_batch_stage(&theme, stdout, "Extracting to target root in staged order ...");
            for (j = 0U; j < job_count; j++) {
                rc = ops->install_primitive(&cfg, dest_bufs[j],
                                            sha_bufs[j][0] ? sha_bufs[j] : NULL, cfg.arch);
                if (rc == UTILITY_SUCCESS) {
                    ok_cnt++;
                } else {
                    fprintf(stderr, "%s Error: install failed for '%s' (code %d)\n",
                            theme.banner_prefix, dest_bufs[j], (int)rc);
                    err_cnt++;
                }
            }
            free(jobs); free(url_bufs); free(dest_bufs); free(sha_bufs);
        }

        free((void *)remote_names);
        if (has_plan) {
            utility_resolver_plan_free(&plan);
        }

        /* Phase 3: Verify & extract any local package files in the batch */
        if (local_count > 0U) {
            if (remote_count == 0U) {
                utility_ui_print_batch_stage(&theme, stdout, "Verifying SHA-256 / signatures ...");
                utility_ui_print_batch_stage(&theme, stdout, "Extracting to target root ...");
            }
            for (k = 0; k < pos_count; k++) {
                if (!is_local[k]) continue;
                rc = ops->install_primitive(&cfg, pos_args[k], NULL, cfg.arch);
                if (rc == UTILITY_SUCCESS) {
                    ok_cnt++;
                } else {
                    fprintf(stderr, "%s Error: install failed for '%s' (code %d)\n",
                            theme.banner_prefix, pos_args[k], (int)rc);
                    err_cnt++;
                }
            }
        }

        if (ok_cnt > 0U) {
            if (is_alt_root) {
                utility_ui_print_batch_stage(&theme, stdout, "Reconciling alt-root FHS & ld-linux symlinks ...");
                (void)utility_tri_pkg_reconcile_fhs_ld(cfg.target_root, cfg.arch);
            }
            utility_ui_print_batch_stage(&theme, stdout, "Updating isolated installed_pkg.bin ...");
        }
        utility_ui_print_batch_complete(&theme, stdout, ok_cnt, err_cnt);
        return (err_cnt == 0U) ? 0 : 1;
    }

    if (strcmp(subcmd, "--uninstall") == 0 || strcmp(subcmd, "uninstall") == 0 ||
        strcmp(subcmd, "--remove") == 0 || strcmp(subcmd, "remove") == 0) {
        if (pos_count < 1) {
            fprintf(stderr, "%s Usage: arch-utils %s --uninstall <pkg_name>\n",
                    theme.banner_prefix, distro_label);
            return 1;
        }
        rc = ops->remove_primitive(&cfg, pos_args[0]);
        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "%s Error: uninstall failed for '%s' (code %d)\n",
                    theme.banner_prefix, pos_args[0], (int)rc);
            return 1;
        }
        printf("%s Uninstalled %s from %s\n", theme.banner_prefix, pos_args[0], cfg.target_root);
        return 0;
    }

    fprintf(stderr, "%s Error: unknown %s subcommand '%s'\n",
            theme.banner_prefix, distro_label, subcmd);
    print_tri_pkg_usage(distro_label);
    return 1;
}

int arch_utils_main(int argc, char **argv) {
    utility_nullmatter_ctx_t ctx;
    const char *prog;
    const char *pre_config = NULL;
    const char *pre_root = NULL;
    const char *pre_target = NULL;
    int pre_allow_live = 0;
    utility_distro_id_t distro;
    const char *distro_label = NULL;
    int arg_idx = 1;

    memset(&ctx, 0, sizeof(ctx));
    utility_tls13_register_default();

    /* Support busybox-style symlink multi-call invocation (e.g. argv[0] == "mkdir", "deb-pkg", "doctor", "ccc_c") */
    prog = base_name((argc > 0 && argv[0]) ? argv[0] : "arch-utils");
    {
        ccc_lang_t ccc_lang;
        if (ccc_parse_subcmd(prog, &ccc_lang)) {
            return ccc_cmd_main(ccc_lang, argc - 1, argv + 1);
        }
    }
    if (strcmp(prog, "m4") == 0) {
        return omni_m4_main(argc, argv);
    }
#ifdef ARCH_UTILS_EMBED_PERLZ
    if (strcmp(prog, "perlz") == 0) {
        return perlz_main(argc, argv);
    }
#endif
    if (is_psychic_doctor_cmd(prog)) {
        return utility_psychic_cmd_doctor(UTILITY_PSYCHIC_DISTRO_AUTO, NULL, 0, argc - 1, argv + 1);
    }
    if (parse_distro_token(prog, &distro, &distro_label)) {
        return run_tri_pkg_cli(prog, distro, distro_label, NULL, NULL, NULL, 0, argc - 1, argv + 1);
    }
    if (strcmp(prog, "arch-utils") != 0 && utility_nullmatter_is_applet(prog)) {
        return utility_nullmatter_dispatch(&ctx, prog, argc, argv);
    }

    /* Optional global flags before utility or tri-distro package subcommand */
    while (arg_idx < argc) {
        const char *a = argv[arg_idx];
        if (strncmp(a, "--sysroot=", 10) == 0) {
            ctx.sysroot = a + 10;
            pre_root = a + 10;
            arg_idx++;
        } else if (strncmp(a, "--root=", 7) == 0) {
            ctx.sysroot = a + 7;
            pre_root = a + 7;
            arg_idx++;
        } else if (strncmp(a, "--config=", 9) == 0) {
            pre_config = a + 9;
            arg_idx++;
        } else if (strncmp(a, "--target=", 9) == 0) {
            pre_target = a + 9;
            arg_idx++;
        } else if (strncmp(a, "--target", 8) == 0 && a[8] != '\0') {
            pre_target = a + 8;
            arg_idx++;
        } else if (strcmp(a, "--allow-live-root") == 0) {
            pre_allow_live = 1;
            arg_idx++;
        } else {
            break;
        }
    }

    if (arg_idx < argc && strcmp(argv[arg_idx], "--completion-script") == 0) {
        utility_tri_pkg_print_completion_script("arch-utils", stdout);
        return 0;
    }
    if (arg_idx < argc && strcmp(argv[arg_idx], "--complete-line") == 0) {
        utility_tri_cfg_t cfg;
        const char *cline = (arg_idx + 1 < argc) ? argv[arg_idx + 1] : getenv("COMP_LINE");
        const char *cpoint_s = getenv("COMP_POINT");
        size_t cpoint = cline ? strlen(cline) : 0U;
        if (cpoint_s && cpoint_s[0] != '\0') {
            cpoint = (size_t)strtoul(cpoint_s, NULL, 10);
        }
        if (pre_config) {
            (void)utility_tri_cfg_load_file(&cfg, pre_config);
        } else {
            (void)utility_tri_cfg_load_default(&cfg);
        }
        if (pre_root) {
            (void)utility_tri_cfg_set_cli_root(&cfg, pre_root);
        }
        if (pre_target) {
            (void)utility_tri_cfg_set_target_spec(&cfg, pre_target, pre_root ? 0 : 1);
        }
        return (utility_tri_pkg_complete_line(
            &cfg, UTILITY_DISTRO_DEBIAN, UTILITY_COMPLETE_MODE_ARCHUTILS,
            cline, cpoint, 99, stdout
        ) == UTILITY_SUCCESS) ? 0 : 1;
    }

    if (arg_idx < argc &&
        (strcmp(argv[arg_idx], "-v") == 0 || strcmp(argv[arg_idx], "--version") == 0)) {
        au_print_banner(stdout);
        return 0;
    }

    if (arg_idx < argc && strcmp(argv[arg_idx], "--list") == 0) {
        utility_nullmatter_print_applets();
        return 0;
    }

    if (arg_idx >= argc ||
        strcmp(argv[arg_idx], "-h") == 0 ||
        strcmp(argv[arg_idx], "--help") == 0) {
        au_print_help(stdout);
        return 0;
    }

    {
        ccc_lang_t ccc_lang;
        if (ccc_parse_subcmd(argv[arg_idx], &ccc_lang)) {
            return ccc_cmd_main(ccc_lang, argc - arg_idx - 1, argv + arg_idx + 1);
        }
    }

    if (strcmp(argv[arg_idx], "a-de-regt") == 0) {
        return run_aderegt_cli(argc - arg_idx, argv + arg_idx);
    }

    if (strcmp(argv[arg_idx], "m4") == 0) {
        return omni_m4_main(argc - arg_idx, argv + arg_idx);
    }

#ifdef ARCH_UTILS_EMBED_PERLZ
    if (strcmp(argv[arg_idx], "perlz") == 0) {
        return perlz_main(argc - arg_idx, argv + arg_idx);
    }
#endif

    if (is_psychic_doctor_cmd(argv[arg_idx])) {
        return utility_psychic_cmd_doctor(
            UTILITY_PSYCHIC_DISTRO_AUTO,
            pre_root,
            pre_allow_live,
            argc - arg_idx - 1,
            argv + arg_idx + 1
        );
    }

    if (parse_distro_token(argv[arg_idx], &distro, &distro_label)) {
        return run_tri_pkg_cli(
            "arch-utils",
            distro,
            distro_label,
            pre_config,
            pre_root,
            pre_target,
            pre_allow_live,
            argc - arg_idx - 1,
            argv + arg_idx + 1
        );
    }

    return utility_nullmatter_dispatch(&ctx, argv[arg_idx], argc - arg_idx, argv + arg_idx);
}

#ifndef OMNIVAULT_EMBED_ARCH_UTILS
int main(int argc, char **argv) {
    return arch_utils_main(argc, argv);
}
#endif
