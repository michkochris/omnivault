/******************************************************************************
 * Filename:    pacfiend_db.c
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Binary-neutral /srv/lib database wrapper for pacfiend.
 *              Under pacman_host=auto, reads /var/lib/pacman/local/<pkg>/desc
 *              strictly READ-ONLY and imports metadata into /srv/lib via Layer 0
 *              utility_tri_pkg_record_installed() without EVER mutating host
 *              /var/lib/pacman.
 * LICENSE:     GPL v3
 ******************************************************************************/

#include "pacfiend_db.h"
#include "pacfiend_config.h"
#include "utility_state.h"
#include "utility_tri_pkg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <errno.h>
#include <time.h>

static int pf_mkdir_p(const char *dir_path) {
    char tmp[1024];
    char *p;
    size_t len;

    if (!dir_path || dir_path[0] == '\0') return 0;
    len = strlen(dir_path);
    if (len >= sizeof(tmp)) return -1;
    memcpy(tmp, dir_path, len + 1U);

    if (len > 1U && tmp[len - 1U] == '/') {
        tmp[len - 1U] = '\0';
    }
    for (p = tmp + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
                return -1;
            }
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

static void pf_trim_eol(char *s) {
    size_t n;
    if (!s) return;
    n = strlen(s);
    while (n > 0 && (s[n - 1U] == '\r' || s[n - 1U] == '\n' ||
                     s[n - 1U] == ' '  || s[n - 1U] == '\t')) {
        s[--n] = '\0';
    }
}

int pacfiend_db_ensure_dirs(void) {
    if (pf_mkdir_p(g_pacfiend_paths.base_dir) != 0) {
        return -1;
    }
    if (pf_mkdir_p(g_pacfiend_paths.cache_dir) != 0) {
        return -1;
    }
    if (pf_mkdir_p(g_pacfiend_paths.installed_dir) != 0) {
        return -1;
    }
    return 0;
}

static int pf_parse_pacman_desc_file(
    const char *desc_path,
    char *name_out, size_t name_sz,
    char *ver_out,  size_t ver_sz,
    char *arch_out, size_t arch_sz
) {
    FILE *fp;
    char line[512];
    int field = 0; /* 1=NAME, 2=VERSION, 3=ARCH */

    name_out[0] = '\0';
    ver_out[0]  = '\0';
    arch_out[0] = '\0';

    fp = fopen(desc_path, "rb");
    if (!fp) return -1;

    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        pf_trim_eol(line);
        if (line[0] == '\0') {
            field = 0;
            continue;
        }
        if (line[0] == '%') {
            if (strcmp(line, "%NAME%") == 0) {
                field = 1;
            } else if (strcmp(line, "%VERSION%") == 0) {
                field = 2;
            } else if (strcmp(line, "%ARCH%") == 0) {
                field = 3;
            } else {
                field = 0;
            }
            continue;
        }
        if (field == 1 && name_out[0] == '\0') {
            strncpy(name_out, line, name_sz - 1U);
            name_out[name_sz - 1U] = '\0';
        } else if (field == 2 && ver_out[0] == '\0') {
            strncpy(ver_out, line, ver_sz - 1U);
            ver_out[ver_sz - 1U] = '\0';
        } else if (field == 3 && arch_out[0] == '\0') {
            strncpy(arch_out, line, arch_sz - 1U);
            arch_out[arch_sz - 1U] = '\0';
        }
    }

    fclose(fp);
    return (name_out[0] != '\0' && ver_out[0] != '\0') ? 0 : -1;
}

