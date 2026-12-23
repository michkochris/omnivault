/******************************************************************************
 * Filename:    util_dvf_auto.c
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Binary mmap autocompletion engine for util_dvf delegated directly
 *              to Layer 0 utility_ac_query() over autocomplete.bin.
 * LICENSE:     GPL v3
 ******************************************************************************/

#include "util_dvf_portable.h"
#include "util_dvf_auto.h"
#include "util_dvf_config.h"
#include "utility_tri_pkg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char g_dvf_auto_index_path[UTILITY_CFG_PATH_MAX];
static int g_dvf_auto_ready = 0;

int util_dvf_auto_init(const char *index_path) {
    const char *src = (index_path && index_path[0] != '\0')
                          ? index_path
                          : g_dvf_repo_paths.autocomplete_bin;
    size_t len;

    if (!src || src[0] == '\0') {
        return -1;
    }
    len = strlen(src);
    if (len >= sizeof(g_dvf_auto_index_path)) {
        return -1;
    }
    memcpy(g_dvf_auto_index_path, src, len + 1U);
    g_dvf_auto_ready = 1;
    return 0;
}

void util_dvf_auto_cleanup(void) {
    g_dvf_auto_index_path[0] = '\0';
    g_dvf_auto_ready = 0;
}

static int dvf_auto_print_cb(const char *name, void *ctx) {
    (void)ctx;
    printf("%s\n", name);
    return 0;
}

int util_dvf_auto_complete(const char *prefix) {
    const char *path = g_dvf_auto_ready ? g_dvf_auto_index_path : g_dvf_repo_paths.autocomplete_bin;
    size_t matches = 0;

    if (!path || path[0] == '\0') {
        return 0;
    }
    if (utility_ac_query(path, prefix ? prefix : "", 99U, dvf_auto_print_cb, NULL, &matches) != UTILITY_SUCCESS) {
        return 0;
    }
    return (int)matches;
}
