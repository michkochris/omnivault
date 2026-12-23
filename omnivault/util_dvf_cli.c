/******************************************************************************
 * Filename:    util_dvf_cli.c
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Interleaved command dispatcher for util_dvf wired onto Layer 0
 *              Fedora RPM backend, binary-neutral /srv/lib DB, and unified
 *              mmap dropdown completion engine.
 * LICENSE:     GPL v3
 ******************************************************************************/

#include "util_dvf_portable.h"
#include "util_dvf_cli.h"
#include "util_dvf_config.h"
#include "util_dvf_fsm.h"
#include "util_dvf_db.h"
#include "util_dvf_auto.h"
#include "utility_tri_pkg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char *progname) {
    printf("Vamped Dandified Yum (util_dvf) - Layer 2 RPM Package Manager on Layer 0 arch-utils\n");
    printf("Usage: %s [options] <command> [packages...]\n", progname);
    printf("Options:\n");
    printf("  -v, --verbose               Enable early verbose tracing\n");
    printf("  -d, --debug                 Enable debug logging\n");
    printf("  -c, --config <path>         Specify cascading dvfconfig overlay file\n");
    printf("  --root=<dir>                Target install root / sysroot\n");
    printf("  --target=<arch>[:<triplet>] Cross-arch target (e.g. arm64:aarch64-linux-gnu)\n");
    printf("  --mirror=<url>              Override Fedora/RPM mirror URL\n");
    printf("  --allow-live-root           Permit live '/' writes (requires %s=1)\n",
           UTILITY_LIVE_ROOT_ENV_VAR);
    printf("  --dry-run                   Simulate transaction without writing\n");
    printf("  --print-config              Print all active path and repository settings\n");
    printf("  --print-config-file         Show the path to the configuration file in use\n");
    printf("  --completion-script         Emit Bash/Zsh/omniash dropdown completion hook\n");
    printf("Commands:\n");
    printf("  update [primary.xml*]       Sync Fedora repodata (or index local primary.xml)\n");
    printf("  sync                        Read-only import of host RPM state into /srv/lib binary DB\n");
    printf("  install <pkg|file.rpm>      Verify & install RPM package via 4-gate ArchGate engine\n");
    printf("  remove <pkg>                LIFO uninstall RPM package and update installed DB\n");
    printf("  search <prefix>             Search /srv/lib pkginfo.bin & mmap autocomplete index\n");
    printf("  complete [prefix]           Query zero-copy mmap autocomplete.bin\n");
    printf("  print-config                Print all active path and repository settings\n");
    printf("  print-config-file           Show the path to the configuration file in use\n");
}

static void handle_print_config(void) {
    printf("=== util_dvf Active Configuration (Layer 0 /srv/lib) ===\n");
    printf("Config File Path : %s\n", g_dvf_config_path ? g_dvf_config_path : "(Layer 0 defaults)");
    printf("Target Arch      : %s\n", g_dvf_layer0_cfg.target_arch);
    printf("Install Dir      : %s\n", g_dvf_install_dir ? g_dvf_install_dir : "(null)");
    printf("Library Path     : %s\n", g_dvf_library_path ? g_dvf_library_path : "(null)");
    printf("Repo Index       : %s\n", g_dvf_repo_paths.pkginfo_bin);
    printf("Installed DB     : %s\n", g_dvf_repo_paths.installed_pkg_bin);
    printf("Host RPM Mode    : %s (read-only; /var/lib/rpm never mutated)\n", g_dvf_layer0_cfg.rpm_host);
    printf("Cache Dir        : %s\n", g_dvf_cache_dir ? g_dvf_cache_dir : "(null)");
    printf("Repo Base URL    : %s\n", g_dvf_repo_base_url ? g_dvf_repo_base_url : "(null)");
}

static void handle_print_config_file(void) {
    if (g_dvf_config_path) {
        printf("%s\n", g_dvf_config_path);
    } else {
        printf("No dvfconfig overlay active (inheriting Layer 0 arch-utils-config / defaults).\n");
    }
}

static int dvf_search_print_cb(const char *name, void *ctx) {
    utility_pkg_record_t rec;
    (void)ctx;
    if (utility_pkginfo_lookup(g_dvf_repo_paths.pkginfo_bin, name, &rec) == UTILITY_SUCCESS) {
        printf("%-32s %-20s %-10s %s\n", rec.name, rec.version, rec.arch, rec.filename);
    } else {
        printf("%s\n", name);
    }
    return 0;
}

typedef struct {
    const utility_ui_theme_t *theme;
} dvf_progress_ctx_t;

