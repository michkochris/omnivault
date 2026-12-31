/*******************************************************************************
 * Omnivault / Upper Echelon (/INIT)
 * Prime-Hash Multi-Call Binary Dispatcher & Dual-Mode Entry Point
 *
 * - Filename:    omnivault_core.c
 * - Layer Tier:  Tier 0 (Metal Dispatcher - Pure C89)
 * - Language:    ANSI C89
 * - Description: Implements argv[0] routing, PID 1 detection, .rodata registry,
 *                and interleaved command chain dispatcher.
 *
 * Author / Maintainer: Christopher Michael Michko <michkochris@gmail.com> & Gemini AI Architect
 * License: GNU General Public License v3.0 (GPLv3)
 * 🛡️ GPLv3 is the platinum shield of open source software and freedom—turning code
 * into a permanent public asset that protects builders and users from patent warfare
 * and locked-down hardware.
 ******************************************************************************/

#include "omnivault.h"
#include "omnivault_cli.h"
#include "omnivault_bridge.h"
#include "omnivault_m4.h"
#include "perlz_api_abi.h"
#include "utility_nullmatter.h"

extern int arch_utils_main(int argc, char **argv);
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

static const char* get_basename(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static int dispatch_nullmatter(int argc, char **argv) {
    const char *prog = get_basename(argv[0]);
    return utility_nullmatter_dispatch(NULL, prog, argc, argv);
}

static int dispatch_doctor(int argc, char **argv) {
    return utility_psychic_cmd_doctor(UTILITY_PSYCHIC_DISTRO_AUTO, NULL, 0,
                                      (argc > 1) ? (argc - 1) : 0,
                                      (argc > 1) ? (argv + 1) : NULL);
}

static int dispatch_echelond(int argc, char **argv) {
    int recover = 0;
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--recover") == 0) {
            recover = 1;
        }
    }
    return omni_titan_daemon(-1, recover);
}

/* =========================================================================
 * Compiled-in Applet Option Specifications
 * ========================================================================= */

static const omni_opt_t ar_opts[] = {
    { "d", OMNI_ARG_NONE },
    { "p", OMNI_ARG_NONE },
    { "q", OMNI_ARG_NONE },
    { "r", OMNI_ARG_NONE },
    { "t", OMNI_ARG_NONE },
    { "x", OMNI_ARG_NONE },
    { "-d", OMNI_ARG_NONE },
    { "-p", OMNI_ARG_NONE },
    { "-q", OMNI_ARG_NONE },
    { "-r", OMNI_ARG_NONE },
    { "-t", OMNI_ARG_NONE },
    { "-x", OMNI_ARG_NONE }
};

static const omni_opt_t cat_opts[] = {
    { "-A", OMNI_ARG_NONE },
    { "-n", OMNI_ARG_NONE },
    { "-u", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE }
};

static const omni_opt_t chmod_opts[] = {
    { "-R", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE }
};

static const omni_opt_t chown_opts[] = {
    { "-R", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE }
};

static const omni_opt_t cp_opts[] = {
    { "-a", OMNI_ARG_NONE },
    { "-f", OMNI_ARG_NONE },
    { "-i", OMNI_ARG_NONE },
    { "-p", OMNI_ARG_NONE },
    { "-r", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE }
};

static const omni_opt_t grep_opts[] = {
    { "-E", OMNI_ARG_NONE },
    { "-F", OMNI_ARG_NONE },
    { "-c", OMNI_ARG_NONE },
    { "-i", OMNI_ARG_NONE },
    { "-l", OMNI_ARG_NONE },
    { "-n", OMNI_ARG_NONE },
    { "-q", OMNI_ARG_NONE },
    { "-r", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE }
};

static const omni_opt_t gzip_opts[] = {
    { "-1", OMNI_ARG_NONE },
    { "-9", OMNI_ARG_NONE },
    { "-c", OMNI_ARG_NONE },
    { "-d", OMNI_ARG_NONE },
    { "-f", OMNI_ARG_NONE },
    { "-k", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE }
};

static const omni_opt_t halt_opts[] = {
    { "-f", OMNI_ARG_NONE },
    { "-n", OMNI_ARG_NONE },
    { "-w", OMNI_ARG_NONE }
};

static const omni_opt_t kill_opts[] = {
    { "-15", OMNI_ARG_NONE },
    { "-9", OMNI_ARG_NONE },
    { "-l", OMNI_ARG_NONE },
    { "-s", OMNI_ARG_NONE }
};

static const omni_opt_t ls_opts[] = {
    { "-1", OMNI_ARG_NONE },
    { "-A", OMNI_ARG_NONE },
    { "-F", OMNI_ARG_NONE },
    { "-L", OMNI_ARG_NONE },
    { "-R", OMNI_ARG_NONE },
    { "-a", OMNI_ARG_NONE },
    { "-h", OMNI_ARG_NONE },
    { "-l", OMNI_ARG_NONE },
    { "-r", OMNI_ARG_NONE },
    { "-t", OMNI_ARG_NONE }
};

static const omni_opt_t mkdir_opts[] = {
    { "-m", OMNI_ARG_NONE },
    { "-p", OMNI_ARG_NONE }
};

static const omni_opt_t mount_opts[] = {
    { "--bind", OMNI_ARG_NONE },
    { "--rbind", OMNI_ARG_NONE },
    { "-a", OMNI_ARG_NONE },
    { "-o", OMNI_ARG_NONE },
    { "-r", OMNI_ARG_NONE },
    { "-t", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE },
    { "-w", OMNI_ARG_NONE }
};

static const omni_opt_t mv_opts[] = {
    { "-f", OMNI_ARG_NONE },
    { "-i", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE }
};

static const omni_opt_t reboot_opts[] = {
    { "-f", OMNI_ARG_NONE },
    { "-n", OMNI_ARG_NONE }
};

static const omni_opt_t rm_opts[] = {
    { "-f", OMNI_ARG_NONE },
    { "-i", OMNI_ARG_NONE },
    { "-r", OMNI_ARG_NONE },
    { "-rf", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE }
};

static const omni_opt_t sed_opts[] = {
    { "-E", OMNI_ARG_NONE },
    { "-e", OMNI_ARG_NONE },
    { "-f", OMNI_ARG_PATH },
    { "-i", OMNI_ARG_NONE },
    { "-n", OMNI_ARG_NONE },
    { "-r", OMNI_ARG_NONE }
};

static const omni_opt_t wget_opts[] = {
    { "--http2", OMNI_ARG_NONE },
    { "--spider", OMNI_ARG_NONE },
    { "-O", OMNI_ARG_PATH },
    { "-P", OMNI_ARG_DIR  },
    { "-S", OMNI_ARG_NONE },
    { "-c", OMNI_ARG_NONE },
    { "-q", OMNI_ARG_NONE }
};

static const omni_opt_t ping_opts[] = {
    { "-W", OMNI_ARG_NONE },
    { "-c", OMNI_ARG_NONE },
    { "-i", OMNI_ARG_NONE },
    { "-p", OMNI_ARG_NONE },
    { "-q", OMNI_ARG_NONE },
    { "-s", OMNI_ARG_NONE }
};

static const omni_opt_t httpd_opts[] = {
    { "--once", OMNI_ARG_NONE },
    { "-f", OMNI_ARG_NONE },
    { "-h", OMNI_ARG_DIR  },
    { "-p", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE }
};

static const omni_opt_t modprobe_opts[] = {
    { "-S", OMNI_ARG_NONE },
    { "-d", OMNI_ARG_DIR  },
    { "-f", OMNI_ARG_NONE },
    { "-n", OMNI_ARG_NONE },
    { "-q", OMNI_ARG_NONE },
    { "-r", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE }
};

static const omni_opt_t service_opts[] = {
    { "blame", OMNI_ARG_NONE },
    { "hud", OMNI_ARG_NONE },
    { "list", OMNI_ARG_NONE },
    { "pulse", OMNI_ARG_NONE },
    { "reload", OMNI_ARG_NONE },
    { "restart", OMNI_ARG_NONE },
    { "start", OMNI_ARG_NONE },
    { "status", OMNI_ARG_NONE },
    { "stop", OMNI_ARG_NONE },
    { "tree", OMNI_ARG_NONE }
};

static const omni_opt_t tar_opts[] = {
    { "c", OMNI_ARG_NONE },
    { "t", OMNI_ARG_NONE },
    { "x", OMNI_ARG_NONE },
    { "-C", OMNI_ARG_DIR  },
    { "-J", OMNI_ARG_NONE },
    { "-c", OMNI_ARG_NONE },
    { "-f", OMNI_ARG_PATH },
    { "-t", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE },
    { "-x", OMNI_ARG_NONE },
    { "-z", OMNI_ARG_NONE }
};

