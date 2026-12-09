/*******************************************************************************
 * Omnibox / Upper Echelon (/INIT)
 * Prime-Hash Multi-Call Binary Dispatcher & Dual-Mode Entry Point
 *
 * - Filename:    omni_core.c
 * - Layer Tier:  Tier 0 (Metal Dispatcher - Pure C89)
 * - Language:    ANSI C89
 * - Description: Implements argv[0] routing, PID 1 detection, and libomnibox.so hooks.
 *
 * Copyright (C) 2025-2026 Omnibox Development Team.
 * Licensed under the GNU General Public License v3.0 (GPLv3).
 ******************************************************************************/

#include "omnivault.h"
#include "omni_bridge.h"
#include "omni_nullmatter.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

typedef int (*omni_main_fn)(int argc, char **argv);

typedef struct {
    const char *name;
    omni_main_fn func;
} applet_entry_t;

/* Extract base command name from argv[0] path */
static const char* get_basename(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static int dispatch_nullmatter(int argc, char **argv) {
    const char *prog = get_basename(argv[0]);
    return omni_nullmatter_dispatch(NULL, prog, argc, argv);
}

/* Static Statically-Initialized Dispatch Table */
static const applet_entry_t k_applets[] = {
    /* Tier 1: Boot, Process & Sysadmin Primitives */
    { "init",       omni_solaris_main },
    { "/INIT",      omni_solaris_main },
    { "linuxrc",    omni_solaris_main },
    { "mount",      omni_orbit_main },
    { "umount",     omni_orbit_main },
    { "insmod",     omni_vanguard_main },
    { "rmmod",      omni_vanguard_main },
    { "modprobe",   omni_vanguard_main },
    { "kill",       omni_vector_main },
    { "nice",       omni_vector_main },

    /* Coreutils / Filesystem */
    { "cat",        omni_matrix_main },
    { "cp",         omni_matrix_main },
    { "mv",         omni_matrix_main },
    { "rm",         omni_matrix_main },
    { "mkdir",      omni_matrix_main },
    { "touch",      omni_matrix_main },
    { "ls",         omni_matrix_main },
    { "dd",         omni_matrix_main },
    { "sanitize",   omni_matrix_main },
    { "ln",         dispatch_nullmatter },
    { "chmod",      dispatch_nullmatter },
    { "chown",      dispatch_nullmatter },
    { "readlink",   dispatch_nullmatter },
    { "md5sum",     dispatch_nullmatter },
    { "sha256sum",  dispatch_nullmatter },

    /* Archives & Compression */
    { "tar",        dispatch_nullmatter },
    { "ar",         dispatch_nullmatter },
    { "gzip",       dispatch_nullmatter },
    { "gunzip",     dispatch_nullmatter },
    { "zcat",       dispatch_nullmatter },
    { "xz",         dispatch_nullmatter },
    { "unxz",       dispatch_nullmatter },
    { "xzcat",      dispatch_nullmatter },
    { "zstd",       dispatch_nullmatter },
    { "unzstd",     dispatch_nullmatter },
    { "zstdcat",    dispatch_nullmatter },

    /* Tier 2: Heavy Lifters */
    { "sh",         omni_nebula_main },
    { "omniash",    omni_nebula_main },
    { "grep",       omni_quasar_main },
    { "egrep",      omni_quasar_main },
    { "fgrep",      omni_quasar_main },
    { "sed",        omni_quasar_main },
    { "vi",         omni_horizon_main },
    { "less",       omni_horizon_main },
    { "more",       omni_horizon_main },
    { "ping",       omni_ion_main },
    { "wget",       omni_ion_main },
    { "httpd",      omni_ion_main },
    { "service",    omni_titan_main },
    { "tui",        omni_tui_main },
    { "tictactoe",  omni_tui_main },
    { NULL,         NULL }
};

static void print_help(void) {
    printf("%s\n", omni_get_version());
    printf("Usage: omnivault [applet [arguments]...]\n");
    printf("   or: omnivault --help | --version\n");
    printf("   or: <applet_name> [arguments]...\n\n");
    printf("Currently defined applets:\n");
    printf("  ar, cat, chmod, chown, cp, dd, egrep, fgrep, grep, gunzip, gzip,\n");
    printf("  httpd, init, insmod, kill, less, linuxrc, ln, ls, md5sum, mkdir,\n");
    printf("  modprobe, mount, more, mv, nice, omniash, ping, readlink, rm,\n");
    printf("  rmmod, sanitize, sed, service, sh, sha256sum, tar, tictactoe,\n");
    printf("  touch, tui, umount, unxz, unzstd, vi, wget, xz, xzcat, zcat, zstd,\n");
    printf("  zstdcat\n\n");
}

OMNI_API int omni_library_init(void) {
    return 0;
}

OMNI_API const char* omni_get_version(void) {
    return "Omnivault 1.0.0-NOS (Upper Echelon /INIT)";
}

OMNI_API int omni_dispatch_call(const char *applet_name, int argc, char **argv) {
    int i;

    if (!applet_name || applet_name[0] == '\0') {
        print_help();
        return 0;
    }

    /* Handling 'omnivault' binary self-invocation */
    if (strcmp(applet_name, "omnivault") == 0 || strcmp(applet_name, "omni") == 0) {
        if (argc <= 1) {
            print_help();
            return 0;
        }
        if (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "help") == 0 || strcmp(argv[1], "--list") == 0) {
            print_help();
            return 0;
        }
        if (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0 || strcmp(argv[1], "version") == 0) {
            printf("%s\n", omni_get_version());
            return 0;
        }
        return omni_dispatch_call(argv[1], argc - 1, argv + 1);
    }

    /* Global help / version check for any applet or direct call */
    if (strcmp(applet_name, "--help") == 0 || strcmp(applet_name, "-h") == 0 || strcmp(applet_name, "help") == 0) {
        print_help();
        return 0;
    }
    if (strcmp(applet_name, "--version") == 0 || strcmp(applet_name, "-v") == 0 || strcmp(applet_name, "version") == 0) {
        printf("%s\n", omni_get_version());
        return 0;
    }

    /* Dispatch via static applet table */
    for (i = 0; k_applets[i].name != NULL; i++) {
        if (strcmp(k_applets[i].name, applet_name) == 0) {
            return k_applets[i].func(argc, argv);
        }
    }

    /* Dynamic fallback check against clean-room nullmatter registry */
    if (omni_nullmatter_is_applet(applet_name)) {
        return omni_nullmatter_dispatch(NULL, applet_name, argc, argv);
    }

    return -1;
}

int main(int argc, char **argv) {
    const char *progname;
    int rc;

    if (argc < 1) {
        return 1;
    }

    progname = get_basename(argv[0]);

    /* PID 1 Check: If invoked as PID 1, override to init */
    if (getpid() == 1 || strcmp(progname, "INIT") == 0 || strcmp(progname, "init") == 0) {
        return omni_solaris_main(argc, argv);
    }

    /* Multi-call binary dispatch */
    rc = omni_dispatch_call(progname, argc, argv);
    if (rc == -1) {
        fprintf(stderr, "omnivault: applet not found: '%s'\n", progname);
        fprintf(stderr, "Try 'omnivault --help' or check available applets.\n");
        return 127;
    }
    return rc;
}