static void dvf_on_progress(uint64_t done, uint64_t total, void *ctx) {
    dvf_progress_ctx_t *pctx = (dvf_progress_ctx_t *)ctx;
    double pct = (total > 0) ? ((double)done * 100.0 / (double)total) : (done > 0 ? 50.0 : 0.0);
    if (!pctx) return;
    utility_ui_print_progress_line(pctx->theme, stdout, "util_dvf", pct, 0);
}

int util_dvf_dispatch_args(int argc, char **argv) {
    int i;
    const char *config_path = NULL;
    const char *explicit_root = NULL;
    const char *target_spec = NULL;
    const char *explicit_mirror = NULL;
    int allow_live = 0;
    int want_complete_line = 0;
    const char *complete_line_arg = NULL;
    const char *action = NULL;
    const char *target_pkg = NULL;
    utility_ui_theme_t theme;

    const char *prog_base = (argc > 0 && argv[0]) ? strrchr(argv[0], '/') : NULL;
    const char *tool_ident = prog_base ? (prog_base + 1) : ((argc > 0 && argv[0]) ? argv[0] : "util_dvf");

    utility_ui_theme_arch_utils(&theme);
    theme.tool_name = "util_dvf";
    theme.banner_prefix = "[util_dvf]";

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (strcmp(a, "--completion-script") == 0 || strcmp(a, "completion-script") == 0) {
            utility_tri_pkg_print_completion_script(
                (tool_ident && tool_ident[0] != '\0') ? tool_ident : "util_dvf",
                stdout
            );
            return 0;
        } else if (strcmp(a, "-v") == 0 || strcmp(a, "--verbose") == 0) {
            g_dvf_verbose_mode = 1;
            fprintf(stderr, "[DVF-TRACE] Early verbose mode enabled\n");
        } else if (strcmp(a, "-d") == 0 || strcmp(a, "--debug") == 0) {
            g_dvf_verbose_mode = 1;
            fprintf(stderr, "[DVF-DEBUG] Early debug mode enabled\n");
        } else if ((strcmp(a, "-c") == 0 || strcmp(a, "--config") == 0) && i + 1 < argc) {
            config_path = argv[++i];
        } else if (strncmp(a, "--config=", 9) == 0) {
            config_path = a + 9;
        } else if (strncmp(a, "--root=", 7) == 0) {
            explicit_root = a + 7;
        } else if (strncmp(a, "--sysroot=", 10) == 0) {
            explicit_root = a + 10;
        } else if (strncmp(a, "--target=", 9) == 0) {
            target_spec = a + 9;
        } else if (strncmp(a, "--mirror=", 9) == 0) {
            explicit_mirror = a + 9;
        } else if (strcmp(a, "--allow-live-root") == 0) {
            allow_live = 1;
        } else if (strcmp(a, "--dry-run") == 0) {
            g_dvf_dry_run = 1;
        } else if (strcmp(a, "--complete-line") == 0 || strcmp(a, "complete-line") == 0) {
            want_complete_line = 1;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                complete_line_arg = argv[++i];
            }
        }
    }

    if (util_dvf_config_init(config_path) != 0) {
        fprintf(stderr, "[DVF-ERROR] Failed to initialize configuration\n");
        return 1;
    }

    if (target_spec) {
        (void)utility_tri_cfg_set_target_spec(&g_dvf_layer0_cfg, target_spec, explicit_root ? 0 : 1);
    }
    if (explicit_root) {
        (void)utility_tri_cfg_set_kv(&g_dvf_layer0_cfg, "target_root", explicit_root, NULL);
    }
    if (explicit_mirror) {
        (void)utility_tri_cfg_set_kv(&g_dvf_layer0_cfg, "fedora_mirror_url", explicit_mirror, NULL);
    }
    if (allow_live) {
        g_dvf_layer0_cfg.allow_live_root = 1;
    }
    (void)util_dvf_config_refresh_paths();

    if (want_complete_line) {
        const char *cline = complete_line_arg ? complete_line_arg : getenv("COMP_LINE");
        const char *cpoint_s = getenv("COMP_POINT");
        size_t cpoint = cline ? strlen(cline) : 0U;
        utility_error_t crc;
        if (cpoint_s && cpoint_s[0] != '\0') {
            cpoint = (size_t)strtoul(cpoint_s, NULL, 10);
        }
        crc = utility_tri_pkg_complete_line(
            &g_dvf_layer0_cfg,
            UTILITY_DISTRO_FEDORA,
            UTILITY_COMPLETE_MODE_DVF,
            cline,
            cpoint,
            99U,
            stdout
        );
        util_dvf_config_cleanup();
        return (crc == UTILITY_SUCCESS) ? 0 : 1;
    }

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--print-config") == 0) {
            handle_print_config();
            util_dvf_config_cleanup();
            return 0;
        } else if (strcmp(argv[i], "--print-config-file") == 0) {
            handle_print_config_file();
            util_dvf_config_cleanup();
            return 0;
        }
    }

    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-') {
            if ((strcmp(argv[i], "-c") == 0 || strcmp(argv[i], "--config") == 0) && i + 1 < argc) {
                i++;
            }
            continue;
        }
        if (!action) {
            action = argv[i];
        } else if (!target_pkg) {
            target_pkg = argv[i];
        }
    }

    if (!action) {
        print_usage(argv[0]);
        util_dvf_config_cleanup();
        return 0;
    }

    if (strcmp(action, "print-config") == 0) {
        handle_print_config();
    } else if (strcmp(action, "print-config-file") == 0) {
        handle_print_config_file();
    } else if (strcmp(action, "completion-script") == 0) {
        utility_tri_pkg_print_completion_script(
            (tool_ident && tool_ident[0] != '\0') ? tool_ident : "util_dvf",
            stdout
        );
    } else if (strcmp(action, "sync") == 0) {
        if (util_dvf_sync_host_rpm_db() != 0) {
            fprintf(stderr, "[DVF-ERROR] Host RPM synchronization failed.\n");
            util_dvf_config_cleanup();
            return 1;
        }
    } else if (strcmp(action, "update") == 0) {
        const utility_tri_repo_ops_t *ops = utility_tri_pkg_get_ops(UTILITY_DISTRO_FEDORA);
        uint32_t pkg_count = 0;
        dvf_progress_ctx_t pctx;
        utility_error_t rc;

        pctx.theme = &theme;
        utility_ui_print_update_start(&theme, stdout, "fedora-rpm", g_dvf_layer0_cfg.target_arch);
        if (target_pkg && target_pkg[0] != '\0') {
            utility_ui_print_progress_line(&theme, stdout, "util_dvf", 25.0, 0);
            rc = ops->index_from_file(&g_dvf_layer0_cfg, target_pkg, &pkg_count);
        } else {
            rc = ops->sync_index(&g_dvf_layer0_cfg, dvf_on_progress, &pctx, &pkg_count);
        }
        if (rc == UTILITY_SUCCESS) {
            utility_ui_print_progress_line(&theme, stdout, "util_dvf", 100.0, 1);
            utility_ui_print_update_complete(&theme, stdout, pkg_count, g_dvf_repo_paths.base_dir);
        } else {
            fprintf(stdout, "\n");
            fprintf(stderr, "[DVF-ERROR] Repository update failed (code %d)\n", (int)rc);
            util_dvf_config_cleanup();
            return 1;
        }
    } else if (strcmp(action, "install") == 0 || strcmp(action, "remove") == 0) {
        DvfTransactionContext ctx;
        DvfState final_st;
        if (!target_pkg) {
            fprintf(stderr, "[DVF-ERROR] Action '%s' requires a package name or .rpm file.\n", action);
            util_dvf_config_cleanup();
            return 1;
        }
        if (util_dvf_fsm_init(&ctx, target_pkg, action) == 0) {
            final_st = util_dvf_execute_transaction(&ctx);
            if (final_st == DVF_STATE_FAILED) {
                util_dvf_config_cleanup();
                return 1;
            }
            printf("[util_dvf] %s completed for '%s' (root=%s)\n",
                   action, target_pkg, g_dvf_layer0_cfg.target_root);
        }
    } else if (strcmp(action, "search") == 0) {
        size_t matches = 0;
        (void)utility_ac_query(
            g_dvf_repo_paths.autocomplete_bin,
            target_pkg ? target_pkg : "",
            99U,
            dvf_search_print_cb,
            NULL,
            &matches
        );
        if (matches == 0) {
            printf("[util_dvf] No matching packages for '%s' in %s\n",
                   target_pkg ? target_pkg : "", g_dvf_repo_paths.base_dir);
        }
    } else if (strcmp(action, "complete") == 0) {
        (void)util_dvf_auto_init(g_dvf_repo_paths.autocomplete_bin);
        (void)util_dvf_auto_complete(target_pkg ? target_pkg : "");
        util_dvf_auto_cleanup();
    } else {
        fprintf(stderr, "[DVF-ERROR] Unknown command: %s\n", action);
        print_usage(argv[0]);
        util_dvf_config_cleanup();
        return 1;
    }

    util_dvf_config_cleanup();
    return 0;
}

int util_dvf_main(int argc, char **argv) {
    return util_dvf_dispatch_args(argc, argv);
}

#ifdef UTIL_DVF_STANDALONE_BUILD
int main(int argc, char **argv) {
    return util_dvf_main(argc, argv);
}
#endif