static const omni_opt_t touch_opts[] = {
    { "-a", OMNI_ARG_NONE },
    { "-c", OMNI_ARG_NONE },
    { "-m", OMNI_ARG_NONE },
    { "-t", OMNI_ARG_NONE }
};

static const omni_opt_t umount_opts[] = {
    { "-a", OMNI_ARG_NONE },
    { "-f", OMNI_ARG_NONE },
    { "-l", OMNI_ARG_NONE },
    { "-r", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE }
};

static const omni_opt_t xz_opts[] = {
    { "-0", OMNI_ARG_NONE },
    { "-1", OMNI_ARG_NONE },
    { "-9", OMNI_ARG_NONE },
    { "-c", OMNI_ARG_NONE },
    { "-d", OMNI_ARG_NONE },
    { "-f", OMNI_ARG_NONE },
    { "-k", OMNI_ARG_NONE },
    { "-q", OMNI_ARG_NONE },
    { "-t", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE },
    { "-z", OMNI_ARG_NONE },
    { "--compress", OMNI_ARG_NONE },
    { "--decompress", OMNI_ARG_NONE },
    { "--force", OMNI_ARG_NONE },
    { "--keep", OMNI_ARG_NONE },
    { "--list", OMNI_ARG_NONE },
    { "--test", OMNI_ARG_NONE },
    { "--verbose", OMNI_ARG_NONE }
};

static const omni_opt_t zstd_opts[] = {
    { "-c", OMNI_ARG_NONE },
    { "-d", OMNI_ARG_NONE },
    { "-f", OMNI_ARG_NONE },
    { "-k", OMNI_ARG_NONE },
    { "-q", OMNI_ARG_NONE },
    { "-v", OMNI_ARG_NONE },
    { "-z", OMNI_ARG_NONE }
};

static const omni_opt_t diff_opts[] = {
    { "--brief", OMNI_ARG_NONE },
    { "-L", OMNI_ARG_NONE },
    { "-U", OMNI_ARG_NONE },
    { "-q", OMNI_ARG_NONE },
    { "-u", OMNI_ARG_NONE }
};

static const omni_opt_t expr_opts[] = {
    { "--checked64", OMNI_ARG_NONE },
    { "--u64", OMNI_ARG_NONE },
    { "--wrap32", OMNI_ARG_NONE }
};

static const omni_opt_t patch_opts[] = {
    { "--allow-partial", OMNI_ARG_NONE },
    { "--dry-run", OMNI_ARG_NONE },
    { "-F", OMNI_ARG_NONE },
    { "-i", OMNI_ARG_PATH },
    { "-p", OMNI_ARG_NONE },
    { "-r", OMNI_ARG_PATH }
};

static const omni_opt_t m4_opts[] = {
    { "-D", OMNI_ARG_NONE },
    { "-I", OMNI_ARG_DIR  },
    { "-U", OMNI_ARG_NONE }
};

static const omni_opt_t perlz_opts[] = {
    { "--no-env", OMNI_ARG_NONE },
    { "--no-net", OMNI_ARG_NONE },
    { "-I", OMNI_ARG_DIR  },
    { "-e", OMNI_ARG_NONE },
    { "-n", OMNI_ARG_NONE },
    { "-p", OMNI_ARG_NONE }
};

static const omni_opt_t doctor_opts[] = {
    { "--allow-live-root", OMNI_ARG_NONE },
    { "--check-db", OMNI_ARG_NONE },
    { "--check-elf", OMNI_ARG_NONE },
    { "--distro", OMNI_ARG_NONE },
    { "--fix", OMNI_ARG_NONE },
    { "--merge-split", OMNI_ARG_NONE },
    { "--quiet", OMNI_ARG_NONE },
    { "--root", OMNI_ARG_DIR  },
    { "--strict", OMNI_ARG_NONE },
    { "--sysroot", OMNI_ARG_DIR  }
};

static const omni_opt_t arch_utils_opts[] = {
    { "--allow-live-root", OMNI_ARG_NONE },
    { "--config=", OMNI_ARG_PATH },
    { "--root=", OMNI_ARG_DIR  },
    { "--sysroot=", OMNI_ARG_DIR  },
    { "--target=", OMNI_ARG_NONE }
};

/* =========================================================================
 * .rodata Applet Registry (MUST remain strictly alphabetical)
 * ========================================================================= */

const omni_applet_t omni_applets[] = {
    { "ar",         dispatch_nullmatter, ar_opts,         12, OMNI_ARG_PATH },
    { "arch-utils", arch_utils_main,     arch_utils_opts, 5,  OMNI_ARG_NONE },
    { "cat",        omni_matrix_main,    cat_opts,        4,  OMNI_ARG_PATH },
    { "chmod",      dispatch_nullmatter, chmod_opts,    2,  OMNI_ARG_PATH },
    { "chown",      dispatch_nullmatter, chown_opts,    2,  OMNI_ARG_PATH },
    { "cp",         omni_matrix_main,    cp_opts,       6,  OMNI_ARG_PATH },
    { "dd",         omni_matrix_main,    NULL,          0,  OMNI_ARG_PATH },
    { "diff",       dispatch_nullmatter, diff_opts,     5,  OMNI_ARG_PATH },
    { "doctor",     dispatch_doctor,     doctor_opts,   10, OMNI_ARG_NONE },
    { "echctl",     omni_titan_main,     service_opts,  10, OMNI_ARG_SERVICE },
    { "echelond",   dispatch_echelond,   NULL,          0,  OMNI_ARG_NONE },
    { "egrep",      omni_quasar_main,    grep_opts,     9,  OMNI_ARG_PATH },
    { "expr",       dispatch_nullmatter, expr_opts,     3,  OMNI_ARG_NONE },
    { "fgrep",      omni_quasar_main,    grep_opts,     9,  OMNI_ARG_PATH },
    { "grep",       omni_quasar_main,    grep_opts,     9,  OMNI_ARG_PATH },
    { "gunzip",     dispatch_nullmatter, gzip_opts,     7,  OMNI_ARG_PATH },
    { "gzip",       dispatch_nullmatter, gzip_opts,     7,  OMNI_ARG_PATH },
    { "halt",       omni_solaris_main,   halt_opts,     3,  OMNI_ARG_NONE },
    { "httpd",      omni_ion_main,       httpd_opts,    5,  OMNI_ARG_NONE },
    { "init",       omni_solaris_main,   NULL,          0,  OMNI_ARG_NONE },
    { "insmod",     omni_vanguard_main,  NULL,          0,  OMNI_ARG_PATH },
    { "kill",       omni_vector_main,    kill_opts,     4,  OMNI_ARG_NONE },
    { "less",       omni_horizon_main,   NULL,          0,  OMNI_ARG_PATH },
    { "linuxrc",    omni_solaris_main,   NULL,          0,  OMNI_ARG_NONE },
    { "ln",         dispatch_nullmatter, NULL,          0,  OMNI_ARG_PATH },
    { "ls",         omni_matrix_main,    ls_opts,       10, OMNI_ARG_PATH },
    { "m4",         omni_m4_main,        m4_opts,       3,  OMNI_ARG_PATH },
    { "md5sum",     dispatch_nullmatter, NULL,          0,  OMNI_ARG_PATH },
    { "mkdir",      omni_matrix_main,    mkdir_opts,    2,  OMNI_ARG_DIR  },
    { "modprobe",   omni_vanguard_main,  modprobe_opts, 7,  OMNI_ARG_NONE },
    { "more",       omni_horizon_main,   NULL,          0,  OMNI_ARG_PATH },
    { "mount",      omni_orbit_main,     mount_opts,    8,  OMNI_ARG_PATH },
    { "mv",         omni_matrix_main,    mv_opts,       3,  OMNI_ARG_PATH },
    { "nice",       omni_vector_main,    NULL,          0,  OMNI_ARG_NONE },
    { "omniash",    omni_nebula_main,    NULL,          0,  OMNI_ARG_PATH },
    { "patch",      dispatch_nullmatter, patch_opts,    6,  OMNI_ARG_PATH },
    { "perlz",      perlz_main,          perlz_opts,    6,  OMNI_ARG_PATH },
    { "ping",       omni_ion_main,       ping_opts,     6,  OMNI_ARG_NONE },
    { "poweroff",   omni_solaris_main,   halt_opts,     3,  OMNI_ARG_NONE },
    { "readlink",   dispatch_nullmatter, NULL,          0,  OMNI_ARG_PATH },
    { "reboot",     omni_solaris_main,   reboot_opts,   2,  OMNI_ARG_NONE },
    { "rm",         omni_matrix_main,    rm_opts,       5,  OMNI_ARG_PATH },
    { "rmmod",      omni_vanguard_main,  NULL,          0,  OMNI_ARG_NONE },
    { "sanitize",   omni_matrix_main,    NULL,          0,  OMNI_ARG_PATH },
    { "sed",        omni_quasar_main,    sed_opts,      6,  OMNI_ARG_PATH },
    { "service",    omni_titan_main,     service_opts,  10, OMNI_ARG_SERVICE },
    { "sh",         omni_nebula_main,    NULL,          0,  OMNI_ARG_PATH },
    { "sha256sum",  dispatch_nullmatter, NULL,          0,  OMNI_ARG_PATH },
    { "tar",        dispatch_nullmatter, tar_opts,      11, OMNI_ARG_PATH },
    { "tictactoe",  omni_tui_main,       NULL,          0,  OMNI_ARG_NONE },
    { "touch",      omni_matrix_main,    touch_opts,    4,  OMNI_ARG_PATH },
    { "tui",        omni_tui_main,       NULL,          0,  OMNI_ARG_NONE },
    { "umount",     omni_orbit_main,     umount_opts,   5,  OMNI_ARG_PATH },
    { "unxz",       dispatch_nullmatter, xz_opts,       18, OMNI_ARG_PATH },
    { "unzstd",     dispatch_nullmatter, zstd_opts,     7,  OMNI_ARG_PATH },
    { "vi",         omni_horizon_main,   NULL,          0,  OMNI_ARG_PATH },
    { "wget",       omni_ion_main,       wget_opts,     7,  OMNI_ARG_NONE },
    { "xz",         dispatch_nullmatter, xz_opts,       18, OMNI_ARG_PATH },
    { "xzcat",      dispatch_nullmatter, xz_opts,       18, OMNI_ARG_PATH },
    { "zcat",       dispatch_nullmatter, gzip_opts,     7,  OMNI_ARG_PATH },
    { "zstd",       dispatch_nullmatter, zstd_opts,     7,  OMNI_ARG_PATH },
    { "zstdcat",    dispatch_nullmatter, zstd_opts,     7,  OMNI_ARG_PATH }
};

