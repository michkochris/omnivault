/******************************************************************************
 * Filename:    pacfiend_config.h
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Cascading configuration overlay for pacfiend (Arch Linux / ALPM
 *              Layer 2 package manager on Layer 0 libarchutils.a).
 *              Inherits master /etc/arch-utils/arch-utils-config and optionally
 *              overlaps pacfiendconfig via utility_tri_cfg_load_stack() without
 *              hardcoding any upper-layer filename inside Layer 0.
 * LICENSE:     GPL v3
 ******************************************************************************/

#ifndef PACFIEND_CONFIG_H
#define PACFIEND_CONFIG_H

#include "utility_config.h"
#include "utility_tri_pkg.h"

#ifdef __cplusplus
extern "C" {
#endif

extern utility_tri_cfg_t    g_pacfiend_cfg;
extern utility_repo_paths_t g_pacfiend_paths;
extern char                *g_pacfiend_config_path;
extern char                *g_pacfiend_pacman_db_path;
extern char                *g_pacfiend_log_dir;
extern char                *g_pacfiend_build_dir;
extern int                  g_pacfiend_verbose;
extern int                  g_pacfiend_dry_run;

int  pacfiend_config_init(const char *custom_config_path);
int  pacfiend_config_refresh_paths(void);
void pacfiend_config_cleanup(void);

#ifdef __cplusplus
}
#endif

#endif /* PACFIEND_CONFIG_H */
