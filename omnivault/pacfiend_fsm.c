/******************************************************************************
 * Filename:    pacfiend_fsm.c
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Layer 2 transaction FSM for pacfiend wired onto Layer 0
 *              utility_tri_pkg_get_ops(UTILITY_DISTRO_ARCH), Layer 0 parallel
 *              HTTP downloader, SHA-256 verification, and 4-gate ArchGate.
 * LICENSE:     GPL v3
 ******************************************************************************/

#include "pacfiend_fsm.h"
#include "pacfiend_config.h"
#include "pacfiend_db.h"
#include "utility_tri_pkg.h"
#include "utility_state.h"
#include "utility_network.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    const utility_ui_theme_t *theme;
} pf_progress_ctx_t;

static void pf_init_theme(utility_ui_theme_t *theme) {
    utility_ui_theme_arch_utils(theme);
    theme->tool_name     = "pacfiend";
    theme->banner_prefix = "[pacfiend]";
    theme->color_primary = "\033[1;36m";
    theme->color_accent  = "\033[1;34m";
}

static void pf_on_progress(uint64_t done, uint64_t total, void *ctx) {
    pf_progress_ctx_t *pctx = (pf_progress_ctx_t *)ctx;
    double pct = (total > 0) ? ((double)done * 100.0 / (double)total) : (done > 0 ? 50.0 : 0.0);
    if (!pctx) return;
    utility_ui_print_progress_line(pctx->theme, stdout, "pacfiend", pct, 0);
}

static int pf_is_local_archive(const char *arg) {
    if (!arg || arg[0] == '\0') return 0;
    if (access(arg, R_OK) == 0) {
        if (strstr(arg, ".pkg.tar") != NULL || strchr(arg, '/') != NULL) {
            return 1;
        }
    }
    return 0;
}

int pacfiend_fsm_sync_repo(const char *local_db_path) {
    const utility_tri_repo_ops_t *ops = utility_tri_pkg_get_ops(UTILITY_DISTRO_ARCH);
    utility_ui_theme_t theme;
    pf_progress_ctx_t pctx;
    uint32_t pkg_count = 0;
    utility_error_t rc;

    if (!ops) {
        fprintf(stderr, "[pacfiend] Arch ALPM backend unavailable.\n");
        return -1;
    }

    pf_init_theme(&theme);
    pctx.theme = &theme;

    utility_ui_print_update_start(&theme, stdout, "arch-alpm", g_pacfiend_cfg.target_arch);

    if (local_db_path && local_db_path[0] != '\0') {
        utility_ui_print_progress_line(&theme, stdout, "pacfiend", 25.0, 0);
        rc = ops->index_from_file(&g_pacfiend_cfg, local_db_path, &pkg_count);
    } else {
        rc = ops->sync_index(&g_pacfiend_cfg, pf_on_progress, &pctx, &pkg_count);
    }

    if (rc != UTILITY_SUCCESS) {
        fprintf(stdout, "\n");
        fprintf(stderr, "[pacfiend] Repository sync failed (code %d)\n", (int)rc);
        return -1;
    }

    utility_ui_print_progress_line(&theme, stdout, "pacfiend", 100.0, 1);
    utility_ui_print_update_complete(&theme, stdout, pkg_count, g_pacfiend_paths.base_dir);
    return 0;
}

