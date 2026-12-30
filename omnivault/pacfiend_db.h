/******************************************************************************
 * Filename:    pacfiend_db.h
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Binary-neutral /srv/lib database bridge for pacfiend and
 *              strictly read-only host /var/lib/pacman/local importer.
 * LICENSE:     GPL v3
 ******************************************************************************/

#ifndef PACFIEND_DB_H
#define PACFIEND_DB_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int pacfiend_db_ensure_dirs(void);
int pacfiend_sync_host_pacman_db(size_t *out_imported);
int pacfiend_db_print_status(const char *filter_pkg);
int pacfiend_db_search(const char *prefix);

#ifdef __cplusplus
}
#endif

#endif /* PACFIEND_DB_H */
