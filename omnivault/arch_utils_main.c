/******************************************************************************
- Filename:    arch_utils_main.c
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Standalone multi-call arch-utils CLI entrypoint sharing the exact clean-room C89 matter core
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utility_nullmatter.h"

static const char *base_name(const char *path) {
    const char *slash;
    if (!path) {
        return "";
    }
    slash = strrchr(path, '/');
    return slash ? (slash + 1) : path;
}

int main(int argc, char **argv) {
    utility_nullmatter_ctx_t ctx;
    const char *prog;
    int arg_idx = 1;

    memset(&ctx, 0, sizeof(ctx));

    /* Support busybox-style symlink multi-call invocation (e.g. argv[0] == "mkdir") */
    prog = base_name((argc > 0 && argv[0]) ? argv[0] : "arch-utils");
    if (strcmp(prog, "arch-utils") != 0 && utility_nullmatter_is_applet(prog)) {
        return utility_nullmatter_dispatch(&ctx, prog, argc, argv);
    }

    /* Optional global --sysroot=<path> flag before utility name */
    while (arg_idx < argc && strncmp(argv[arg_idx], "--sysroot=", 10) == 0) {
        ctx.sysroot = argv[arg_idx] + 10;
        arg_idx++;
    }

    if (arg_idx >= argc ||
        strcmp(argv[arg_idx], "-h") == 0 ||
        strcmp(argv[arg_idx], "--help") == 0 ||
        strcmp(argv[arg_idx], "--list") == 0) {
        printf("arch-utils: GPLv3 Clean-room implementations of utilities:\n");
        printf("  ar tx | tar -xtzJvfC | gzip -dc | xz -dc | zstd -dc | mkdir -pm | rm -rRf | cp -arRpf | ln -sfn | chmod | chown -hH | touch -ctr | md5sum -c | sha256sum -c | readlink -fn\n\n");
        printf("Usage: arch-utils [--sysroot=<dir>] <utility> [ARGS...]\n\n");
        printf("Registered utilities & applets:\n");
        utility_nullmatter_print_applets();
        return 0;
    }

    return utility_nullmatter_dispatch(&ctx, argv[arg_idx], argc - arg_idx, argv + arg_idx);
}
