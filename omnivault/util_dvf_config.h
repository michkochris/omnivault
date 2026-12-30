/******************************************************************************
 * Filename:    util_dvf_config.h
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Cascading configuration declarations for util_dvf backed by
 *              Layer 0 arch-utils-config -> /etc/dvf/dvfconfig inheritance.
 * LICENSE:     GPL v3
 ******************************************************************************/

#ifndef UTIL_DVF_CONFIG_H
#define UTIL_DVF_CONFIG_H

#include "util_dvf_portable.h"
#include "utility_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif

extern utility_tri_cfg_t g_dvf_layer0_cfg;
extern utility_repo_paths_t g_dvf_repo_paths;

extern char *g_dvf_base_dir;
extern char *g_dvf_config_path;
extern char *g_dvf_install_dir;
extern char *g_dvf_library_path;
extern char *g_dvf_rpm_db_path;
extern char *g_dvf_cache_dir;
extern char *g_dvf_log_dir;
extern char *g_dvf_repo_base_url;
extern int g_dvf_verbose_mode;
extern int g_dvf_dry_run;

int util_dvf_config_init(const char *custom_config_path);
int util_dvf_config_refresh_paths(void);
void util_dvf_config_cleanup(void);
char *util_dvf_get_config_value(const char *filepath, const char *key);

#ifdef __cplusplus
}
#endif

#endif /* UTIL_DVF_CONFIG_H */