const size_t omni_applet_count = sizeof(omni_applets) / sizeof(omni_applets[0]);

/* =========================================================================
 * Per-Applet Metadata Table (.rodata, 1-to-1 with omni_applets[59])
 * Powers standalone & multi-call --version and --help cube banners.
 * ========================================================================= */

typedef struct {
    const char *name;
    const char *category;
    const char *engine;
    const char *summary;
    const char *usage;
    const char *details;
} omni_applet_info_t;

static const omni_applet_info_t omni_applet_info[] = {
    { "ar", "Codecs, Archives & Digests", "Layer 0 C89 (utility_nullmatter)",
      "Clean-room UNIX static archive extractor & inspector",
      "ar <t|x> <archive> [out_dir]",
      "  t                  List archive member names\n"
      "  x                  Extract archive members into directory\n"
      "  -t, -x             Dashed equivalents for list / extract" },
    { "arch-utils", "Layer 0 Rescue, Pkg & CCC Suite", "Layer 0 C89 (arch_utils_main)",
      "Built-in Layer 0 rescue engine: tri-distro pkg, psychic-doctor, ccc_* & perlz",
      "arch-utils [global-opts] <command> [args...]",
      "  deb-pkg | rpm-pkg | arch-pkg  Tri-distro package recovery\n"
      "  psychic-doctor                Audit/repair usr-merge, ld.so, ELF & DBs\n"
      "  ccc_c .. ccc_xs               10 CCC lexer/parser/XS frontends\n"
      "  perlz | m4                    Embedded multi-threaded perlz & POSIX m4" },
    { "cat", "Filesystem & File Utilities", "Tier 1 C89 (omni_matrix)",
      "Concatenate files and stream bytes to standard output",
      "cat [-A|-n|-u|-v] [file...]",
      "  -n                 Number all output lines\n"
      "  -v                 Show non-printing characters visibly\n"
      "  -A                 Equivalent to -v with end-of-line markers\n"
      "  -u                 Unbuffered pass-through (POSIX)" },
    { "chmod", "Filesystem & File Utilities", "Layer 0 C89 (utility_nullmatter)",
      "Change file permission bits via octal mode specification",
      "chmod [-R] [-v] <octal_mode> <path...>",
      "  <octal_mode>       Octal permissions (e.g. 0755, 0644)\n"
      "  -R                 Apply mode changes recursively\n"
      "  -v                 Print diagnostic for every file processed" },
    { "chown", "Filesystem & File Utilities", "Layer 0 C89 (utility_nullmatter)",
      "Change file owner UID and optional group GID",
      "chown [-h] [-R] [-v] <uid[:gid]> <path...>",
      "  -h                 Affect symlinks instead of dereferencing\n"
      "  -R                 Change ownership recursively\n"
      "  -v                 Report every ownership update" },
    { "cp", "Filesystem & File Utilities", "Tier 1 C89 (omni_matrix)",
      "Copy files and directory trees cleanly",
      "cp [-a|-f|-i|-p|-r|-v] <src...> <dst>",
      "  -a                 Archive mode (recursive + preserve metadata)\n"
      "  -r                 Copy directories recursively\n"
      "  -p                 Preserve mode and timestamps\n"
      "  -f, -i, -v         Force overwrite / prompt / verbose" },
    { "dd", "Filesystem & File Utilities", "Tier 1 C89 (omni_matrix)",
      "Block-level raw stream copy and conversion utility",
      "dd [if=FILE] [of=FILE] [bs=N] [count=N] [skip=N] [seek=N]",
      "  if=FILE / of=FILE  Input and output paths (default stdin/stdout)\n"
      "  bs=N / count=N     Block size in bytes and block count\n"
      "  skip=N / seek=N    Skip input blocks / seek output blocks" },
    { "diff", "Text Search, Diff & Expressions", "Layer 0 C89 (utility_cmd / Myers)",
      "Pure-memory Myers unified diff engine (single-source Layer 0)",
      "diff [-u|-U N] [-q|--brief] [-L LABEL] [--] <file1|-> <file2|->",
      "  -u, -U N           Unified diff with N lines of context (default 3)\n"
      "  -q, --brief        Report only if files differ (0=same, 1=diff)\n"
      "  -L LABEL           Override header label (up to two: old, new)" },
    { "doctor", "Root Diagnostics & Repair", "Layer 0 C89 (utility_psychic)",
      "Tri-distro root, usr-merge, dynamic linker & ELF integrity engine",
      "doctor [--root DIR] [--distro auto|deb|rpm|arch|musl] [options]",
      "  --root DIR         Scan/repair alternate root (default: live /)\n"
      "  --fix              Apply safe atomic repairs (read-only by default)\n"
      "  --merge-split      Merge split-brain usr-merge dirs (alt-root only)\n"
      "  --check-elf        Audit ELF32/64 PT_INTERP, DT_SONAME, DT_NEEDED\n"
      "  --check-db         Verify installed_pkg.bin presence & modes\n"
      "  --strict, --quiet  Treat warnings as errors / suppress progress" },
    { "echctl", "System & PID 1 Init (Echelon)", "Tier 2 C++20 (omni_titan)",
      "Echelon service supervisor control & live telemetry CLI",
      "echctl <list|status|start|stop|restart|reload|blame|tree|hud|pulse>",
      "  list / status <u1> Show unit states, PIDs, watchdog health\n"
      "  start|stop|restart Control supervised service lifecycle\n"
      "  reload <unit>      Reload service configuration atomically\n"
      "  blame / tree       Boot critical path / Kahn DAG dependency waves\n"
      "  hud / pulse [sec]  Zero-/proc TUI dashboard / timed soak check" },
    { "echelond", "System & PID 1 Init (Echelon)", "Tier 2 C++20 (omni_titan)",
      "Echelon Tier 2 zero-heap DAG service supervisor daemon",
      "echelond [--recover]",
      "  --recover          Re-attach live daemons from A/B CRC32 state.shm" },
    { "egrep", "Text Search, Diff & Expressions", "Tier 2 C++20 (omni_quasar / Pike VM)",
      "Extended regex (ERE) linear-time ReDoS-immune search",
      "egrep [-F|-c|-i|-l|-n|-o|-q|-r|-v|-w|-x] <pattern> [file...]",
      "  -i, -v, -w, -x     Ignore case / invert / whole word / whole line\n"
      "  -n, -c, -l, -o, -q Line numbers / count / files / only-match / quiet\n"
      "  -r                 Recurse into directories" },
    { "expr", "Text Search, Diff & Expressions", "Layer 0 C89 (utility_cmd / utility_expr)",
      "Pure-memory 64-bit integer expression evaluator",
      "expr [--checked64|--u64|--wrap32] [--] <tokens...>",
      "  --checked64        Signed 64-bit overflow-checked mode (default)\n"
      "  --u64              Unsigned 64-bit arithmetic mode\n"
      "  --wrap32           Wrapping 32-bit integer arithmetic mode\n"
      "  Exit codes: 0=non-zero result, 1=zero result, 2=syntax/overflow" },
    { "fgrep", "Text Search, Diff & Expressions", "Tier 2 C++20 (omni_quasar / Pike VM)",
      "Fixed-string literal search (zero regex metacharacter overhead)",
      "fgrep [-c|-i|-l|-n|-o|-q|-r|-v|-w|-x] <string> [file...]",
      "  -i, -v, -w, -x     Ignore case / invert / whole word / whole line\n"
      "  -n, -c, -l, -o, -q Line numbers / count / files / only-match / quiet\n"
      "  -r                 Recurse into directories" },
    { "grep", "Text Search, Diff & Expressions", "Tier 2 C++20 (omni_quasar / Pike VM)",
      "Linear-time Pike VM regex & fixed-string search engine",
      "grep [-E|-F|-c|-i|-l|-n|-o|-q|-r|-v|-w|-x] <pattern> [file...]",
      "  -E / -F            Extended regex (ERE) / Fixed literal string\n"
      "  -i, -v, -w, -x     Ignore case / invert / whole word / whole line\n"
      "  -n, -c, -l, -o, -q Line numbers / count / files / only-match / quiet\n"
      "  -r                 Recurse into directories (NUL-byte safe)" },
    { "gunzip", "Codecs, Archives & Digests", "Layer 0 C89 (utility_deflate)",
      "Clean-room GZIP/DEFLATE decompressor (zero libz)",
      "gunzip [-c|-f|-k|-v] [file...]",
      "  -c                 Write decompressed stream to stdout\n"
      "  -f, -k, -v         Force / keep input file / verbose" },
    { "gzip", "Codecs, Archives & Digests", "Layer 0 C89 (utility_deflate)",
      "Clean-room GZIP/DEFLATE compressor & decompressor (zero libz)",
      "gzip [-1..-9] [-c|-d|-f|-k|-v] [file...]",
      "  -d                 Decompress stream\n"
      "  -c                 Write output to stdout\n"
      "  -1..-9             Compression level (fast to best)\n"
      "  -f, -k, -v         Force / keep input / verbose" },
    { "halt", "System & PID 1 Init (Echelon)", "Tier 1 C89 (omni_solaris)",
      "Halt system cleanly via Echelon Solarus /INIT",
      "halt [-f|-n|-w]",
      "  -f                 Force immediate kernel halt without drain\n"
      "  -n                 Skip filesystem sync before halt\n"
      "  -w                 Write wtmp record only (dry halt)" },
    { "httpd", "Layer 0 Network Stack", "Tier 2 C++20 (omni_ion / HTTP FSM)",
      "Zero-dependency embedded HTTP/1.1 static file server",
      "httpd [-f] [-v] [--once] [-p PORT] [-h ROOT_DIR]",
      "  -p PORT            Listen TCP port (default: 8080)\n"
      "  -h ROOT_DIR        Document root directory to serve\n"
      "  -f, -v, --once     Foreground / verbose logging / single request" },
    { "init", "System & PID 1 Init (Echelon)", "Tier 1 C89 (omni_solaris)",
      "Echelon Tier 1 Solarus bare-metal PID 1 /INIT metal floor",
      "init",
      "  Runs zero-heap VFS mounts (/proc, /sys, /dev, /run, cgroup2),\n"
      "  reaps orphan zombies, and supervises Tier 2 Titan (echelond)." },
    { "insmod", "Process, Storage & Kernel Modules", "Tier 1 C89 (omni_vanguard)",
      "Insert a Linux kernel module (.ko) via finit_module/init_module",
      "insmod <module.ko> [param=value...]",
      "  <module.ko>        Path to uncompressed or supported kernel module\n"
      "  param=value        Optional module parameters passed to kernel" },
    { "kill", "Process, Storage & Kernel Modules", "Tier 1 C89 (omni_vector)",
      "Send POSIX signals to processes or list signal names",
      "kill [-s SIGNAL|-9|-15] <pid...> | kill -l",
      "  -s SIGNAL          Specify signal by name or number (default TERM)\n"
      "  -9 / -15           SIGKILL / SIGTERM shortcuts\n"
      "  -l                 List supported signal names and numbers" },
    { "less", "Interactive Viewers, Editor & Dashboards", "Tier 2 C++20 (omni_horizon)",
      "Interactive terminal file pager with bidirectional navigation",
      "less [file...]",
      "  Keys: j/k/arrows scroll, Space/b page, / search, g/G top/bottom, q quit" },
    { "linuxrc", "System & PID 1 Init (Echelon)", "Tier 1 C89 (omni_solaris)",
      "Initramfs early-userspace PID 1 entry alias for Solarus /INIT",
      "linuxrc",
      "  Identical zero-heap metal floor bootstrap as init (omni_solaris)." },
    { "ln", "Filesystem & File Utilities", "Layer 0 C89 (utility_nullmatter)",
      "Create hard links or symbolic links",
      "ln [-s] [-f] <target> <link_name>",
      "  -s                 Create symbolic link instead of hard link\n"
      "  -f                 Replace existing destination link atomically" },
    { "ls", "Filesystem & File Utilities", "Tier 1 C89 (omni_matrix)",
      "List directory entries with permissions, sizes, and sorting",
      "ls [-1|-A|-F|-L|-R|-a|-h|-l|-r|-t] [path...]",
      "  -l, -h, -1         Long format / human sizes / single column\n"
      "  -a, -A, -F         All dotfiles / almost-all / classify indicators\n"
      "  -R, -L, -r, -t     Recursive / follow links / reverse / sort by mtime" },
    { "m4", "Text Search, Diff & Expressions", "Layer 1 C89 (omni_m4 / Layer 0)",
      "Clean-room POSIX m4 macro processor built on Layer 0 arch-utils",
      "m4 [-D name[=val]] [-U name] [-I dir] [file...]",
      "  -D name[=val]      Pre-define macro name to value before processing\n"
      "  -U name            Undefine macro name before processing\n"
      "  -I dir             Append directory to include/sinclude search path" },
    { "md5sum", "Codecs, Archives & Digests", "Layer 0 C89 (utility_digestion)",
      "Compute or verify clean-room MD5 message digests",
      "md5sum [-c] [file...]",
      "  -c                 Verify checksums from manifest file(s)\n"
      "  [file...]          Files to hash (reads stdin when omitted or '-')" },
    { "mkdir", "Filesystem & File Utilities", "Tier 1 C89 (omni_matrix)",
      "Create one or more directories",
      "mkdir [-p] [-m MODE] <dir...>",
      "  -p                 Create parent directories as needed\n"
      "  -m MODE            Set octal permission bits (e.g. 0755)" },
    { "modprobe", "Process, Storage & Kernel Modules", "Tier 1 C89 (omni_vanguard)",
      "Dependency-aware Linux kernel module loader & remover",
      "modprobe [-r|-n|-q|-v|-f] [-d ROOT] [-S KVER] <module> [params...]",
      "  -r                 Remove module and unused dependencies\n"
      "  -n, -q, -v, -f     Dry-run / quiet / verbose / force load\n"
      "  -d ROOT, -S KVER   Alternate module root / kernel release string" },
    { "more", "Interactive Viewers, Editor & Dashboards", "Tier 2 C++20 (omni_horizon)",
      "Minimal forward-scrolling terminal file pager",
      "more [file...]",
      "  Keys: Space next page, Enter next line, q quit" },
    { "mount", "Process, Storage & Kernel Modules", "Tier 1 C89 (omni_orbit)",
      "Mount filesystems, virtual filesystems, and bind mounts",
      "mount [-a|-r|-w|-v] [--bind|--rbind] [-t FSTYPE] [-o OPTS] <src> <dst>",
      "  -t FSTYPE          Filesystem type (proc, sysfs, tmpfs, ext4, ...)\n"
      "  -o OPTS            Comma-separated mount options (ro, rw, remount)\n"
      "  --bind, --rbind    Bind or recursive bind mount\n"
      "  -a, -r, -w, -v     Mount all fstab / read-only / read-write / verbose" },
    { "mv", "Filesystem & File Utilities", "Tier 1 C89 (omni_matrix)",
      "Move or rename files and directories",
      "mv [-f|-i|-v] <src...> <dst>",
      "  -f                 Overwrite destination without prompting\n"
      "  -i                 Prompt before overwriting\n"
      "  -v                 Verbose move output" },
    { "nice", "Process, Storage & Kernel Modules", "Tier 1 C89 (omni_vector)",
      "Execute a command with adjusted scheduling priority",
      "nice [-n ADJUSTMENT] <command> [args...]",
      "  -n ADJUSTMENT      Niceness delta (-20 highest to 19 lowest, default 10)" },
    { "omniash", "Rescue Shells", "Tier 2 C++20 (omni_nebula + omni_index)",
      "Sovereign interactive POSIX rescue shell with binary autocomplete",
      "omniash [-c COMMAND] [script [args...]]",
      "  -c COMMAND         Execute command string and exit\n"
      "  Features: built-in O(log N) .rodata TAB completion, pipelines, rescue UX" },
    { "patch", "Text Search, Diff & Expressions", "Layer 0 C89 (utility_cmd / utility_diff)",
      "Confined atomic unified diff applier with symlink & TOCTOU guards",
      "patch [-p N] [-i FILE] [-F FUZZ] [-r REJ] [--dry-run] [--allow-partial] [file]",
      "  -p N               Strip N leading path components from diff headers\n"
      "  -i FILE            Read unified patch from FILE (default stdin)\n"
      "  -F FUZZ            Maximum fuzz lines allowed (default 2)\n"
      "  -r REJ             Write rejected hunks to REJ (O_NOFOLLOW guarded)\n"
      "  --dry-run          Validate patch without modifying disk\n"
      "  --allow-partial    Apply clean hunks even if others reject (rc=1)" },
    { "perlz", "Text Search, Diff & Expressions", "Layer 1 C89 (perlz VM + Layer 0)",
      "Clean-room multi-threaded micro-Perl runtime with Pike VM & codecs",
      "perlz [-n|-p] [-I DIR] [--no-env] [--no-net] [-e CODE | script.pl] [files...]",
      "  -e CODE            Execute inline perlz program\n"
      "  -n / -p            Implicit line loop with lexical $_ (-p auto-prints)\n"
      "  -I DIR             Prepend .pm module search directory (after virtuals)\n"
      "  --no-env           Ignore PERLZ_PATH environment search path\n"
      "  --no-net           Disable network capability (PERLZ_CFG_FLAG_ALLOW_NET)" },
    { "ping", "Layer 0 Network Stack", "Tier 2 C++20 (omni_ion / utility_net)",
      "Send ICMP/TCP reachability probes to a network host",
      "ping [-c COUNT] [-i SEC] [-W SEC] [-s BYTES] [-p PORT] [-q] <host>",
      "  -c COUNT           Stop after sending COUNT probes\n"
      "  -i SEC / -W SEC    Interval / timeout in seconds\n"
      "  -s BYTES / -q      Payload size / quiet summary-only output" },
    { "poweroff", "System & PID 1 Init (Echelon)", "Tier 1 C89 (omni_solaris)",
      "Power off machine cleanly via Echelon Solarus /INIT",
      "poweroff [-f|-n|-w]",
      "  -f                 Force immediate ACPI poweroff without drain\n"
      "  -n                 Skip filesystem sync before poweroff\n"
      "  -w                 Write wtmp record only" },
    { "readlink", "Filesystem & File Utilities", "Layer 0 C89 (utility_nullmatter)",
      "Print resolved symbolic link target or canonical file path",
      "readlink [-f] <path>",
      "  -f                 Canonicalize by following every symlink component" },
    { "reboot", "System & PID 1 Init (Echelon)", "Tier 1 C89 (omni_solaris)",
      "Reboot machine cleanly via Echelon Solarus /INIT",
      "reboot [-f|-n]",
      "  -f                 Force immediate kernel reboot without drain\n"
      "  -n                 Skip filesystem sync before reboot" },
    { "rm", "Filesystem & File Utilities", "Tier 1 C89 (omni_matrix)",
      "Remove files or directory trees",
      "rm [-f|-i|-r|-rf|-v] <path...>",
      "  -r                 Remove directories and contents recursively\n"
      "  -f                 Ignore nonexistent files and never prompt\n"
      "  -i, -v             Interactive prompt / verbose removal output" },
    { "rmmod", "Process, Storage & Kernel Modules", "Tier 1 C89 (omni_vanguard)",
      "Unload a Linux kernel module via delete_module()",
      "rmmod [-f|-w] <module_name...>",
      "  -f                 Force unload if kernel permits\n"
      "  -w                 Wait for module reference count to drop to zero" },
    { "sanitize", "Filesystem & File Utilities", "Tier 1 C89 (omni_matrix)",
      "Verify and sanitize path strings against traversal & control bytes",
      "sanitize <path...>",
      "  Rejects NUL/control bytes and normalizes unsafe path segments." },
    { "sed", "Text Search, Diff & Expressions", "Tier 2 C++20 (omni_quasar / Pike VM)",
      "Stream editor powered by Layer 0 linear-time Pike VM regex",
      "sed [-E|-r] [-n] [-i] [-e SCRIPT] [-f FILE] [script] [file...]",
      "  -E, -r             Use Extended Regular Expressions (ERE)\n"
      "  -n                 Suppress automatic printing of pattern space\n"
      "  -e SCRIPT / -f F   Add editing script or read commands from file\n"
      "  -i                 Edit files in place" },
    { "service", "System & PID 1 Init (Echelon)", "Tier 2 C++20 (omni_titan)",
      "Service management front-end alias for Echelon Titan supervisor",
      "service <list|status|start|stop|restart|reload|blame|tree|hud|pulse> [unit]",
      "  list / status      List all units or inspect a specific service\n"
      "  start|stop|restart Control supervised service lifecycle\n"
      "  blame|tree|hud     Inspect boot timing, DAG waves, and live TUI" },
    { "sh", "Rescue Shells", "Tier 2 C++20 (omni_nebula)",
      "POSIX-compatible rescue shell alias for Omniash",
      "sh [-c COMMAND] [script [args...]]",
      "  -c COMMAND         Execute command string and return exit status" },
    { "sha256sum", "Codecs, Archives & Digests", "Layer 0 C89 (utility_digestion)",
      "Compute or verify clean-room SHA-256 cryptographic digests",
      "sha256sum [-c] [file...]",
      "  -c                 Verify SHA-256 manifest checksums\n"
      "  [file...]          Files to digest (reads stdin when omitted or '-')" },
    { "tar", "Codecs, Archives & Digests", "Layer 0 C89 (utility_nullmatter)",
      "Clean-room USTAR/PAX archive extractor & creator (zero libarchive)",
      "tar <-c|-t|-x> [-z|-J] [-v] [-f ARCHIVE] [-C DIR] [paths...]",
      "  -c, -t, -x         Create / list / extract archive\n"
      "  -z, -J             Filter through clean-room GZIP or XZ codec\n"
      "  -f ARCHIVE         Archive file path ('-' for stdin/stdout)\n"
      "  -C DIR, -v         Change to DIR before operation / verbose" },
    { "tictactoe", "Interactive Viewers, Editor & Dashboards", "Tier 2 C++20 (omni_tui)",
      "Built-in ANSI terminal Tic-Tac-Toe TUI showcase",
      "tictactoe",
      "  Interactive keyboard terminal game validating ANSI raw-mode TUI." },
    { "touch", "Filesystem & File Utilities", "Tier 1 C89 (omni_matrix)",
      "Create empty files or update access and modification timestamps",
      "touch [-a|-c|-m] [-t STAMP] <file...>",
      "  -c                 Do not create missing files\n"
      "  -a / -m            Update access time / modification time only\n"
      "  -t STAMP           Set explicit timestamp" },
    { "tui", "Interactive Viewers, Editor & Dashboards", "Tier 2 C++20 (omni_tui)",
      "Omnivault interactive ANSI system console & TUI dashboard",
      "tui",
      "  Displays interactive white-hat Omnivault dashboard in terminal." },
    { "umount", "Process, Storage & Kernel Modules", "Tier 1 C89 (omni_orbit)",
      "Unmount mounted filesystems",
      "umount [-a|-f|-l|-r|-v] <target...>",
      "  -l                 Lazy detach from filesystem hierarchy\n"
      "  -f                 Force unmount (unreachable NFS/stuck mounts)\n"
      "  -r                 Remount read-only if unmount fails\n"
      "  -a, -v             Unmount all entries / verbose output" },
    { "unxz", "Codecs, Archives & Digests", "Layer 0 C89 (utility_xz)",
      "Clean-room XZ/LZMA2 decompressor (zero liblzma)",
      "unxz [-c|-f|-k|-q|-t|-v] [file...]",
      "  -c                 Write decompressed data to stdout\n"
      "  -t, -k, -f, -q, -v Test integrity / keep / force / quiet / verbose" },
    { "unzstd", "Codecs, Archives & Digests", "Layer 0 C89 (utility_zstd)",
      "Clean-room Zstandard (RFC 8878) decompressor (zero libzstd)",
      "unzstd [-c|-f|-k|-q|-v] [file...]",
      "  -c                 Write decompressed data to stdout\n"
      "  -k, -f, -q, -v     Keep input / force / quiet / verbose" },
    { "vi", "Interactive Viewers, Editor & Dashboards", "Tier 2 C++20 (omni_horizon)",
      "Compact modal PTY visual text editor for bare-metal rescue",
      "vi [file]",
      "  Modes: Normal (hjkl, dd, x, :w, :q, :wq), Insert (i/a/o, Esc)" },
    { "wget", "Layer 0 Network Stack", "Tier 2 C++20 (omni_ion / Layer 0 TLS 1.3)",
      "Zero-dependency HTTP/1.1, HTTP/2 & TLS 1.3 file fetcher",
      "wget [-O FILE] [-P DIR] [-c|-q|-S] [--http2] [--spider] <url>",
      "  -O FILE / -P DIR   Output filename ('-' stdout) / destination dir\n"
      "  -c, -q, -S         Continue partial download / quiet / print headers\n"
      "  --http2, --spider  Prefer HTTP/2 / check remote resource only" },
    { "xz", "Codecs, Archives & Digests", "Layer 0 C89 (utility_xz)",
      "Clean-room XZ/LZMA2 compressor & decompressor (zero liblzma)",
      "xz [-0|-1|-9] [-c|-d|-f|-k|-q|-t|-v|-z] [file...]",
      "  -z / -d            Compress (default) / decompress stream\n"
      "  -c, -k, -f, -t     Stdout / keep input / force / test integrity\n"
      "  --list, -q, -v     Inspect stream metadata / quiet / verbose" },
    { "xzcat", "Codecs, Archives & Digests", "Layer 0 C89 (utility_xz)",
      "Decompress XZ/LZMA2 streams directly to standard output",
      "xzcat [file...]",
      "  Equivalent to 'xz -dc'; reads stdin when no files are provided." },
    { "zcat", "Codecs, Archives & Digests", "Layer 0 C89 (utility_deflate)",
      "Decompress GZIP/DEFLATE streams directly to standard output",
      "zcat [file...]",
      "  Equivalent to 'gzip -dc'; reads stdin when no files are provided." },
    { "zstd", "Codecs, Archives & Digests", "Layer 0 C89 (utility_zstd)",
      "Clean-room Zstandard (RFC 8878) codec (zero libzstd)",
      "zstd [-z|-d] [-c|-f|-k|-q|-v] [file...]",
      "  -z / -d            Compress / decompress Zstandard frames\n"
      "  -c, -k, -f, -q, -v Stdout / keep input / force / quiet / verbose" },
    { "zstdcat", "Codecs, Archives & Digests", "Layer 0 C89 (utility_zstd)",
      "Decompress Zstandard streams directly to standard output",
      "zstdcat [file...]",
      "  Equivalent to 'zstd -dc'; reads stdin when no files are provided." }
};