int pacfiend_fsm_install(const char *pkg_or_archive) {
    const utility_tri_repo_ops_t *ops = utility_tri_pkg_get_ops(UTILITY_DISTRO_ARCH);
    char resolved_path[UTILITY_CFG_PATH_MAX];
    char expected_sha[65];
    utility_error_t rc;

    if (!ops || !pkg_or_archive || pkg_or_archive[0] == '\0') {
        return -1;
    }

    resolved_path[0] = '\0';
    expected_sha[0]  = '\0';

    if (pf_is_local_archive(pkg_or_archive)) {
        strncpy(resolved_path, pkg_or_archive, sizeof(resolved_path) - 1U);
        resolved_path[sizeof(resolved_path) - 1U] = '\0';
    } else {
        utility_pkg_record_t rec;
        utility_dl_job_t job;
        char url_bufs[1][UTILITY_CFG_URL_MAX];
        char dest_bufs[1][UTILITY_CFG_PATH_MAX];
        char sha_bufs[1][65];
        const char *pkgs[1];
        size_t job_count = 0;

        if (utility_pkginfo_lookup(g_pacfiend_paths.pkginfo_bin, pkg_or_archive, &rec) != UTILITY_SUCCESS) {
            fprintf(stderr, "[pacfiend] Package '%s' not found in %s (run --sync first)\n",
                    pkg_or_archive, g_pacfiend_paths.pkginfo_bin);
            return -1;
        }
        strncpy(expected_sha, rec.sha256, sizeof(expected_sha) - 1U);
        expected_sha[sizeof(expected_sha) - 1U] = '\0';

        pkgs[0] = pkg_or_archive;
        memset(&job, 0, sizeof(job));
        rc = ops->build_download_jobs(
            &g_pacfiend_cfg,
            pkgs,
            1U,
            &job,
            url_bufs,
            dest_bufs,
            sha_bufs,
            &job_count
        );
        if (rc != UTILITY_SUCCESS || job_count == 0) {
            fprintf(stderr, "[pacfiend] Failed to construct download job for '%s' (code %d)\n",
                    pkg_or_archive, (int)rc);
            return -1;
        }

        if (g_pacfiend_dry_run) {
            printf("[pacfiend][dry-run] Would fetch %s -> %s and install into %s\n",
                   job.url, job.dest_path, g_pacfiend_cfg.target_root);
            return 0;
        }

        (void)pacfiend_db_ensure_dirs();
        rc = utility_repo_download_multiple(&g_pacfiend_cfg, &job, 1U, NULL, NULL);
        if (rc != UTILITY_SUCCESS || job.result != UTILITY_SUCCESS) {
            fprintf(stderr, "[pacfiend] Download failed for '%s' (%s, code %d)\n",
                    pkg_or_archive, job.url, (int)(rc != UTILITY_SUCCESS ? rc : job.result));
            return -1;
        }

        strncpy(resolved_path, job.dest_path, sizeof(resolved_path) - 1U);
        resolved_path[sizeof(resolved_path) - 1U] = '\0';
    }

    if (g_pacfiend_dry_run) {
        printf("[pacfiend][dry-run] Would verify & install %s into %s (arch=%s)\n",
               resolved_path, g_pacfiend_cfg.target_root, g_pacfiend_cfg.target_arch);
        return 0;
    }

    rc = ops->install_primitive(
        &g_pacfiend_cfg,
        resolved_path,
        (expected_sha[0] != '\0') ? expected_sha : NULL,
        NULL
    );
    if (rc != UTILITY_SUCCESS) {
        fprintf(stderr, "[pacfiend] Install failed for '%s' (code %d)\n", pkg_or_archive, (int)rc);
        return -1;
    }

    printf("[pacfiend] Installed '%s' cleanly into %s (arch=%s)\n",
           pkg_or_archive, g_pacfiend_cfg.target_root, g_pacfiend_cfg.target_arch);
    return 0;
}

int pacfiend_fsm_remove(const char *pkg_name) {
    const utility_tri_repo_ops_t *ops = utility_tri_pkg_get_ops(UTILITY_DISTRO_ARCH);
    utility_error_t rc;

    if (!ops || !pkg_name || pkg_name[0] == '\0') {
        return -1;
    }

    if (g_pacfiend_dry_run) {
        printf("[pacfiend][dry-run] Would LIFO uninstall '%s' from %s\n",
               pkg_name, g_pacfiend_cfg.target_root);
        return 0;
    }

    rc = ops->remove_primitive(&g_pacfiend_cfg, pkg_name);
    if (rc != UTILITY_SUCCESS) {
        fprintf(stderr, "[pacfiend] Remove failed for '%s' (code %d)\n", pkg_name, (int)rc);
        return -1;
    }

    printf("[pacfiend] Removed '%s' cleanly from %s\n", pkg_name, g_pacfiend_cfg.target_root);
    return 0;
}

int pacfiend_fsm_extract(const char *archive_path, const char *dest_dir) {
    utility_error_t rc;
    if (!archive_path || archive_path[0] == '\0' || !dest_dir || dest_dir[0] == '\0') {
        return -1;
    }
    rc = utility_tri_pkg_extract(archive_path, dest_dir);
    if (rc != UTILITY_SUCCESS) {
        fprintf(stderr, "[pacfiend] Extract failed for '%s' -> '%s' (code %d)\n",
                archive_path, dest_dir, (int)rc);
        return -1;
    }
    printf("[pacfiend] Extracted '%s' into %s\n", archive_path, dest_dir);
    return 0;
}