int pacfiend_sync_host_pacman_db(size_t *out_imported) {
    const char *local_dir;
    DIR *dp;
    struct dirent *ent;
    size_t imported = 0;

    if (out_imported) *out_imported = 0;

    if (strcmp(g_pacfiend_cfg.pacman_host, "none") == 0) {
        if (g_pacfiend_verbose) {
            fprintf(stderr, "[pacfiend] pacman_host=none; skipping read-only host pacman import.\n");
        }
        return 0;
    }

    if (pacfiend_db_ensure_dirs() != 0) {
        return -1;
    }

    local_dir = (g_pacfiend_pacman_db_path && g_pacfiend_pacman_db_path[0] != '\0')
              ? g_pacfiend_pacman_db_path
              : "/var/lib/pacman/local";

    dp = opendir(local_dir);
    if (!dp) {
        /* Not an Arch host or /var/lib/pacman/local absent — clean no-op */
        return 0;
    }

    while ((ent = readdir(dp)) != NULL) {
        char desc_path[1024];
        char pkg_name[UTILITY_PKG_NAME_MAX];
        char pkg_ver[UTILITY_PKG_VER_MAX];
        char pkg_arch[UTILITY_PKG_ARCH_MAX];
        size_t dlen, elen;

        if (ent->d_name[0] == '.') continue;
        if (strcmp(ent->d_name, "ALPM_DB_VERSION") == 0) continue;

        dlen = strlen(local_dir);
        elen = strlen(ent->d_name);
        if (dlen + 1U + elen + 6U >= sizeof(desc_path)) continue;
        memcpy(desc_path, local_dir, dlen);
        desc_path[dlen] = '/';
        memcpy(desc_path + dlen + 1U, ent->d_name, elen);
        memcpy(desc_path + dlen + 1U + elen, "/desc", 6U);

        if (pf_parse_pacman_desc_file(desc_path, pkg_name, sizeof(pkg_name),
                                      pkg_ver, sizeof(pkg_ver),
                                      pkg_arch, sizeof(pkg_arch)) == 0) {
            utility_installed_record_t irec;
            memset(&irec, 0, sizeof(irec));
            strncpy(irec.name, pkg_name, sizeof(irec.name) - 1U);
            strncpy(irec.version, pkg_ver, sizeof(irec.version) - 1U);
            strncpy(irec.arch, pkg_arch[0] ? pkg_arch : g_pacfiend_cfg.target_arch, sizeof(irec.arch) - 1U);
            irec.install_time = (uint64_t)time(NULL);
            irec.file_count   = 0U;
            irec.flags        = 1U; /* Imported read-only from host pacman */

            if (utility_tri_pkg_record_installed(&g_pacfiend_paths, &irec) == UTILITY_SUCCESS) {
                imported++;
            }
        }
    }

    closedir(dp);
    if (out_imported) *out_imported = imported;
    return 0;
}

typedef struct {
    const char *filter;
    size_t      shown;
} pf_status_ctx_t;

static int pf_installed_ac_cb(const char *name, void *ctx) {
    pf_status_ctx_t *sctx = (pf_status_ctx_t *)ctx;
    utility_installed_record_t rec;
    if (!name || !sctx) return 1;
    if (sctx->filter && sctx->filter[0] != '\0' && strcmp(name, sctx->filter) != 0) {
        return 0;
    }
    if (utility_installed_pkg_lookup(g_pacfiend_paths.installed_pkg_bin, name, &rec) == UTILITY_SUCCESS) {
        printf("  %-28s %-20s %-10s [installed] files=%u\n",
               rec.name, rec.version, rec.arch, (unsigned)rec.file_count);
    } else {
        printf("  %-28s [installed]\n", name);
    }
    sctx->shown++;
    return 0;
}

int pacfiend_db_print_status(const char *filter_pkg) {
    pf_status_ctx_t sctx;
    sctx.filter = filter_pkg;
    sctx.shown  = 0;

    printf("=== pacfiend Installed Package State (%s) ===\n", g_pacfiend_paths.installed_pkg_bin);
    if (filter_pkg && filter_pkg[0] != '\0') {
        utility_installed_record_t rec;
        if (utility_installed_pkg_lookup(g_pacfiend_paths.installed_pkg_bin, filter_pkg, &rec) == UTILITY_SUCCESS) {
            printf("  %-28s %-20s %-10s [installed] files=%u manifest=%s\n",
                   rec.name, rec.version, rec.arch, (unsigned)rec.file_count,
                   rec.manifest[0] ? rec.manifest : "(host-imported)");
            sctx.shown = 1;
        }
    } else {
        (void)utility_ac_query(
            g_pacfiend_paths.installed_autocomplete_bin,
            "",
            4096U,
            pf_installed_ac_cb,
            &sctx,
            NULL
        );
    }

    if (sctx.shown == 0) {
        if (filter_pkg && filter_pkg[0] != '\0') {
            printf("  Package '%s' is not installed in %s\n", filter_pkg, g_pacfiend_paths.base_dir);
        } else {
            printf("  (no packages installed in %s)\n", g_pacfiend_paths.base_dir);
        }
    }
    return 0;
}

static int pf_search_cb(const char *name, void *ctx) {
    utility_pkg_record_t rec;
    size_t *count = (size_t *)ctx;
    if (utility_pkginfo_lookup(g_pacfiend_paths.pkginfo_bin, name, &rec) == UTILITY_SUCCESS) {
        printf("%-30s %-20s %-10s %s\n", rec.name, rec.version, rec.arch, rec.filename);
    } else {
        printf("%s\n", name);
    }
    if (count) (*count)++;
    return 0;
}

int pacfiend_db_search(const char *prefix) {
    size_t matches = 0;
    const char *pfx = prefix ? prefix : "";
    (void)utility_ac_query(
        g_pacfiend_paths.autocomplete_bin,
        pfx,
        99U,
        pf_search_cb,
        &matches,
        NULL
    );
    if (matches == 0) {
        printf("[pacfiend] No matching packages for '%s' in %s\n",
               pfx, g_pacfiend_paths.base_dir);
    }
    return 0;
}