static const size_t omni_applet_info_count =
    sizeof(omni_applet_info) / sizeof(omni_applet_info[0]);

static const omni_applet_info_t *omni_find_applet_info(const char *name) {
    size_t lo;
    size_t hi;
    size_t mid;
    int cmp;

    if (!name || omni_applet_info_count == 0U) {
        return NULL;
    }

    lo = 0U;
    hi = omni_applet_info_count;
    while (lo < hi) {
        mid = lo + (hi - lo) / 2U;
        cmp = strcmp(name, omni_applet_info[mid].name);
        if (cmp == 0) {
            return &omni_applet_info[mid];
        }
        if (cmp < 0) {
            hi = mid;
        } else {
            lo = mid + 1U;
        }
    }
    return NULL;
}

OMNI_API int omni_library_init(void) {
    return 0;
}

OMNI_API const char* omni_get_version(void) {
    return "Omnivault 1.0.0-NOS multi-call binary (Upper Echelon /INIT)";
}

static int omni_is_utf8_supported(void) {
    const char *term = getenv("TERM");
    const char *lang = getenv("LC_ALL");

    if (term && (strcmp(term, "dumb") == 0 || strcmp(term, "raw") == 0)) {
        return 0;
    }

    if (!lang || !*lang) lang = getenv("LC_CTYPE");
    if (!lang || !*lang) lang = getenv("LANG");

    if (lang) {
        if (strstr(lang, "UTF-8") || strstr(lang, "utf-8") ||
            strstr(lang, "UTF8")  || strstr(lang, "utf8")) {
            return 1;
        }
        if (strcmp(lang, "C") == 0 || strcmp(lang, "POSIX") == 0) {
            return 0;
        }
    }

    if (term && (strstr(term, "xterm") || strstr(term, "linux") ||
                 strstr(term, "screen") || strstr(term, "tmux") ||
                 strstr(term, "rxvt")  || strstr(term, "alacritty") ||
                 strstr(term, "kitty") || strstr(term, "256color"))) {
        return 1;
    }

    return 0;
}

