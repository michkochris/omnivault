/******************************************************************************
- Filename:    luaz_entry_standalone.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Stage-1 Standalone `luaz` Micro-Lua CLI Entrypoint.
               - Staged at _install/bin/luaz (ZERO libdl, ZERO -pthread,
                 ZERO libstdc++, 100% static-linkable).
               - Bright cyan + bright white CLI branding (NO_COLOR / isatty).
               Pure ANSI C89, zero <ctype.h>, zero external libs.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "luaz_stack_interface.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int lz_use_color(FILE *out) {
    const char *nc = getenv("NO_COLOR");
    const char *term = getenv("TERM");
    if (nc != NULL && nc[0] != '\0') return 0;
    if (term != NULL && strcmp(term, "dumb") == 0) return 0;
    return isatty(fileno(out)) ? 1 : 0;
}

static void lz_print_banner(FILE *out) {
    if (lz_use_color(out)) {
        const char *c_cyan  = "\033[1;36m";
        const char *c_white = "\033[1;97m";
        const char *c_gray  = "\033[90m";
        const char *c_slate = "\033[38;5;244m";
        const char *c_reset = "\033[0m";

        fprintf(out, "%s   /\\   %s _      _   _    _     %s____  %s  luaz v1.0%s - Multi-Threaded Micro-Lua + C89 FFI%s\n",
                c_cyan, c_white, c_cyan, c_cyan, c_white, c_reset);
        fprintf(out, "%s  / /_  %s| |    | | | |  / \\    %s|_  /  %s  Clean-Room GPLv3 | ANSI C89 | Layer 0 arch-utils%s\n",
                c_cyan, c_white, c_cyan, c_slate, c_reset);
        fprintf(out, "%s /_  /  %s| |    | | | | / _ \\   %s / /   %s  libluaz: 198K (.a) | luaz: 304K (libdl=0, musl)%s\n",
                c_white, c_white, c_cyan, c_cyan, c_reset);
        fprintf(out, "%s  / /   %s| |___ | |_| |/ ___ \\  %s/ /__  %s  Zero setjmp/longjmp | Zero libffi | 100/100 TSan%s\n",
                c_cyan, c_white, c_cyan, c_slate, c_reset);
        fprintf(out, "%s  \\/    %s|_____| \\___//_/   \\_\\ %s/____| %s  ABI Lock: LZGL (0x4C5A474C) | C++20 static_assert%s\n",
                c_cyan, c_white, c_cyan, c_gray, c_reset);
    } else {
        fprintf(out, "   /\\    _      _   _    _     ____    luaz v1.0 - Multi-Threaded Micro-Lua + C89 FFI\n");
        fprintf(out, "  / /_  | |    | | | |  / \\    |_  /    Clean-Room GPLv3 | ANSI C89 | Layer 0 arch-utils\n");
        fprintf(out, " /_  /  | |    | | | | / _ \\    / /     libluaz: 198K (.a) | luaz: 304K (libdl=0, musl)\n");
        fprintf(out, "  / /   | |___ | |_| |/ ___ \\  / /__    Zero setjmp/longjmp | Zero libffi | 100/100 TSan\n");
        fprintf(out, "  \\/    |_____| \\___//_/   \\_\\ /____|   ABI Lock: LZGL (0x4C5A474C) | C++20 static_assert\n");
    }
}

static void lz_print_help(FILE *out) {
    lz_print_banner(out);
    if (lz_use_color(out)) {
        const char *c_cyan  = "\033[1;36m";
        const char *c_white = "\033[1;97m";
        const char *c_slate = "\033[38;5;244m";
        const char *c_reset = "\033[0m";

        fprintf(out, "%s--------------------------------------------------------------------------------%s\n", c_slate, c_reset);
        fprintf(out, "%sUSAGE:%s\n", c_cyan, c_reset);
        fprintf(out, "  %sluaz%s         [options] [script.lua [args...]]  %s# Stage-1/1.5 static (libdl=0)%s\n",
                c_white, c_reset, c_cyan, c_reset);
        fprintf(out, "  %sluaz-dynamic%s [options] [script.lua [args...]]  %s# Stage-2 RTLD_LOCAL + ffi.C.*%s\n\n",
                c_white, c_reset, c_cyan, c_reset);
        fprintf(out, "%sOPTIONS:%s\n", c_cyan, c_reset);
        fprintf(out, "  %s-e <code>%s        Execute inline Lua chunk directly\n", c_white, c_reset);
        fprintf(out, "  %s-v, --version%s    Print version, Layer 0 ABI, and linkage profile\n", c_white, c_reset);
        fprintf(out, "  %s-h, --help%s       Display this usage banner (NO_COLOR / isatty aware)\n\n", c_white, c_reset);
        fprintf(out, "%sBUILT-IN FFI & GLUE:%s\n", c_cyan, c_reset);
        fprintf(out, "  %sffi.cdef(decl)%s   Parse C89 struct/union/enum LP64 layouts at runtime\n", c_white, c_reset);
        fprintf(out, "  %sffi.new/get/set%s  Bounds-checked memcpy binary pack/unpack (zero libffi)\n", c_white, c_reset);
        fprintf(out, "  %sffi.load/call%s    Stage-2 (luaz-dynamic): RTLD_NOW|RTLD_LOCAL + 0-6 arg ffi.C\n", c_white, c_reset);
        fprintf(out, "%s--------------------------------------------------------------------------------%s\n", c_slate, c_reset);
        fprintf(out, "%sZero external deps  |  ccc_glue C89/C++20 noexcept ready  |  Zero libstdc++%s\n", c_cyan, c_reset);
    } else {
        fprintf(out, "--------------------------------------------------------------------------------\n");
        fprintf(out, "USAGE:\n");
        fprintf(out, "  luaz         [options] [script.lua [args...]]  # Stage-1/1.5 static (libdl=0)\n");
        fprintf(out, "  luaz-dynamic [options] [script.lua [args...]]  # Stage-2 RTLD_LOCAL + ffi.C.*\n\n");
        fprintf(out, "OPTIONS:\n");
        fprintf(out, "  -e <code>        Execute inline Lua chunk directly\n");
        fprintf(out, "  -v, --version    Print version, Layer 0 ABI, and linkage profile\n");
        fprintf(out, "  -h, --help       Display this usage banner (NO_COLOR / isatty aware)\n\n");
        fprintf(out, "BUILT-IN FFI & GLUE:\n");
        fprintf(out, "  ffi.cdef(decl)   Parse C89 struct/union/enum LP64 layouts at runtime\n");
        fprintf(out, "  ffi.new/get/set  Bounds-checked memcpy binary pack/unpack (zero libffi)\n");
        fprintf(out, "  ffi.load/call    Stage-2 (luaz-dynamic): RTLD_NOW|RTLD_LOCAL + 0-6 arg ffi.C\n");
        fprintf(out, "--------------------------------------------------------------------------------\n");
        fprintf(out, "Zero external deps  |  ccc_glue C89/C++20 noexcept ready  |  Zero libstdc++\n");
    }
}

static char *lz_read_file_all(const char *path, size_t *out_len) {
    FILE *fp;
    long sz;
    char *buf;
    size_t nr;

    fp = fopen(path, "rb");
    if (!fp) return NULL;
    if (fseek(fp, 0L, SEEK_END) != 0) { fclose(fp); return NULL; }
    sz = ftell(fp);
    if (sz < 0L || sz > (16L * 1024L * 1024L)) { fclose(fp); return NULL; }
    rewind(fp);
    buf = (char *)malloc((size_t)sz + 1U);
    if (!buf) { fclose(fp); return NULL; }
    nr = (sz > 0L) ? fread(buf, 1U, (size_t)sz, fp) : 0U;
    fclose(fp);
    buf[nr] = '\0';
    *out_len = nr;
    return buf;
}

static const char *lz_cli_getenv(const char *name) {
    return name ? getenv(name) : NULL;
}

static void lz_cli_add_env_paths(luaz_state_t *L) {
    const char *envp = getenv("LUAZ_PATH");
    const char *p;
    if (!envp || envp[0] == '\0') return;
    p = envp;
    while (*p != '\0') {
        char seg[256];
        size_t n = 0U;
        while (*p != '\0' && *p != ':' && *p != ';') {
            if (n + 1U < sizeof(seg)) seg[n++] = *p;
            p++;
        }
        seg[n] = '\0';
        if (n > 0U) (void)luaz_state_add_search_path(L, seg);
        if (*p == ':' || *p == ';') p++;
    }
}

static int lz_run_source(
    const char *src,
    size_t len,
    const char *name,
    const char *const *inc_dirs,
    int n_inc,
    int no_env,
    int no_io
) {
    luaz_prog_t *prog = NULL;
    luaz_state_t *L;
    char err_buf[256];
    luaz_status_t st;
    int k;

    err_buf[0] = '\0';
    st = luaz_prog_compile(src, len, name, &prog, err_buf, sizeof(err_buf));
    if (st != LUAZ_OK) {
        fprintf(stderr, "luaz: syntax error (%s): %s\n", name, err_buf);
        return 1;
    }
    L = luaz_state_new(prog);
    if (!L) {
        luaz_prog_destroy(prog);
        fprintf(stderr, "luaz: failed to create VM state\n");
        return 1;
    }
    luaz_state_set_io_policy(L, no_io ? 0 : 1);
    if (!no_env) {
        luaz_state_set_env_provider(L, lz_cli_getenv);
        lz_cli_add_env_paths(L);
    }
    for (k = 0; k < n_inc; k++) {
        (void)luaz_state_add_search_path(L, inc_dirs[k]);
    }
    st = luaz_state_run(L);
    if (st != LUAZ_OK) {
        fprintf(stderr, "luaz: runtime error (code %ld): %s\n",
                (long)st, luaz_state_get_error(L));
        luaz_state_destroy(L);
        luaz_prog_destroy(prog);
        return 1;
    }
    luaz_state_destroy(L);
    luaz_prog_destroy(prog);
    return 0;
}

#ifndef LUAZ_STAGE_EXTERNAL_MAIN
int main(int argc, char **argv) {
    int i;
    const char *eval_code = NULL;
    const char *script_path = NULL;
    const char *inc_dirs[16];
    int n_inc = 0;
    int no_env = 0;
    int no_io = 0;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            lz_print_help(stdout);
            return 0;
        }
        if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--version") == 0) {
            lz_print_banner(stdout);
            return 0;
        }
        if (strcmp(argv[i], "--no-env") == 0) {
            no_env = 1;
        } else if (strcmp(argv[i], "--no-io") == 0) {
            no_io = 1;
        } else if (strcmp(argv[i], "-I") == 0 && i + 1 < argc) {
            if (n_inc < 16) inc_dirs[n_inc++] = argv[++i];
            else i++;
        } else if (strncmp(argv[i], "-I", 2) == 0 && argv[i][2] != '\0') {
            if (n_inc < 16) inc_dirs[n_inc++] = argv[i] + 2;
        } else if (strcmp(argv[i], "-e") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "luaz: -e requires code argument\n");
                return 2;
            }
            eval_code = argv[++i];
        } else if (!script_path) {
            script_path = argv[i];
        }
    }

    if (eval_code) {
        return lz_run_source(eval_code, strlen(eval_code), "<cmdline>",
                             inc_dirs, n_inc, no_env, no_io);
    }
    if (script_path) {
        size_t len = 0U;
        char *buf = lz_read_file_all(script_path, &len);
        int rc;
        if (!buf) {
            fprintf(stderr, "luaz: cannot open '%s'\n", script_path);
            return 1;
        }
        rc = lz_run_source(buf, len, script_path, inc_dirs, n_inc, no_env, no_io);
        free(buf);
        return rc;
    }

    lz_print_help(stdout);
    return 0;
}
#endif
