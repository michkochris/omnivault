/******************************************************************************
- Filename:    luaz_entry_dynamic.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Stage-2 Dynamic `luaz-dynamic` CLI Driver (clean-room micro-Lua
               with POSIX `dl.load_so`, `ffi.load`, `ffi.call`, and exported
               `LUAZ_API` symbols via `-Wl,--export-dynamic`).
               ZERO libstdc++, ZERO libffi.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "luaz_stack_interface.h"
#include "luaz_dynaloader_posix.h"

static int lz_dyn_use_color(FILE *out) {
    const char *nc = getenv("NO_COLOR");
    const char *term = getenv("TERM");
    if (nc != NULL && nc[0] != '\0') return 0;
    if (term != NULL && strcmp(term, "dumb") == 0) return 0;
    return isatty(fileno(out)) ? 1 : 0;
}

static void lz_dyn_print_banner(FILE *out) {
    if (lz_dyn_use_color(out)) {
        const char *c_cyan  = "\033[1;36m";
        const char *c_white = "\033[1;97m";
        const char *c_gray  = "\033[90m";
        const char *c_slate = "\033[38;5;244m";
        const char *c_reset = "\033[0m";

        fprintf(out, "%s   /\\   %s _      _   _    _     %s____  %s  luaz-dynamic v1.0%s - Stage-2 Dynamic Micro-Lua + ffi.C%s\n",
                c_cyan, c_white, c_cyan, c_cyan, c_white, c_reset);
        fprintf(out, "%s  / /_  %s| |    | | | |  / \\    %s|_  /  %s  Clean-Room GPLv3 | ANSI C89 | Layer 0 arch-utils%s\n",
                c_cyan, c_white, c_cyan, c_slate, c_reset);
        fprintf(out, "%s /_  /  %s| |    | | | | / _ \\   %s / /   %s  Stage-2 RTLD_NOW|RTLD_LOCAL | Pure-C89 ffi.C.*%s\n",
                c_white, c_white, c_cyan, c_cyan, c_reset);
        fprintf(out, "%s  / /   %s| |___ | |_| |/ ___ \\  %s/ /__  %s  Zero setjmp/longjmp | Zero libffi | 100/100 TSan%s\n",
                c_cyan, c_white, c_cyan, c_slate, c_reset);
        fprintf(out, "%s  \\/    %s|_____| \\___//_/   \\_\\ %s/____| %s  ABI Lock: LZGL (0x4C5A474C) | C++20 static_assert%s\n",
                c_cyan, c_white, c_cyan, c_gray, c_reset);
    } else {
        fprintf(out, "   /\\    _      _   _    _     ____    luaz-dynamic v1.0 - Stage-2 Dynamic Micro-Lua + ffi.C\n");
        fprintf(out, "  / /_  | |    | | | |  / \\    |_  /    Clean-Room GPLv3 | ANSI C89 | Layer 0 arch-utils\n");
        fprintf(out, " /_  /  | |    | | | | / _ \\    / /     Stage-2 RTLD_NOW|RTLD_LOCAL | Pure-C89 ffi.C.*\n");
        fprintf(out, "  / /   | |___ | |_| |/ ___ \\  / /__    Zero setjmp/longjmp | Zero libffi | 100/100 TSan\n");
        fprintf(out, "  \\/    |_____| \\___//_/   \\_\\ /____|   ABI Lock: LZGL (0x4C5A474C) | C++20 static_assert\n");
    }
}

static void lz_dyn_print_help(FILE *out) {
    lz_dyn_print_banner(out);
    if (lz_dyn_use_color(out)) {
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

static char *lz_dyn_read_file(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    long sz;
    char *buf;
    size_t n;
    if (!fp) return NULL;
    if (fseek(fp, 0L, SEEK_END) != 0) { fclose(fp); return NULL; }
    sz = ftell(fp);
    if (sz < 0L || fseek(fp, 0L, SEEK_SET) != 0) { fclose(fp); return NULL; }
    buf = (char *)malloc((size_t)sz + 1U);
    if (!buf) { fclose(fp); return NULL; }
    n = (sz > 0L) ? fread(buf, 1U, (size_t)sz, fp) : 0U;
    buf[n] = '\0';
    fclose(fp);
    if (out_len) *out_len = n;
    return buf;
}

static const char *lz_dyn_cli_getenv(const char *name) {
    return name ? getenv(name) : NULL;
}

int main(int argc, char **argv) {
    const char *eval_str = NULL;
    const char *file_path = NULL;
    const char *inc_dirs[16];
    int n_inc = 0;
    int no_env = 0;
    int no_io = 0;
    char *file_buf = NULL;
    const char *src = NULL;
    size_t src_len = 0U;
    const char *chunk = "stdin";
    luaz_prog_t *prog = NULL;
    luaz_state_t *L = NULL;
    char err_buf[512];
    luaz_status_t st;
    int i;

    if (argc < 2) {
        lz_dyn_print_help(stdout);
        return 1;
    }

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            lz_dyn_print_help(stdout);
            return 0;
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--version") == 0) {
            lz_dyn_print_banner(stdout);
            return 0;
        } else if (strcmp(argv[i], "--no-env") == 0) {
            no_env = 1;
        } else if (strcmp(argv[i], "--no-io") == 0) {
            no_io = 1;
        } else if (strcmp(argv[i], "-I") == 0 && i + 1 < argc) {
            if (n_inc < 16) inc_dirs[n_inc++] = argv[++i];
            else i++;
        } else if (strncmp(argv[i], "-I", 2) == 0 && argv[i][2] != '\0') {
            if (n_inc < 16) inc_dirs[n_inc++] = argv[i] + 2;
        } else if (strcmp(argv[i], "-e") == 0 && i + 1 < argc) {
            eval_str = argv[++i];
        } else {
            file_path = argv[i];
        }
    }

    if (eval_str) {
        src = eval_str;
        src_len = strlen(eval_str);
        chunk = "-e";
    } else if (file_path) {
        file_buf = lz_dyn_read_file(file_path, &src_len);
        if (!file_buf) {
            fprintf(stderr, "luaz-dynamic: cannot open '%s'\n", file_path);
            return 1;
        }
        src = file_buf;
        chunk = file_path;
    } else {
        lz_dyn_print_help(stderr);
        return 1;
    }

    err_buf[0] = '\0';
    st = luaz_prog_compile(src, src_len, chunk, &prog, err_buf, sizeof(err_buf));
    free(file_buf);
    if (st != LUAZ_OK || !prog) {
        fprintf(stderr, "luaz-dynamic: compile error: %s\n", err_buf[0] ? err_buf : "syntax error");
        return 1;
    }

    L = luaz_state_new(prog);
    if (!L) {
        luaz_prog_destroy(prog);
        return 1;
    }
    luaz_state_set_io_policy(L, no_io ? 0 : 1);
    if (!no_env) {
        const char *envp = getenv("LUAZ_PATH");
        luaz_state_set_env_provider(L, lz_dyn_cli_getenv);
        if (envp && envp[0] != '\0') {
            const char *p = envp;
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
    }
    for (i = 0; i < n_inc; i++) {
        (void)luaz_state_add_search_path(L, inc_dirs[i]);
    }

    st = luaz_register_dynamic_libs(L);
    if (st != LUAZ_OK) {
        fprintf(stderr, "luaz-dynamic: init error: %s\n", luaz_state_get_error(L));
        luaz_state_destroy(L);
        luaz_prog_destroy(prog);
        return 1;
    }

    st = luaz_state_run(L);
    if (st != LUAZ_OK) {
        fprintf(stderr, "luaz-dynamic: runtime error: %s\n", luaz_state_get_error(L));
        luaz_state_destroy(L);
        luaz_prog_destroy(prog);
        return 1;
    }

    luaz_state_destroy(L);
    luaz_prog_destroy(prog);
    return 0;
}