static int omni_is_color_supported(void) {
    const char *term;
    if (!isatty(STDOUT_FILENO)) {
        return 0;
    }
    if (getenv("NO_COLOR") != NULL) {
        return 0;
    }
    term = getenv("TERM");
    if (term && strcmp(term, "dumb") == 0) {
        return 0;
    }
    return 1;
}

static void omni_format_toolchain(char *buf, size_t cap, int color) {
    const char *c_act = color ? "\033[1;32m" : "";
    const char *c_rst = color ? "\033[0m"    : "";
    (void)cap;
#if defined(__clang__)
    sprintf(buf, "%sClang %d.%d.%d%s (ThinLTO/PGO/BOLT)",
            c_act, __clang_major__, __clang_minor__, __clang_patchlevel__, c_rst);
#elif defined(__GNUC__)
    sprintf(buf, "%sGCC %d.%d.%d%s (LTO/IPA-PTA/PGO)",
            c_act, __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__, c_rst);
#else
    sprintf(buf, "%sANSI C89 / C++20%s", c_act, c_rst);
#endif
}

static void omni_print_cube_banner(const char *l1, const char *l2,
                                   const char *l3, const char *l4,
                                   const char *l5) {
    int color = omni_is_color_supported();
    int utf8  = omni_is_utf8_supported();

    const char *c_hi   = color ? "\033[1;36m" : "";
    const char *c_blue = color ? "\033[1;34m" : "";
    const char *c_dim  = color ? "\033[0;36m" : "";
    const char *c_rst  = color ? "\033[0m"    : "";

    if (utf8) {
        printf(
            "  %s\xe2\x94\x8c\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x90%s   %s\n"
            " %s/%s\xe2\x94\x82%s    %s/%s\xe2\x94\x82%s   %s\n"
            "%s\xe2\x94\x8c\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x90%s %s\xe2\x94\x82%s   %s\n"
            "%s\xe2\x94\x82%s     %s\xe2\x94\x82%s/%s    %s\n"
            "%s\xe2\x94\x94\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x98%s     %s\n",
            c_hi, c_rst, l1 ? l1 : "",
            c_hi, c_dim, c_rst, c_hi, c_blue, c_rst, l2 ? l2 : "",
            c_hi, c_rst, c_blue, c_rst, l3 ? l3 : "",
            c_hi, c_rst, c_hi, c_blue, c_rst, l4 ? l4 : "",
            c_hi, c_rst, l5 ? l5 : ""
        );
    } else {
        printf(
            "  %s+-----+%s   %s\n"
            " %s/%s|%s    %s/%s|%s   %s\n"
            "%s+-----+%s %s+%s   %s\n"
            "%s|%s     %s|%s/%s    %s\n"
            "%s+-----+%s     %s\n",
            c_hi, c_rst, l1 ? l1 : "",
            c_hi, c_dim, c_rst, c_hi, c_blue, c_rst, l2 ? l2 : "",
            c_hi, c_rst, c_blue, c_rst, l3 ? l3 : "",
            c_hi, c_rst, c_hi, c_blue, c_rst, l4 ? l4 : "",
            c_hi, c_rst, l5 ? l5 : ""
        );
    }
}

