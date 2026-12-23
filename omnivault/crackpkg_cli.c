/******************************************************************************
 * Filename:    crackpkg_cli.c
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: CLI driver for crackpkg (root-capable, zero-external-dep Arch
 *              Linux PKGBUILD source builder & native .pkg.tar.zst packer on
 *              Layer 0 libarchutils.a).
 * LICENSE:     GPL v3
 ******************************************************************************/

#include "crackpkg.h"
#include "utility_voidmatter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>

static void crackpkg_print_usage(const char *progname) {
    printf("crackpkg - Root-Capable Zero-Dep Arch Source Builder on Layer 0 arch-utils\n");
    printf("Usage: %s [options]\n\n", progname);
    printf("Options:\n");
    printf("  --build                     Build PKGBUILD -> .pkg.tar.{zst,gz,tar} (default)\n");
    printf("  --pack-dir <dir>            Pack a pre-staged directory without running PKGBUILD\n");
    printf("  --pkgbuild=<path>           Path to PKGBUILD (default: ./PKGBUILD)\n");
    printf("  --out-dir=<dir>             Output directory for built package (default: .)\n");
    printf("  --work-dir=<dir>            Build workspace for srcdir/pkgdir (default: ./_crackpkg_work)\n");
    printf("  --format=<zst|gz|tar>       Output compression format (default: zst)\n");
    printf("  --target=<arch>[:<triplet>] Cross-arch target (e.g. arm64:aarch64-linux-gnu)\n");
    printf("  --pkgname=<name>            Override pkgname (for --pack-dir)\n");
    printf("  --pkgver=<ver>              Override pkgver (for --pack-dir)\n");
    printf("  --pkgrel=<rel>              Override pkgrel (default: 1)\n");
    printf("  --arch=<arch>               Override Arch package arch (e.g. x86_64, aarch64, any)\n");
    printf("  --printsrcinfo              Generate and print .SRCINFO from PKGBUILD and exit\n");
    printf("  --skipchecksums             Skip SHA-256 verification on source=() files\n");
    printf("  --nocheck                   Skip check() phase in PKGBUILD\n");
    printf("  --clean                     Clean srcdir/pkgdir workspace after build\n");
    printf("  -i, --install               Install freshly built package via Layer 0 arch-pkg\n");
    printf("  --root=<dir>                Target install root for --install\n");
    printf("  --sysroot=<dir>             Alias for --root=<dir>\n");
    printf("  --config=<path>             Cascading config overlay for Layer 0\n");
    printf("  --allow-live-root           Permit live '/' install (requires %s=1)\n",
           UTILITY_LIVE_ROOT_ENV_VAR);
    printf("  --completion-script         Emit Bash/Zsh/omniash dropdown completion hook\n");
    printf("  --complete-line [line]      Context-aware dropdown completion (COMP_LINE/COMP_POINT)\n");
    printf("  -v, --verbose               Enable verbose build trace\n");
    printf("  -h, --help                  Show this help message\n");
}

static void cp_dirname(const char *path, char *out, size_t out_sz) {
    const char *slash = strrchr(path, '/');
    if (!slash) {
        strncpy(out, ".", out_sz - 1U);
        out[out_sz - 1U] = '\0';
        return;
    }
    if (slash == path) {
        strncpy(out, "/", out_sz - 1U);
        out[out_sz - 1U] = '\0';
        return;
    }
    {
        size_t n = (size_t)(slash - path);
        if (n >= out_sz) n = out_sz - 1U;
        memcpy(out, path, n);
        out[n] = '\0';
    }
}

