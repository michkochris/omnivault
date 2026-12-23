/******************************************************************************
 * Filename:    util_dvf_db.c
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Binary database engine & read-only host RPM sync into Layer 0
 *              /srv/lib binary-neutral installed_pkg.bin + installed_autocomplete.bin
 *              (NEVER mutates /var/lib/rpm).
 * LICENSE:     GPL v3
 ******************************************************************************/

#include "util_dvf_portable.h"
#include "util_dvf_db.h"
#include "util_dvf_config.h"
#include "utility_tri_pkg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>

/* Helper to recursively create directories (mkdir -p equivalent in C89) */
static int mkdir_p(const char *dir_path) {
    char tmp[PATH_MAX];
    char *p = NULL;
    size_t len;

    if (!dir_path || dir_path[0] == '\0') return 0;
    len = strlen(dir_path);
    if (len >= sizeof(tmp)) return -1;
    memcpy(tmp, dir_path, len + 1U);

    if (len > 1 && tmp[len - 1] == '/') {
        tmp[len - 1] = '\0';
    }

    for (p = tmp + 1; *p; p++) {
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

int util_dvf_db_init(void) {
    if (!g_dvf_library_path) {
        return -1;
    }
    if (mkdir_p(g_dvf_library_path) != 0) {
        if (errno == EACCES || errno == EPERM) {
            return 0;
        }
        return -1;
    }
    return 0;
}

void util_dvf_db_cleanup(void) {
    /* Binary stores are committed atomically on write; nothing to tear down. */
}

void util_dvf_get_pkg_db_path(const DvfPkgInfo *pkg, char *dest, size_t max_len) {
    if (!pkg || !dest || max_len == 0) return;
    snprintf(dest, max_len, "%s/installed/%s-%s-%s.%s/pkginfo.bin",
             g_dvf_library_path ? g_dvf_library_path : UTILITY_DEFAULT_FEDORA_DIR,
             pkg->name, pkg->version, pkg->release, pkg->arch);
}

int util_dvf_save_pkg_info(const DvfPkgInfo *pkg) {
    utility_installed_record_t irec;
    size_t nlen;

    if (!pkg || pkg->name[0] == '\0') return -1;

    memset(&irec, 0, sizeof(irec));
    nlen = strlen(pkg->name);
    if (nlen >= sizeof(irec.name)) nlen = sizeof(irec.name) - 1U;
    memcpy(irec.name, pkg->name, nlen);
    irec.name[nlen] = '\0';

    if (pkg->release[0] != '\0') {
        snprintf(irec.version, sizeof(irec.version), "%.31s-%.31s",
                 pkg->version[0] ? pkg->version : "0", pkg->release);
    } else {
        snprintf(irec.version, sizeof(irec.version), "%.63s",
                 pkg->version[0] ? pkg->version : "0");
    }

    snprintf(irec.arch, sizeof(irec.arch), "%.31s", pkg->arch[0] ? pkg->arch : "x86_64");
    irec.install_time = (uint64_t)time(NULL);
    irec.file_count = (uint32_t)(pkg->file_count > 0 ? pkg->file_count : 0);
    irec.flags = 1U; /* Imported / recorded via util_dvf */

    if (utility_tri_pkg_record_installed(&g_dvf_repo_paths, &irec) != UTILITY_SUCCESS) {
        return -1;
    }
    return 0;
}

int util_dvf_load_pkg_info(const char *name, const char *version, const char *release, const char *arch, DvfPkgInfo *pkg) {
    utility_installed_record_t irec;
    (void)version;
    (void)release;
    (void)arch;

    if (!name || !pkg) return -1;
    if (utility_installed_pkg_lookup(g_dvf_repo_paths.installed_pkg_bin, name, &irec) != UTILITY_SUCCESS) {
        return -1;
    }

    memset(pkg, 0, sizeof(*pkg));
    snprintf(pkg->name, sizeof(pkg->name), "%s", irec.name);
    snprintf(pkg->version, sizeof(pkg->version), "%s", irec.version);
    snprintf(pkg->arch, sizeof(pkg->arch), "%s", irec.arch);
    pkg->file_count = (int)irec.file_count;
    return 0;
}

int util_dvf_sync_host_rpm_db(void) {
    FILE *fp;
    char path[1024];
    int synced_count = 0;

    /* Respect Layer 0 rpm_host=none isolation policy */
    if (strcmp(g_dvf_layer0_cfg.rpm_host, "none") == 0) {
        printf("[util_dvf] rpm_host=none: isolated /srv/lib mode (skipping host RPM read-only import).\n");
        return 0;
    }

    /* Read-only query of host RPM DB -> commits ONLY into /srv/lib binary stores (NEVER mutates /var/lib/rpm) */
    fp = popen("rpm -qa --qf '%{NAME}|%{VERSION}|%{RELEASE}|%{ARCH}\\n' 2>/dev/null", "r");
    if (!fp) {
        fprintf(stderr, "[DVF-WARNING] 'rpm' command not available (standalone/chroot /srv/lib mode active).\n");
        return 0;
    }

    if (g_dvf_verbose_mode) {
        fprintf(stderr, "[DVF-DB] Read-only import from host RPM registry into %s...\n",
                g_dvf_repo_paths.installed_pkg_bin);
    }

    while (fgets(path, (int)sizeof(path), fp) != NULL) {
        char *name, *version, *release, *arch;
        DvfPkgInfo pkg;
        size_t len;

        path[strcspn(path, "\r\n")] = '\0';
        if (path[0] == '\0') continue;

        name = path;
        version = strchr(name, '|');
        if (!version) continue;
        *version++ = '\0';

        release = strchr(version, '|');
        if (!release) continue;
        *release++ = '\0';

        arch = strchr(release, '|');
        if (!arch) continue;
        *arch++ = '\0';

        memset(&pkg, 0, sizeof(DvfPkgInfo));

        len = strlen(name);
        if (len >= sizeof(pkg.name)) len = sizeof(pkg.name) - 1U;
        memcpy(pkg.name, name, len);
        pkg.name[len] = '\0';

        len = strlen(version);
        if (len >= sizeof(pkg.version)) len = sizeof(pkg.version) - 1U;
        memcpy(pkg.version, version, len);
        pkg.version[len] = '\0';

        len = strlen(release);
        if (len >= sizeof(pkg.release)) len = sizeof(pkg.release) - 1U;
        memcpy(pkg.release, release, len);
        pkg.release[len] = '\0';

        len = strlen(arch);
        if (len >= sizeof(pkg.arch)) len = sizeof(pkg.arch) - 1U;
        memcpy(pkg.arch, arch, len);
        pkg.arch[len] = '\0';

        if (pkg.name[0] != '\0') {
            if (util_dvf_save_pkg_info(&pkg) == 0) {
                synced_count++;
            }
        }
    }

    pclose(fp);

    printf("[util_dvf] Read-only host RPM sync complete: %d packages indexed into %s (/var/lib/rpm untouched).\n",
           synced_count, g_dvf_repo_paths.installed_pkg_bin);
    return 0;
}