OMNI_API void omni_print_version(void) {
    int color = omni_is_color_supported();
    const char *c_wht = color ? "\033[1;37m" : "";
    const char *c_cyn = color ? "\033[1;36m" : "";
    const char *c_act = color ? "\033[1;32m" : "";
    const char *c_dim = color ? "\033[2m"    : "";
    const char *c_rst = color ? "\033[0m"    : "";
    char l1[256];
    char l2[256];
    char l3[256];
    char l4[256];
    char l5[256];
    char clang_tag[96];
    char gcc_tag[96];

    clang_tag[0] = '\0';
    gcc_tag[0]   = '\0';

#if defined(__clang__)
    sprintf(clang_tag, "  %s[active: Clang %d.%d.%d]%s",
            c_act, __clang_major__, __clang_minor__, __clang_patchlevel__, c_rst);
#elif defined(__GNUC__)
    sprintf(gcc_tag, "  %s[active: GCC %d.%d.%d]%s",
            c_act, __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__, c_rst);
#endif

    sprintf(l1, "%somnivault%s %sv1.0.0-NOS%s %s(multi-call binary // %lu applets)%s",
            c_wht, c_rst, c_cyn, c_rst, c_dim, (unsigned long)omni_applet_count, c_rst);
    sprintf(l2, "Solarus (C89 PID 1) + Titan (C++20) + Arch-Utils (Layer 0)");
    sprintf(l3, "OMNI-SPEECH (AF_UNIX) // %sClean-Room GPLv3%s", c_cyn, c_rst);
    sprintf(l4, "Clang LTO / PGO / BOLT%s", clang_tag);
    sprintf(l5, "GCC LTO / IPA-PTA / PGO%s", gcc_tag);

    omni_print_cube_banner(l1, l2, l3, l4, l5);
}