int crackpkg_dispatch_args(int argc, char **argv) {
    crackpkg_opts_t opts;
    crackpkg_recipe_t recipe;
    utility_tri_cfg_t cfg;
    char pkgbuild_dir[1024];
    char srcdir[1024];
    char pkgdir[1024];
    char install_script_full[1024];
    char built_pkg_path[1024];
    const char *eff_pkgdir;
    const char *carch = "x86_64";
    const char *chost = "x86_64-pc-linux-gnu";
    int i;

    memset(&opts, 0, sizeof(opts));
    memset(&recipe, 0, sizeof(recipe));
    opts.pkgbuild_path = "./PKGBUILD";
    opts.out_dir       = ".";
    opts.work_dir      = "./_crackpkg_work";
    opts.format        = "zst";

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--completion-script") == 0 || strcmp(argv[i], "completion-script") == 0) {
            utility_tri_pkg_print_completion_script("crackpkg", stdout);
            return 0;
        }
        if (strcmp(argv[i], "--complete-line") == 0 || strcmp(argv[i], "complete-line") == 0) {
            const char *cline = (i + 1 < argc) ? argv[i + 1] : getenv("COMP_LINE");
            const char *cpoint_s = getenv("COMP_POINT");
            size_t cpoint = cline ? strlen(cline) : 0U;
            utility_error_t crc;
            if (cpoint_s && cpoint_s[0] != '\0') {
                cpoint = (size_t)strtoul(cpoint_s, NULL, 10);
            }
            if (utility_tri_cfg_load_stack(&cfg, NULL, NULL, NULL, NULL) != UTILITY_SUCCESS) {
                utility_tri_cfg_init(&cfg);
            }
            crc = utility_tri_pkg_complete_line(
                &cfg,
                UTILITY_DISTRO_ARCH,
                UTILITY_COMPLETE_MODE_CRACKPKG,
                cline,
                cpoint,
                99U,
                stdout
            );
            return (crc == UTILITY_SUCCESS) ? 0 : 1;
        }
    }

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            crackpkg_print_usage(argv[0]);
            return 0;
        } else if (strcmp(a, "--build") == 0) {
            /* Default mode */
        } else if (strcmp(a, "--pack-dir") == 0 && i + 1 < argc) {
            opts.pack_dir = argv[++i];
        } else if (strncmp(a, "--pack-dir=", 11) == 0) {
            opts.pack_dir = a + 11;
        } else if (strncmp(a, "--pkgbuild=", 11) == 0) {
            opts.pkgbuild_path = a + 11;
        } else if (strncmp(a, "--out-dir=", 10) == 0) {
            opts.out_dir = a + 10;
        } else if (strncmp(a, "--work-dir=", 11) == 0) {
            opts.work_dir = a + 11;
        } else if (strncmp(a, "--format=", 9) == 0) {
            opts.format = a + 9;
        } else if (strncmp(a, "--target=", 9) == 0) {
            opts.target_spec = a + 9;
        } else if (strncmp(a, "--pkgname=", 10) == 0) {
            opts.override_pkgname = a + 10;
        } else if (strncmp(a, "--pkgver=", 9) == 0) {
            opts.override_pkgver = a + 9;
        } else if (strncmp(a, "--pkgrel=", 9) == 0) {
            opts.override_pkgrel = a + 9;
        } else if (strncmp(a, "--arch=", 7) == 0) {
            opts.override_arch = a + 7;
        } else if (strcmp(a, "--printsrcinfo") == 0) {
            opts.print_srcinfo = 1;
        } else if (strcmp(a, "--skipchecksums") == 0) {
            opts.skip_checksums = 1;
        } else if (strcmp(a, "--nocheck") == 0) {
            opts.no_check = 1;
        } else if (strcmp(a, "--clean") == 0) {
            opts.clean_after = 1;
        } else if (strcmp(a, "-i") == 0 || strcmp(a, "--install") == 0) {
            opts.do_install = 1;
        } else if (strncmp(a, "--root=", 7) == 0) {
            opts.install_root = a + 7;
        } else if (strncmp(a, "--sysroot=", 10) == 0) {
            opts.install_root = a + 10;
        } else if (strncmp(a, "--config=", 9) == 0) {
            opts.config_path = a + 9;
        } else if (strcmp(a, "--allow-live-root") == 0) {
            opts.allow_live_root = 1;
        } else if (strcmp(a, "-v") == 0 || strcmp(a, "--verbose") == 0) {
            opts.verbose = 1;
        } else {
            fprintf(stderr, "[crackpkg] Unknown argument: %s\n", a);
            return 1;
        }
    }

    if (utility_tri_cfg_load_stack(&cfg, NULL, opts.config_path, NULL, NULL) != UTILITY_SUCCESS) {
        utility_tri_cfg_init(&cfg);
    }
    if (opts.target_spec) {
        (void)utility_tri_cfg_set_target_spec(&cfg, opts.target_spec, opts.install_root ? 0 : 1);
    }
    if (opts.install_root) {
        (void)utility_tri_cfg_set_kv(&cfg, "target_root", opts.install_root, NULL);
    }
    if (opts.allow_live_root) {
        cfg.allow_live_root = 1;
    }

    if (opts.pack_dir) {
        /* Pack pre-staged directory without PKGBUILD */
        strncpy(recipe.pkgname, opts.override_pkgname ? opts.override_pkgname : "custom-pkg",
                sizeof(recipe.pkgname) - 1U);
        strncpy(recipe.pkgver, opts.override_pkgver ? opts.override_pkgver : "1.0.0",
                sizeof(recipe.pkgver) - 1U);
        strncpy(recipe.pkgrel, opts.override_pkgrel ? opts.override_pkgrel : "1",
                sizeof(recipe.pkgrel) - 1U);
        strncpy(recipe.arch[0], opts.override_arch ? opts.override_arch : cfg.target_arch,
                sizeof(recipe.arch[0]) - 1U);
        recipe.arch_count = 1;
        eff_pkgdir = opts.pack_dir;
        install_script_full[0] = '\0';
    } else {
        if (crackpkg_parse_pkgbuild(opts.pkgbuild_path, &recipe) != 0) {
            fprintf(stderr, "[crackpkg] Failed to parse PKGBUILD at '%s'\n", opts.pkgbuild_path);
            return 1;
        }
        if (opts.override_pkgname) strncpy(recipe.pkgname, opts.override_pkgname, sizeof(recipe.pkgname) - 1U);
        if (opts.override_pkgver)  strncpy(recipe.pkgver, opts.override_pkgver, sizeof(recipe.pkgver) - 1U);
        if (opts.override_pkgrel)  strncpy(recipe.pkgrel, opts.override_pkgrel, sizeof(recipe.pkgrel) - 1U);

        if (opts.print_srcinfo) {
            crackpkg_print_srcinfo(&recipe, stdout);
            return 0;
        }

        cp_dirname(opts.pkgbuild_path, pkgbuild_dir, sizeof(pkgbuild_dir));
        snprintf(srcdir, sizeof(srcdir), "%s/src", opts.work_dir);
        snprintf(pkgdir, sizeof(pkgdir), "%s/pkg/%s", opts.work_dir, recipe.pkgname);

        if (opts.override_arch) {
            carch = opts.override_arch;
        } else if (opts.target_spec) {
            carch = (strcmp(cfg.target_arch, "amd64") == 0) ? "x86_64"
                  : (strcmp(cfg.target_arch, "arm64") == 0) ? "aarch64"
                  : cfg.target_arch;
            chost = cfg.target_triplet;
        } else if (recipe.arch_count > 0) {
            carch = recipe.arch[0];
        }

        if (crackpkg_fetch_and_verify_sources(&recipe, pkgbuild_dir, srcdir, &cfg,
                                              opts.skip_checksums, opts.verbose) != 0) {
            return 1;
        }

        if (crackpkg_run_build(&recipe, opts.pkgbuild_path, srcdir, pkgdir,
                               carch, chost, opts.no_check, opts.verbose) != 0) {
            return 1;
        }

        eff_pkgdir = pkgdir;
        if (recipe.install_script[0] != '\0') {
            snprintf(install_script_full, sizeof(install_script_full), "%.760s/%.255s",
                     pkgbuild_dir, recipe.install_script);
        } else {
            install_script_full[0] = '\0';
        }
    }

    (void)mkdir(opts.out_dir, 0755);

    built_pkg_path[0] = '\0';
    if (crackpkg_pack_dir(
            &recipe,
            eff_pkgdir,
            install_script_full[0] ? install_script_full : NULL,
            opts.out_dir,
            opts.format,
            opts.override_arch ? opts.override_arch : (opts.target_spec ? cfg.target_arch : NULL),
            opts.verbose,
            built_pkg_path,
            sizeof(built_pkg_path)) != 0) {
        return 1;
    }

    printf("[crackpkg] Built package: %s\n", built_pkg_path);

    if (opts.do_install) {
        utility_error_t irc = utility_tri_pkg_install_primitive(
            &cfg,
            UTILITY_DISTRO_ARCH,
            built_pkg_path,
            NULL,
            NULL
        );
        if (irc != UTILITY_SUCCESS) {
            fprintf(stderr, "[crackpkg] Layer 0 install failed (code %d)\n", (int)irc);
            return 1;
        }
        printf("[crackpkg] Installed '%s' cleanly into %s\n", built_pkg_path, cfg.target_root);
    }

    if (opts.clean_after && !opts.pack_dir) {
        utility_rm_opts_t rm;
        memset(&rm, 0, sizeof(rm));
        rm.recursive = 1;
        rm.force     = 1;
        (void)utility_voidmatter_remove(&rm, opts.work_dir);
    }

    return 0;
}

int crackpkg_main(int argc, char **argv) {
    return crackpkg_dispatch_args(argc, argv);
}

#ifdef CRACKPKG_STANDALONE_BUILD
int main(int argc, char **argv) {
    return crackpkg_main(argc, argv);
}
#endif
