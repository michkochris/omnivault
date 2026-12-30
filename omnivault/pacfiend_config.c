/******************************************************************************
 * Filename:    pacfiend_config.c
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Cascading configuration loader for pacfiend:
 *              /etc/arch-utils/arch-utils-config -> optional pacfiendconfig
 *              via Layer 0 utility_tri_cfg_load_stack() (/srv/lib ONLY).
 * LICENSE:     GPL v3
 ******************************************************************************/

#include "pacfiend_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

utility_tri_cfg_t    g_pacfiend_cfg;
utility_repo_paths_t g_pacfiend_paths;
char                *g_pacfiend_config_path    = NULL;
char                *g_pacfiend_pacman_db_path = NULL;
char                *g_pacfiend_log_dir        = NULL;
char                *g_pacfiend_build_dir      = NULL;
int                  g_pacfiend_verbose        = 0;
int                  g_pacfiend_dry_run        = 0;

static char *pf_strdup(const char *s) {
    size_t len;
    char *copy;
    if (!s) return NULL;
    len = strlen(s);
    copy = (char *)malloc(len + 1U);
    if (!copy) return NULL;
    memcpy(copy, s, len + 1U);
    return copy;
}

static int pacfiend_overlay_extra_kv(const char *key, const char *val, void *ctx) {
    (void)ctx;
    if (!key || !val || val[0] == '\0') return 0;

    if (strcmp(key, "pacman_local_db") == 0) {
        free(g_pacfiend_pacman_db_path);
        g_pacfiend_pacman_db_path = pf_strdup(val);
    } else if (strcmp(key, "pacfiend_log_dir") == 0 || strcmp(key, "log_dir") == 0) {
        free(g_pacfiend_log_dir);
        g_pacfiend_log_dir = pf_strdup(val);
    } else if (strcmp(key, "crackpkg_build_dir") == 0) {
        free(g_pacfiend_build_dir);
        g_pacfiend_build_dir = pf_strdup(val);
    } else if (strcmp(key, "repo_base_url") == 0) {
        (void)utility_tri_cfg_set_kv(&g_pacfiend_cfg, "arch_mirror_url", val, NULL);
    } else if (strcmp(key, "library_path") == 0) {
        (void)utility_tri_cfg_set_kv(&g_pacfiend_cfg, "arch_dir", val, NULL);
    }
    return 0;
}

int pacfiend_config_refresh_paths(void) {
    if (utility_tri_cfg_resolve_paths(&g_pacfiend_cfg, UTILITY_DISTRO_ARCH, &g_pacfiend_paths) != UTILITY_SUCCESS) {
        return -1;
    }

    if (!g_pacfiend_pacman_db_path) {
        g_pacfiend_pacman_db_path = pf_strdup("/var/lib/pacman/local");
    }
    if (!g_pacfiend_log_dir) {
        g_pacfiend_log_dir = pf_strdup("/srv/lib/arch-utils_dir/pacfiend_logs");
    }
    if (!g_pacfiend_build_dir) {
        g_pacfiend_build_dir = pf_strdup(g_pacfiend_cfg.build_dir);
    }

    return 0;
}

int pacfiend_config_init(const char *custom_config_path) {
    const char *env_path = getenv("PACFIEND_CONFIG_PATH");
    const char *overlay_path = NULL;
    utility_error_t rc;

    /*
     * Strict cascading overlap (zero hardcoded overrides in Layer 0):
     *   1. Master Layer 0 config: /etc/arch-utils/arch-utils-config (or ARCH_UTILS_CONFIG_PATH)
     *   2. Optional pacfiend overlay: --config= > $PACFIEND_CONFIG_PATH > /etc/pacfiend/pacfiendconfig
     */
    if (custom_config_path && access(custom_config_path, R_OK) == 0) {
        overlay_path = custom_config_path;
    } else if (env_path && env_path[0] != '\0' && access(env_path, R_OK) == 0) {
        overlay_path = env_path;
    } else if (access("/etc/pacfiend/pacfiendconfig", R_OK) == 0) {
        overlay_path = "/etc/pacfiend/pacfiendconfig";
    }

    free(g_pacfiend_config_path);
    g_pacfiend_config_path = overlay_path ? pf_strdup(overlay_path) : NULL;

    rc = utility_tri_cfg_load_stack(
        &g_pacfiend_cfg,
        NULL,
        overlay_path,
        pacfiend_overlay_extra_kv,
        NULL
    );
    if (rc != UTILITY_SUCCESS) {
        utility_tri_cfg_init(&g_pacfiend_cfg);
    }

    return pacfiend_config_refresh_paths();
}

void pacfiend_config_cleanup(void) {
    free(g_pacfiend_config_path);
    free(g_pacfiend_pacman_db_path);
    free(g_pacfiend_log_dir);
    free(g_pacfiend_build_dir);
    g_pacfiend_config_path    = NULL;
    g_pacfiend_pacman_db_path = NULL;
    g_pacfiend_log_dir        = NULL;
    g_pacfiend_build_dir      = NULL;
}