OMNI_API void omni_print_applet_version(const char *applet_name, int standalone_mode) {
    int color = omni_is_color_supported();
    const char *c_wht = color ? "\033[1;37m" : "";
    const char *c_cyn = color ? "\033[1;36m" : "";
    const char *c_gld = color ? "\033[1;33m" : "";
    const char *c_dim = color ? "\033[2m"    : "";
    const char *c_rst = color ? "\033[0m"    : "";
    const char *name  = (applet_name && applet_name[0] != '\0') ? applet_name : "omnivault";
    const char *mode  = standalone_mode ? "standalone applet" : "multi-call applet";
    const omni_applet_info_t *info = omni_find_applet_info(name);
    char tc_buf[128];
    char l1[256];
    char l2[256];
    char l3[256];
    char l4[256];
    char l5[256];

    omni_format_toolchain(tc_buf, sizeof(tc_buf), color);

    sprintf(l1, "%somnivault%s %s::%s %s%.48s%s %s(v1.0.0-NOS %s)%s",
            c_wht, c_rst, c_cyn, c_rst, c_gld, name, c_rst, c_dim, mode, c_rst);
    sprintf(l2, "%.96s",
            info ? info->summary : "Clean-room GPLv3 Omnivault userspace utility");
    sprintf(l3, "%sCategory :%s %.40s  %s|%s  %sEngine :%s %.44s",
            c_cyn, c_rst, info ? info->category : "Omnivault Core",
            c_dim, c_rst,
            c_cyn, c_rst, info ? info->engine : "Omnivault Layer 0/1");
    sprintf(l4, "%sLicense  :%s GNU GPLv3 (100%% Clean-Room, Zero External Libs)",
            c_cyn, c_rst);
    sprintf(l5, "%sToolchain:%s %.120s", c_cyn, c_rst, tc_buf);

    omni_print_cube_banner(l1, l2, l3, l4, l5);
}

OMNI_API void omni_print_applet_help(const char *applet_name, int standalone_mode) {
    int color = omni_is_color_supported();
    const char *c_wht = color ? "\033[1;37m" : "";
    const char *c_cyn = color ? "\033[1;36m" : "";
    const char *c_dim = color ? "\033[2m"    : "";
    const char *c_rst = color ? "\033[0m"    : "";
    const char *name  = (applet_name && applet_name[0] != '\0') ? applet_name : "omnivault";
    const omni_applet_info_t *info = omni_find_applet_info(name);
    const omni_applet_t *app = omni_find_applet(name);
    unsigned short j;

    omni_print_applet_version(name, standalone_mode);

    printf("\n%sUsage:%s\n", c_cyn, c_rst);
    if (info && info->usage) {
        printf("  %s%s%s\n", c_wht, info->usage, c_rst);
    } else {
        printf("  %s%s [options...] [args...]%s\n", c_wht, name, c_rst);
    }
    if (!standalone_mode) {
        printf("  %somnivault %s [args...]%s\n", c_dim, name, c_rst);
    }

    if (info && info->details && info->details[0] != '\0') {
        printf("\n%sOptions & Commands:%s\n", c_cyn, c_rst);
        printf("%s\n", info->details);
    }

    printf("\n%sMeta Flags:%s\n", c_cyn, c_rst);
    printf("  --help             Show this Omnivault cube banner & applet help\n");
    printf("  --version          Show Omnivault cube banner & applet version\n");

    if (app && app->opts && app->opt_count > 0U) {
        printf("\n%sRegistered Tab-Completion Flags (%u):%s\n  ",
               c_cyn, (unsigned int)app->opt_count, c_rst);
        for (j = 0U; j < app->opt_count; j++) {
            printf("%s%s", (j > 0U) ? "  " : "", app->opts[j].flag);
        }
        printf("\n");
    }
    printf("\n");
}

int omni_handle_applet_meta(const char *applet_name, int argc, char **argv, int standalone_mode) {
    if (!applet_name || argc != 2 || !argv || !argv[1]) {
        return 0;
    }
    if (strcmp(argv[1], "--version") == 0) {
        omni_print_applet_version(applet_name, standalone_mode);
        return 1;
    }
    if (strcmp(argv[1], "--help") == 0) {
        omni_print_applet_help(applet_name, standalone_mode);
        return 1;
    }
    return 0;
}

static void print_list(void) {
    size_t i;
    for (i = 0U; i < omni_applet_count; i++) {
        printf("%s\n", omni_applets[i].name);
    }
}

static void print_info(void) {
    int color = omni_is_color_supported();
    const char *c_cyn = color ? "\033[1;36m" : "";
    const char *c_wht = color ? "\033[1;37m" : "";
    const char *c_rst = color ? "\033[0m"    : "";

    omni_print_version();
    printf("\n%sSystem & Architecture Info:%s\n", c_cyn, c_rst);
    printf("  %sRegistered Applets%s : %lu built-in (.rodata O(log N) binary dispatch)\n",
           c_wht, c_rst, (unsigned long)omni_applet_count);
    printf("  %sLayer 0 Substrate%s  : Pure ANSI C89 libarchutils (zero external libs)\n",
           c_wht, c_rst);
    printf("  %sLayer 1 Core%s       : C89 Metal Floor + C++20 (-fno-exceptions -fno-rtti)\n",
           c_wht, c_rst);
    printf("  %sLayer 4 /INIT%s      : Echelon Solarus (PID 1) + Titan (DAG Supervisor)\n",
           c_wht, c_rst);
    printf("  %sStandalone Stage%s   : _install/standalone/<applet> (--help / --version)\n",
           c_wht, c_rst);
    printf("  %sCompanion Suites%s   : arch-utils (deb/rpm/arch), echelon, runepkg, util_dvf, pacfiend\n\n",
           c_wht, c_rst);
}

