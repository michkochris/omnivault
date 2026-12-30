/******************************************************************************
 * Filename:    pacfiend_cli.c
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Uniform professional CLI for pacfiend (Layer 2 Arch Linux / ALPM
 *              package manager on Layer 0 libarchutils.a). Mirrors the exact
 *              flag and subcommand surface of arch-utils across the board.
 * LICENSE:     GPL v3
 ******************************************************************************/

#include "pacfiend_cli.h"
#include "pacfiend_config.h"
#include "pacfiend_db.h"
#include "pacfiend_fsm.h"
#include "utility_tri_pkg.h"
#include "utility_state.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void pacfiend_print_usage(const char *progname) {
    printf("pacfiend - Layer 2 Arch Linux / ALPM Package Manager on Layer 0 arch-utils\n");
    printf("Usage: %s [options] <command> [args...]\n\n", progname);
    printf("Global Options:\n");
    printf("  -c, --config <path>         Specify cascading pacfiendconfig overlay file\n");
    printf("  --config=<path>             Same as -c <path>\n");
    printf("  --root=<dir>                Target install root / sysroot\n");
    printf("  --sysroot=<dir>             Alias for --root=<dir>\n");
    printf("  --target=<arch>[:<triplet>] Cross-arch target (e.g. arm64:aarch64-linux-gnu)\n");
    printf("  --mirror=<url>              Override Arch ALPM mirror URL\n");
    printf("  --repo=<name>               Override Arch ALPM repository name (default: core)\n");
    printf("  --allow-live-root           Permit live '/' writes (requires %s=1)\n",
           UTILITY_LIVE_ROOT_ENV_VAR);
    printf("  --dry-run                   Simulate transaction without modifying disk\n");
    printf("  -v, --verbose               Enable verbose trace logging\n");
    printf("  --print-config              Print active cascaded configuration & paths\n");
    printf("  --print-config-file         Show active pacfiendconfig overlay path\n");
    printf("  --completion-script         Emit Bash/Zsh/omniash dropdown completion hook\n");
    printf("  --help                      Show this help message\n\n");
    printf("Commands (dashed or un-dashed):\n");
    printf("  --sync | --update [file.db] Sync Arch ALPM .db mirror (or index local .db.tar.*)\n");
    printf("  --sync-host                 Read-only import of /var/lib/pacman/local into /srv/lib\n");
    printf("  --install | -i <pkg|file>   Verify & install .pkg.tar.* via 4-gate ArchGate\n");
    printf("  --uninstall | --remove <p>  LIFO uninstall package and update installed DB\n");
    printf("  --search <prefix>           Search /srv/lib pkginfo.bin & mmap autocomplete\n");
    printf("  --status [pkg]              Show installed packages in /srv/lib binary DB\n");
    printf("  --extract <pkg> <dest>      Extract .pkg.tar.{zst,gz,xz} into <dest>\n");
    printf("  --complete [prefix]         Query zero-copy mmap repo autocomplete.bin\n");
    printf("  --complete-installed [pfx]  Query zero-copy mmap installed_autocomplete.bin\n");
    printf("  --complete-line [line]      Dynamic COMP_LINE/COMP_POINT dropdown completion\n");
}

static void pacfiend_print_config(void) {
    printf("=== pacfiend Active Configuration (Layer 0 /srv/lib) ===\n");
    printf("Overlay Config   : %s\n", g_pacfiend_config_path ? g_pacfiend_config_path : "(inheriting master arch-utils-config)");
    printf("Target Arch      : %s (%s)\n", g_pacfiend_cfg.target_arch, g_pacfiend_cfg.target_triplet);
    printf("Target Root      : %s\n", g_pacfiend_cfg.target_root);
    printf("Arch DB Dir      : %s\n", g_pacfiend_paths.base_dir);
    printf("Repo Index       : %s\n", g_pacfiend_paths.pkginfo_bin);
    printf("Installed DB     : %s\n", g_pacfiend_paths.installed_pkg_bin);
    printf("Arch Mirror URL  : %s\n", g_pacfiend_cfg.arch_mirror_url);
    printf("Arch Repo Name   : %s\n", g_pacfiend_cfg.arch_repo_name);
    printf("Host Pacman Mode : %s (strictly read-only; /var/lib/pacman never mutated)\n",
           g_pacfiend_cfg.pacman_host);
    printf("Host Pacman DB   : %s\n", g_pacfiend_pacman_db_path ? g_pacfiend_pacman_db_path : "/var/lib/pacman/local");
    printf("Cache Dir        : %s\n", g_pacfiend_paths.cache_dir);
    printf("Log Dir          : %s\n", g_pacfiend_log_dir ? g_pacfiend_log_dir : "(null)");
    printf("Build Dir        : %s\n", g_pacfiend_build_dir ? g_pacfiend_build_dir : "(null)");
}

