/******************************************************************************
 * Filename:    util_dvf_config.c
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Cascading configuration parser for util_dvf:
 *              /etc/arch-utils/arch-utils-config -> /etc/dvf/dvfconfig
 *              via Layer 0 utility_tri_cfg_load_stack() (/srv/lib ONLY).
 * LICENSE:     GPL v3
 ******************************************************************************/

#include "util_dvf_portable.h"
#include "util_dvf_config.h"
#include "util_dvf_db.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <ctype.h>

utility_tri_cfg_t g_dvf_layer0_cfg;
utility_repo_paths_t g_dvf_repo_paths;

char *g_dvf_base_dir = NULL;
char *g_dvf_config_path = NULL;
char *g_dvf_install_dir = NULL;
char *g_dvf_library_path = NULL;
char *g_dvf_rpm_db_path = NULL;
char *g_dvf_cache_dir = NULL;
char *g_dvf_log_dir = NULL;
char *g_dvf_repo_base_url = NULL;
int g_dvf_verbose_mode = 0;
int g_dvf_dry_run = 0;

static char *dvf_strdup(const char *s) {
    size_t len;
    char *copy;
    if (!s) return NULL;
    len = strlen(s);
    copy = (char *)malloc(len + 1U);
    if (!copy) return NULL;
    memcpy(copy, s, len + 1U);
    return copy;
}

static char *trim_whitespace(char *str) {
    char *end;
    while (isspace((unsigned char)*str)) str++;
    if (*str == 0) return str;
    end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) end--;
    end[1] = '\0';
    return str;
}

char *util_dvf_get_config_value(const char *filepath, const char *key) {
    FILE *fp;
    char line[1024];
    char *val = NULL;

    if (!filepath || !key) return NULL;
    fp = fopen(filepath, "r");
    if (!fp) return NULL;

    while (fgets(line, (int)sizeof(line), fp)) {
        char *p = trim_whitespace(line);
        char *eq;
        if (p[0] == '#' || p[0] == '\0') continue;
        eq = strchr(p, '=');
        if (eq) {
            *eq = '\0';
            if (strcmp(trim_whitespace(p), key) == 0) {
                val = dvf_strdup(trim_whitespace(eq + 1));
                break;
            }
        }
    }
    fclose(fp);
    return val;
}

static int dvf_overlay_extra_kv(const char *key, const char *val, void *ctx) {
    (void)ctx;
    if (!key || !val) return 0;

    if (strcmp(key, "library_path") == 0 && val[0] != '\0') {
        (void)utility_tri_cfg_set_kv(&g_dvf_layer0_cfg, "fedora_dir", val, NULL);
    } else if (strcmp(key, "repo_base_url") == 0 && val[0] != '\0') {
        (void)utility_tri_cfg_set_kv(&g_dvf_layer0_cfg, "fedora_mirror_url", val, NULL);
    } else if (strcmp(key, "rpm_db_path") == 0 && val[0] != '\0') {
        free(g_dvf_rpm_db_path);
        g_dvf_rpm_db_path = dvf_strdup(val);
    } else if (strcmp(key, "cache_dir") == 0 && val[0] != '\0') {
        free(g_dvf_cache_dir);
        g_dvf_cache_dir = dvf_strdup(val);
    } else if (strcmp(key, "log_dir") == 0 && val[0] != '\0') {
        free(g_dvf_log_dir);
        g_dvf_log_dir = dvf_strdup(val);
    }
    return 0;
}

int util_dvf_config_refresh_paths(void) {
    if (utility_tri_cfg_resolve_paths(&g_dvf_layer0_cfg, UTILITY_DISTRO_FEDORA, &g_dvf_repo_paths) != UTILITY_SUCCESS) {
        return -1;
    }

    free(g_dvf_base_dir);
    g_dvf_base_dir = dvf_strdup(g_dvf_layer0_cfg.arch_utils_dir);

    free(g_dvf_install_dir);
    g_dvf_install_dir = dvf_strdup(g_dvf_layer0_cfg.target_root);

    free(g_dvf_library_path);
    g_dvf_library_path = dvf_strdup(g_dvf_repo_paths.base_dir);

    if (!g_dvf_rpm_db_path) {
        g_dvf_rpm_db_path = dvf_strdup("/var/lib/rpm");
    }
    if (!g_dvf_cache_dir) {
        g_dvf_cache_dir = dvf_strdup(g_dvf_repo_paths.cache_dir);
    }
    if (!g_dvf_log_dir) {
        g_dvf_log_dir = dvf_strdup("/srv/lib/arch-utils_dir/dvf_logs");
    }

    free(g_dvf_repo_base_url);
    g_dvf_repo_base_url = dvf_strdup(g_dvf_layer0_cfg.fedora_mirror_url);

    return 0;
}

int util_dvf_config_init(const char *custom_config_path) {
    const char *env_path = getenv("DVF_CONFIG_PATH");
    const char *overlay_path = NULL;
    utility_error_t rc;

    /* Strict cascading order: /etc/arch-utils/arch-utils-config -> custom/DVF_CONFIG_PATH//etc/dvf/dvfconfig */
    if (custom_config_path && access(custom_config_path, R_OK) == 0) {
        overlay_path = custom_config_path;
    } else if (env_path && access(env_path, R_OK) == 0) {
        overlay_path = env_path;
    } else if (access("/etc/dvf/dvfconfig", R_OK) == 0) {
        overlay_path = "/etc/dvf/dvfconfig";
    }

    free(g_dvf_config_path);
    g_dvf_config_path = overlay_path ? dvf_strdup(overlay_path) : NULL;

    rc = utility_tri_cfg_load_stack(
        &g_dvf_layer0_cfg,
        NULL,
        overlay_path,
        dvf_overlay_extra_kv,
        NULL
    );
    if (rc != UTILITY_SUCCESS) {
        utility_tri_cfg_init(&g_dvf_layer0_cfg);
    }

    if (util_dvf_config_refresh_paths() != 0) {
        return -1;
    }

    return util_dvf_db_init();
}

void util_dvf_config_cleanup(void) {
    free(g_dvf_base_dir);
    free(g_dvf_config_path);
    free(g_dvf_install_dir);
    free(g_dvf_library_path);
    free(g_dvf_rpm_db_path);
    free(g_dvf_cache_dir);
    free(g_dvf_log_dir);
    free(g_dvf_repo_base_url);
    g_dvf_base_dir = NULL;
    g_dvf_config_path = NULL;
    g_dvf_install_dir = NULL;
    g_dvf_library_path = NULL;
    g_dvf_rpm_db_path = NULL;
    g_dvf_cache_dir = NULL;
    g_dvf_log_dir = NULL;
    g_dvf_repo_base_url = NULL;
    util_dvf_db_cleanup();
}