static void print_help(void) {
    int color = omni_is_color_supported();
    const char *c_cyn = color ? "\033[1;36m" : "";
    const char *c_wht = color ? "\033[1;37m" : "";
    const char *c_dim = color ? "\033[2m"    : "";
    const char *c_rst = color ? "\033[0m"    : "";

    omni_print_version();

    printf("\n%sUsage:%s\n", c_cyn, c_rst);
    printf("  %somnivault%s [applet [args]...] [:: applet2...] [++ applet3...]\n", c_wht, c_rst);
    printf("  %somnivault%s <--help [applet] | --version | --info | --list>\n", c_wht, c_rst);
    printf("  %s<standalone_applet>%s [--help | --version | args...]\n\n", c_wht, c_rst);

    printf("%sAutocomplete & Chaining Hints:%s\n", c_cyn, c_rst);
    printf("  eval \"$(omnivault --completion-script)\"\n");
    printf("  <applet> {tab}     Suggest subcommands & options (e.g. doctor {tab}, service {tab})\n");
    printf("  <applet> -{tab}    Suggest flag options (e.g. diff -{tab}, patch -{tab}, xz -{tab})\n");
    printf("  <cmd1> :: {tab}    Chain commands unconditionally (use ++ for AND chaining)\n\n");

    printf("%sSovereign Clean-Room GPLv3 Applets (%lu Registered Utilities):%s\n",
           c_cyn, (unsigned long)omni_applet_count, c_rst);
    printf("  %s[System & PID 1 Init (Echelon)]%s\n", c_wht, c_rst);
    printf("    init, linuxrc, echelond, echctl, service, halt, poweroff, reboot\n\n");
    printf("  %s[Root Diagnostics & Repair]%s\n", c_wht, c_rst);
    printf("    doctor\n\n");
    printf("  %s[Process, Storage & Kernel Modules]%s\n", c_wht, c_rst);
    printf("    mount, umount, insmod, rmmod, modprobe, kill, nice\n\n");
    printf("  %s[Filesystem & File Utilities]%s\n", c_wht, c_rst);
    printf("    cat, chmod, chown, cp, dd, ln, ls, mkdir, mv, readlink, rm, sanitize, touch\n\n");
    printf("  %s[Text Search, Stream Editing, Diff & Expressions]%s\n", c_wht, c_rst);
    printf("    diff, egrep, expr, fgrep, grep, m4, patch, perlz, sed\n\n");
    printf("  %s[Interactive Viewers, PTY Editor & Dashboards]%s\n", c_wht, c_rst);
    printf("    less, more, vi, tui, tictactoe\n\n");
    printf("  %s[Layer 0 Network Stack]%s\n", c_wht, c_rst);
    printf("    httpd, ping, wget\n\n");
    printf("  %s[Clean-Room Codecs, Archives & Digests]%s\n", c_wht, c_rst);
    printf("    ar, gunzip, gzip, md5sum, sha256sum, tar, unxz, unzstd, xz, xzcat,\n");
    printf("    zcat, zstd, zstdcat\n\n");
    printf("  %s[Rescue Shells]%s\n", c_wht, c_rst);
    printf("    omniash, sh\n\n");
    printf("  %s[Companion Ecosystem Suites (Standalone Binaries)]%s\n", c_dim, c_rst);
    printf("    %sarch-utils (deb-pkg, rpm-pkg, arch-pkg), echelon, runepkg, runas,\n"
           "    util_dvf, dvf, pacfiend, crackpkg%s\n\n", c_dim, c_rst);
}

OMNI_API int omni_dispatch_call(const char *applet_name, int argc, char **argv) {
    const omni_applet_t *app;

    if (!applet_name || applet_name[0] == '\0') {
        print_help();
        return 0;
    }

    if (strcmp(applet_name, "omnivault") == 0 || strcmp(applet_name, "omni") == 0) {
        if (argc <= 1) {
            print_help();
            return 0;
        }
        if (strcmp(argv[1], "__complete") == 0) {
            return omni_complete(argc, argv);
        }
        if (strcmp(argv[1], "--completion-script") == 0 || strcmp(argv[1], "completion-script") == 0) {
            omni_print_completion_script(applet_name, stdout);
            return 0;
        }
        if (strcmp(argv[1], "--complete-line") == 0 || strcmp(argv[1], "complete-line") == 0) {
            const char *cline = (argc > 2) ? argv[2] : getenv("COMP_LINE");
            const char *cpoint_s = getenv("COMP_POINT");
            size_t cpoint = cline ? strlen(cline) : 0U;
            if (cpoint_s && cpoint_s[0] != '\0') {
                cpoint = (size_t)strtoul(cpoint_s, NULL, 10);
            }
            return omni_complete_line(cline, cpoint, stdout);
        }
        if (strcmp(argv[1], "--list") == 0 || strcmp(argv[1], "list") == 0) {
            print_list();
            return 0;
        }
        if (strcmp(argv[1], "--info") == 0 || strcmp(argv[1], "info") == 0) {
            print_info();
            return 0;
        }
        if (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "help") == 0) {
            if (argc > 2 && omni_find_applet(argv[2]) != NULL) {
                omni_print_applet_help(argv[2], 0);
            } else {
                print_help();
            }
            return 0;
        }
        if (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0 || strcmp(argv[1], "version") == 0) {
            if (argc > 2 && omni_find_applet(argv[2]) != NULL) {
                omni_print_applet_version(argv[2], 0);
            } else {
                omni_print_version();
            }
            return 0;
        }
        return omni_dispatch_call(argv[1], argc - 1, argv + 1);
    }

    if (strcmp(applet_name, "--list") == 0) {
        print_list();
        return 0;
    }
    if (strcmp(applet_name, "--info") == 0) {
        print_info();
        return 0;
    }
    if (strcmp(applet_name, "--help") == 0 || strcmp(applet_name, "-h") == 0 || strcmp(applet_name, "help") == 0) {
        print_help();
        return 0;
    }
    if (strcmp(applet_name, "--version") == 0 || strcmp(applet_name, "-v") == 0 || strcmp(applet_name, "version") == 0) {
        omni_print_version();
        return 0;
    }

    app = omni_find_applet(applet_name);
    if (app && app->main_fn) {
        if (strcmp(app->name, "perlz") != 0 && omni_handle_applet_meta(app->name, argc, argv, 1)) {
            return 0;
        }
        return app->main_fn(argc, argv);
    }

    if (utility_nullmatter_is_applet(applet_name)) {
        if (omni_handle_applet_meta(applet_name, argc, argv, 1)) {
            return 0;
        }
        return utility_nullmatter_dispatch(NULL, applet_name, argc, argv);
    }

    return -1;
}

int main(int argc, char **argv) {
    const char *progname;
    omni_chain_t chain;

    if (argc < 1) {
        return 1;
    }

    progname = get_basename(argv[0]);

    /* Real PID 1 always enters Solarus Metal Floor immediately */
    if (getpid() == 1) {
        return omni_solaris_main(argc, argv);
    }

    if (strcmp(progname, "INIT") == 0 || strcmp(progname, "init") == 0) {
        if (omni_handle_applet_meta("init", argc, argv, 1)) {
            return 0;
        }
        return omni_solaris_main(argc, argv);
    }

    if (strcmp(progname, "omnivault") == 0 || strcmp(progname, "omni") == 0) {
        if (argc > 1 && strcmp(argv[1], "__complete") == 0) {
            return omni_complete(argc, argv);
        }
        if (argc > 1 && (strcmp(argv[1], "--completion-script") == 0 || strcmp(argv[1], "completion-script") == 0)) {
            omni_print_completion_script(progname, stdout);
            return 0;
        }
        if (argc > 1 && (strcmp(argv[1], "--complete-line") == 0 || strcmp(argv[1], "complete-line") == 0)) {
            const char *cline = (argc > 2) ? argv[2] : getenv("COMP_LINE");
            const char *cpoint_s = getenv("COMP_POINT");
            size_t cpoint = cline ? strlen(cline) : 0U;
            if (cpoint_s && cpoint_s[0] != '\0') {
                cpoint = (size_t)strtoul(cpoint_s, NULL, 10);
            }
            return omni_complete_line(cline, cpoint, stdout);
        }
        if (argc > 1 && (strcmp(argv[1], "--list") == 0 || strcmp(argv[1], "list") == 0)) {
            print_list();
            return 0;
        }
        if (argc > 1 && (strcmp(argv[1], "--info") == 0 || strcmp(argv[1], "info") == 0)) {
            print_info();
            return 0;
        }
        if (argc > 1 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "help") == 0)) {
            if (argc > 2 && omni_find_applet(argv[2]) != NULL) {
                omni_print_applet_help(argv[2], 0);
            } else {
                print_help();
            }
            return 0;
        }
        if (argc > 1 && (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0 || strcmp(argv[1], "version") == 0)) {
            if (argc > 2 && omni_find_applet(argv[2]) != NULL) {
                omni_print_applet_version(argv[2], 0);
            } else {
                omni_print_version();
            }
            return 0;
        }
        if (argc > 1) {
            if (omni_parse_chain(argc, argv, &chain, 1) == 0) {
                return omni_exec_chain(argv, &chain);
            } else {
                return 127;
            }
        }
        print_help();
        return 0;
    }

    return omni_dispatch_call(progname, argc, argv);
}
