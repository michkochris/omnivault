/******************************************************************************
 * Filename:    pacfiend_fsm.h
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Layer 2 transaction engine for pacfiend wired strictly onto
 *              Layer 0 utility_tri_pkg_get_ops(UTILITY_DISTRO_ARCH).
 * LICENSE:     GPL v3
 ******************************************************************************/

#ifndef PACFIEND_FSM_H
#define PACFIEND_FSM_H

#ifdef __cplusplus
extern "C" {
#endif

int pacfiend_fsm_sync_repo(const char *local_db_path);
int pacfiend_fsm_install(const char *pkg_or_archive);
int pacfiend_fsm_remove(const char *pkg_name);
int pacfiend_fsm_extract(const char *archive_path, const char *dest_dir);

#ifdef __cplusplus
}
#endif

#endif /* PACFIEND_FSM_H */