static void pacfiend_print_config_file(void) {
    if (g_pacfiend_config_path) {
        printf("%s\n", g_pacfiend_config_path);
    } else {
        printf("No pacfiendconfig overlay active (inheriting master arch-utils-config / Layer 0 defaults).\n");
    }
}

static int pf_plain_ac_cb(const char *name, void *ctx) {
    (void)ctx;
    printf("%s\n", name);
    return 0;
}

int pacfiend_dispatch_args(int argc, char **argv) {
    int i;
    const char *config_path = NULL;
    const char *explicit_root = NULL;
    const char *target_spec = NULL;
    const char *explicit_mirror = NULL;
    const char *explicit_repo = NULL;
    int allow_live = 0;
    const char *action = NULL;
    const char *arg1 = NULL;
    const char *arg2 = NULL;
    int rc = 0;

    if (argc < 2) {
        pacfiend_print_usage(argv[0]);
        return 0;
    }

    /* Fast-path --help and --completion-script without loading config */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            pacfiend_print_usage(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--completion-script") == 0 || strcmp(argv[i], "completion-script") == 0) {
            utility_tri_pkg_print_completion_script("pacfiend", stdout);
            return 0;
        }
    }

    /* Pass 1: parse global options and detect command */
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-v") == 0 || strcmp(a, "--verbose") == 0) {
            g_pacfiend_verbose = 1;
        } else if (strcmp(a, "--dry-run") == 0) {
            g_pacfiend_dry_run = 1;
        } else if (strcmp(a, "--allow-live-root") == 0) {
            allow_live = 1;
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
        } else if (strncmp(a, "--repo=", 7) == 0) {
            explicit_repo = a + 7;
        } else if (strcmp(a, "--print-config") == 0 || strcmp(a, "print-config") == 0) {
            action = "print-config";
        } else if (strcmp(a, "--print-config-file") == 0 || strcmp(a, "print-config-file") == 0) {
            action = "print-config-file";
        } else if (strcmp(a, "--sync") == 0 || strcmp(a, "--update") == 0 ||
                   strcmp(a, "sync") == 0   || strcmp(a, "update") == 0) {
            action = "sync";
        } else if (strcmp(a, "--sync-host") == 0 || strcmp(a, "sync-host") == 0) {
            action = "sync-host";
        } else if (strcmp(a, "--install") == 0 || strcmp(a, "-i") == 0 || strcmp(a, "install") == 0) {
            action = "install";
        } else if (strcmp(a, "--uninstall") == 0 || strcmp(a, "--remove") == 0 ||
                   strcmp(a, "uninstall") == 0   || strcmp(a, "remove") == 0) {
            action = "remove";
        } else if (strcmp(a, "--search") == 0 || strcmp(a, "search") == 0) {
            action = "search";
        } else if (strcmp(a, "--status") == 0 || strcmp(a, "status") == 0) {
            action = "status";
        } else if (strcmp(a, "--extract") == 0 || strcmp(a, "extract") == 0) {
            action = "extract";
        } else if (strcmp(a, "--complete") == 0 || strcmp(a, "complete") == 0) {
            action = "complete";
        } else if (strcmp(a, "--complete-installed") == 0 || strcmp(a, "complete-installed") == 0) {
            action = "complete-installed";
        } else if (strcmp(a, "--complete-line") == 0 || strcmp(a, "complete-line") == 0) {
            action = "complete-line";
        } else if (a[0] == '-') {
            fprintf(stderr, "[pacfiend] Unknown option: %s\n", a);
            return 1;
        } else if (!arg1) {
            arg1 = a;
        } else if (!arg2) {
            arg2 = a;
        }
    }

    if (pacfiend_config_init(config_path) != 0) {
        fprintf(stderr, "[pacfiend] Failed to initialize configuration.\n");
        return 1;
    }

    if (target_spec) {
        (void)utility_tri_cfg_set_target_spec(&g_pacfiend_cfg, target_spec, explicit_root ? 0 : 1);
    }
    if (explicit_root) {
        (void)utility_tri_cfg_set_kv(&g_pacfiend_cfg, "target_root", explicit_root, NULL);
    }
    if (explicit_mirror) {
        (void)utility_tri_cfg_set_kv(&g_pacfiend_cfg, "arch_mirror_url", explicit_mirror, NULL);
    }
    if (explicit_repo) {
        (void)utility_tri_cfg_set_kv(&g_pacfiend_cfg, "arch_repo_name", explicit_repo, NULL);
    }
    if (allow_live) {
        g_pacfiend_cfg.allow_live_root = 1;
    }
    (void)pacfiend_config_refresh_paths();

    if (!action) {
        pacfiend_print_usage(argv[0]);
        pacfiend_config_cleanup();
        return 0;
    }

    if (strcmp(action, "complete-line") == 0) {
        const char *cline = arg1 ? arg1 : getenv("COMP_LINE");
        const char *cpoint_s = getenv("COMP_POINT");
        size_t cpoint = cline ? strlen(cline) : 0U;
        utility_error_t crc;
        if (cpoint_s && cpoint_s[0] != '\0') {
            cpoint = (size_t)strtoul(cpoint_s, NULL, 10);
        }
        crc = utility_tri_pkg_complete_line(
            &g_pacfiend_cfg,
            UTILITY_DISTRO_ARCH,
            UTILITY_COMPLETE_MODE_PACFIEND,
            cline,
            cpoint,
            99U,
            stdout
        );
        pacfiend_config_cleanup();
        return (crc == UTILITY_SUCCESS) ? 0 : 1;
    } else if (strcmp(action, "print-config") == 0) {
        pacfiend_print_config();
    } else if (strcmp(action, "print-config-file") == 0) {
        pacfiend_print_config_file();
    } else if (strcmp(action, "sync") == 0) {
        rc = (pacfiend_fsm_sync_repo(arg1) == 0) ? 0 : 1;
    } else if (strcmp(action, "sync-host") == 0) {
        size_t imported = 0;
        if (pacfiend_sync_host_pacman_db(&imported) != 0) {
            fprintf(stderr, "[pacfiend] Host pacman read-only sync failed.\n");
            rc = 1;
        } else {
            printf("[pacfiend] Read-only host pacman import complete: %lu package(s) -> %s\n",
                   (unsigned long)imported, g_pacfiend_paths.installed_pkg_bin);
        }
    } else if (strcmp(action, "install") == 0) {
        if (!arg1) {
            fprintf(stderr, "[pacfiend] --install requires a package name or .pkg.tar.* path.\n");
            rc = 1;
        } else {
            rc = (pacfiend_fsm_install(arg1) == 0) ? 0 : 1;
        }
    } else if (strcmp(action, "remove") == 0) {
        if (!arg1) {
            fprintf(stderr, "[pacfiend] --remove requires a package name.\n");
            rc = 1;
        } else {
            rc = (pacfiend_fsm_remove(arg1) == 0) ? 0 : 1;
        }
    } else if (strcmp(action, "search") == 0) {
        rc = (pacfiend_db_search(arg1) == 0) ? 0 : 1;
    } else if (strcmp(action, "status") == 0) {
        rc = (pacfiend_db_print_status(arg1) == 0) ? 0 : 1;
    } else if (strcmp(action, "extract") == 0) {
        if (!arg1 || !arg2) {
            fprintf(stderr, "[pacfiend] --extract requires <archive.pkg.tar.*> <dest_dir>.\n");
            rc = 1;
        } else {
            rc = (pacfiend_fsm_extract(arg1, arg2) == 0) ? 0 : 1;
        }
    } else if (strcmp(action, "complete") == 0) {
        (void)utility_ac_query(g_pacfiend_paths.autocomplete_bin, arg1 ? arg1 : "", 99U, pf_plain_ac_cb, NULL, NULL);
    } else if (strcmp(action, "complete-installed") == 0) {
        (void)utility_ac_query(g_pacfiend_paths.installed_autocomplete_bin, arg1 ? arg1 : "", 99U, pf_plain_ac_cb, NULL, NULL);
    } else {
        fprintf(stderr, "[pacfiend] Unknown command: %s\n", action);
        rc = 1;
    }

    pacfiend_config_cleanup();
    return rc;
}

int pacfiend_main(int argc, char **argv) {
    return pacfiend_dispatch_args(argc, argv);
}

#ifdef PACFIEND_STANDALONE_BUILD
int main(int argc, char **argv) {
    return pacfiend_main(argc, argv);
}
#endif
