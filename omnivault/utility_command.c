#define _POSIX_C_SOURCE 200809L
/******************************************************************************
- Filename:    utility_command.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Single-source pure ANSI C89 Layer 0 CLI Commands:
                 - diff  (unified diff via utility_diff_unified)
                 - patch (TOCTOU-safe multi-file confined patch applier)
                 - grep  (binary-safe fread() Pike VM grep / egrep / fgrep)
                 - expr  (overflow-safe Pratt integer evaluator)
               Strict ANSI C89 (-std=c89 -Wall -Wextra -Wpedantic -Werror
               -Wshadow -Wundef): zero <ctype.h>, zero <stdbool.h>, zero
               <regex.h>, zero %lld/%llu/%zu specifiers.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "utility_command.h"
#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_security.h"
#include "utility_slice.h"
#include "utility_arena.h"
#include "utility_diff.h"
#include "utility_regex.h"
#include "utility_expression.h"
#include "utility_tri_pkg.h"

#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif

#define CMD_PATH_CAP        4096U
#define CMD_GREP_MAX_PATS   64U
#define CMD_GREP_CHUNK_SZ   16384U
#define CMD_PATCH_MAX_FILES 1024U

/* ============================================================================
 * 1. Pure-ASCII & Strict-C89 Utility Helpers (Zero <ctype.h>, Zero %lld/%zu)
 * ========================================================================== */

static int cmd_is_digit(unsigned char c) {
    return (c >= (unsigned char)'0' && c <= (unsigned char)'9') ? 1 : 0;
}

static const char *cmd_basename(const char *path) {
    const char *p;
    const char *last = path;
    if (!path) return "";
    for (p = path; *p != '\0'; p++) {
        if (*p == '/') {
            last = p + 1;
        }
    }
    return last;
}

static size_t cmd_effective_max_bytes(const utility_nullmatter_ctx_t *ctx) {
    if (ctx && ctx->max_bytes > (uint64_t)0U) {
        if (ctx->max_bytes > (uint64_t)((size_t)-1)) {
            return UTILITY_CMD_DEFAULT_MAX_BYTES;
        }
        return (size_t)ctx->max_bytes;
    }
    return UTILITY_CMD_DEFAULT_MAX_BYTES;
}

static int cmd_parse_size(const char *s, size_t *out_val) {
    size_t val = 0U;
    size_t i = 0U;
    if (!s || s[0] == '\0' || !out_val) return 0;
    while (s[i] != '\0') {
        unsigned char c = (unsigned char)s[i];
        size_t digit;
        if (!cmd_is_digit(c)) return 0;
        digit = (size_t)(c - (unsigned char)'0');
        if (val > (((size_t)-1) - digit) / 10U) return 0;
        val = val * 10U + digit;
        i++;
    }
    *out_val = val;
    return 1;
}

/* Pure C89 base-10 64-bit unsigned formatter (zero %llu). */
static void cmd_format_u64(utility_u64_t v, char *buf, size_t cap) {
    char tmp[32];
    size_t n = 0U;
    size_t i;
    if (!buf || cap == 0U) return;
    if (v == (utility_u64_t)0U) {
        if (cap >= 2U) {
            buf[0] = '0';
            buf[1] = '\0';
        } else {
            buf[0] = '\0';
        }
        return;
    }
    while (v > (utility_u64_t)0U && n < sizeof(tmp)) {
        unsigned int d = (unsigned int)(v % (utility_u64_t)10U);
        tmp[n++] = (char)('0' + (char)d);
        v = v / (utility_u64_t)10U;
    }
    if (n >= cap) n = cap - 1U;
    for (i = 0U; i < n; i++) {
        buf[i] = tmp[n - 1U - i];
    }
    buf[n] = '\0';
}

/* Pure C89 base-10 64-bit signed formatter (zero %lld, handles INT64_MIN safely). */
static void cmd_format_i64(utility_i64_t v, char *buf, size_t cap) {
    utility_u64_t mag;
    if (!buf || cap == 0U) return;
    if (v < (utility_i64_t)0) {
        if (cap < 3U) {
            buf[0] = '\0';
            return;
        }
        buf[0] = '-';
        /* Compute magnitude safely in unsigned arithmetic (no -INT64_MIN UB). */
        mag = (utility_u64_t)0U - (utility_u64_t)v;
        cmd_format_u64(mag, buf + 1, cap - 1U);
    } else {
        cmd_format_u64((utility_u64_t)v, buf, cap);
    }
}

/* Reject NUL/control bytes or ".." segments in a user-supplied relative path. */
static int cmd_path_has_traversal_or_ctrl(const char *p) {
    size_t i = 0U;
    size_t seg_start = 0U;
    if (!p || p[0] == '\0') return 1;
    while (1) {
        unsigned char c = (unsigned char)p[i];
        if (c == (unsigned char)'\0' || c == (unsigned char)'/') {
            size_t seg_len = i - seg_start;
            if (seg_len == 2U && p[seg_start] == '.' && p[seg_start + 1U] == '.') {
                return 1;
            }
            if (c == (unsigned char)'\0') break;
            seg_start = i + 1U;
        } else if (c < (unsigned char)0x20U || c == (unsigned char)0x7FU || c == (unsigned char)'\\') {
            return 1;
        }
        i++;
    }
    return 0;
}

/*
 * Join optional sysroot onto path.
 * Never prefixes "-" (stdin sentinel).
 * When sysroot is active, rejects ".." traversal segments and control bytes.
 */
static int cmd_resolve_io_path(
    const utility_nullmatter_ctx_t *ctx,
    const char                     *in_path,
    int                             is_relative_required,
    char                           *out_buf,
    size_t                          out_cap
) {
    const char *root = (ctx && ctx->sysroot && ctx->sysroot[0] != '\0') ? ctx->sysroot : NULL;
    size_t rlen;
    size_t plen;
    size_t need;

    if (!in_path || !out_buf || out_cap == 0U) return 0;
    if (strcmp(in_path, "-") == 0) {
        if (out_cap < 2U) return 0;
        out_buf[0] = '-';
        out_buf[1] = '\0';
        return 1;
    }
    if (is_relative_required && in_path[0] == '/') return 0;

    if (!root) {
        plen = strlen(in_path);
        if (plen == 0U || plen >= out_cap) return 0;
        memcpy(out_buf, in_path, plen + 1U);
        return 1;
    }

    if (cmd_path_has_traversal_or_ctrl(in_path)) return 0;

    rlen = strlen(root);
    while (rlen > 1U && root[rlen - 1U] == '/') {
        rlen--;
    }
    while (in_path[0] == '/') {
        in_path++;
    }
    plen = strlen(in_path);
    if (plen == 0U) return 0;

    need = rlen + ((rlen == 1U && root[0] == '/') ? 0U : 1U) + plen + 1U;
    if (need > out_cap) return 0;

    memcpy(out_buf, root, rlen);
    if (rlen == 1U && root[0] == '/') {
        memcpy(out_buf + rlen, in_path, plen + 1U);
    } else {
        out_buf[rlen] = '/';
        memcpy(out_buf + rlen + 1U, in_path, plen + 1U);
    }
    return 1;
}

/* Read bounded bytes from FILE* via fread() (preserves embedded NUL bytes). */
static int cmd_read_fp_bounded(
    FILE          *fp,
    size_t         max_bytes,
    unsigned char **out_buf,
    size_t        *out_len,
    int           *out_too_large
) {
    size_t cap = 4096U;
    size_t len = 0U;
    unsigned char *buf;

    if (out_buf) *out_buf = NULL;
    if (out_len) *out_len = 0U;
    if (out_too_large) *out_too_large = 0;
    if (!fp || !out_buf || !out_len) return 0;

    if (cap > max_bytes + 1U) cap = max_bytes + 1U;
    if (cap < 64U) cap = 64U;

    buf = (unsigned char *)malloc(cap);
    if (!buf) return 0;

    for (;;) {
        size_t avail;
        size_t got;
        if (len + 1U >= cap) {
            size_t new_cap;
            unsigned char *nb;
            if (len >= max_bytes) {
                unsigned char probe;
                if (fread(&probe, 1U, 1U, fp) > 0U) {
                    free(buf);
                    if (out_too_large) *out_too_large = 1;
                    return 0;
                }
                break;
            }
            new_cap = (cap <= max_bytes / 2U) ? (cap * 2U) : (max_bytes + 1U);
            if (new_cap <= cap) new_cap = max_bytes + 1U;
            nb = (unsigned char *)realloc(buf, new_cap);
            if (!nb) {
                free(buf);
                return 0;
            }
            buf = nb;
            cap = new_cap;
        }
        avail = (cap - 1U) - len;
        if (avail > (max_bytes - len)) {
            avail = max_bytes - len;
        }
        if (avail == 0U) {
            unsigned char probe;
            if (fread(&probe, 1U, 1U, fp) > 0U) {
                free(buf);
                if (out_too_large) *out_too_large = 1;
                return 0;
            }
            break;
        }
        got = fread(buf + len, 1U, avail, fp);
        len += got;
        if (got < avail) {
            if (ferror(fp)) {
                free(buf);
                return 0;
            }
            break;
        }
    }

    buf[len] = (unsigned char)'\0';
    *out_buf = buf;
    *out_len = len;
    return 1;
}

static int cmd_read_path_bounded(
    const char    *path,
    size_t         max_bytes,
    int            nofollow,
    unsigned char **out_buf,
    size_t        *out_len,
    mode_t        *out_mode,
    int           *out_too_large,
    int           *out_is_symlink
) {
    int fd;
    int flags = O_RDONLY;
    struct stat st;
    FILE *fp;
    int ok;

    if (out_mode) *out_mode = (mode_t)0644;
    if (out_is_symlink) *out_is_symlink = 0;
    if (strcmp(path, "-") == 0) {
        return cmd_read_fp_bounded(stdin, max_bytes, out_buf, out_len, out_too_large);
    }

    if (nofollow) {
        if (lstat(path, &st) == 0 && S_ISLNK(st.st_mode)) {
            if (out_is_symlink) *out_is_symlink = 1;
            return 0;
        }
        flags |= O_NOFOLLOW;
    }

    fd = open(path, flags);
    if (fd < 0) {
        if (nofollow && errno == ELOOP && out_is_symlink) {
            *out_is_symlink = 1;
        }
        return 0;
    }
    if (fstat(fd, &st) != 0) {
        close(fd);
        return 0;
    }
    if (S_ISDIR(st.st_mode)) {
        close(fd);
        errno = EISDIR;
        return 0;
    }
    if (out_mode) {
        *out_mode = st.st_mode;
    }
    if (S_ISREG(st.st_mode) && st.st_size >= 0 && (size_t)st.st_size > max_bytes) {
        close(fd);
        if (out_too_large) *out_too_large = 1;
        return 0;
    }

    fp = fdopen(fd, "rb");
    if (!fp) {
        close(fd);
        return 0;
    }
    ok = cmd_read_fp_bounded(fp, max_bytes, out_buf, out_len, out_too_large);
    fclose(fp);
    return ok;
}

/* ============================================================================
 * 2. DIFF COMMAND (utility_cmd_diff / utility_cmd_diff_ctx)
 * ========================================================================== */

static void cmd_diff_usage(FILE *out) {
    fprintf(out, "Usage: diff [-u] [-U N] [-q|--brief] [-L LABEL]... [--] <old> <new>\n");
}

int utility_cmd_diff_ctx(
    const utility_nullmatter_ctx_t *ctx,
    int                             argc,
    char                          **argv
) {
    size_t max_bytes = cmd_effective_max_bytes(ctx);
    utility_diff_opts_t opts;
    const char *labels[2];
    size_t label_count = 0U;
    const char *operands[2];
    size_t op_count = 0U;
    int brief = 0;
    int end_opts = 0;
    int i;
    char old_io[CMD_PATH_CAP];
    char new_io[CMD_PATH_CAP];
    unsigned char *old_buf = NULL;
    unsigned char *new_buf = NULL;
    size_t old_len = 0U;
    size_t new_len = 0U;
    int too_large = 0;
    utility_arena_t scratch_arena;
    utility_arena_t out_arena;
    utility_slice_t old_slice;
    utility_slice_t new_slice;
    utility_slice_t diff_out;
    utility_diff_stats_t stats;
    utility_diag_t diag;
    size_t sum_len;
    size_t init_blk;
    size_t scratch_cap;
    size_t out_cap;
    utility_error_t rc;
    int exit_code = 2;

    utility_diff_opts_defaults(&opts);
    labels[0] = NULL;
    labels[1] = NULL;
    operands[0] = NULL;
    operands[1] = NULL;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!end_opts && strcmp(a, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && a[0] == '-' && a[1] != '\0') {
            if (strcmp(a, "--help") == 0) {
                cmd_diff_usage(stdout);
                return 0;
            } else if (strcmp(a, "-u") == 0 || strcmp(a, "--unified") == 0) {
                continue;
            } else if (strcmp(a, "-q") == 0 || strcmp(a, "--brief") == 0) {
                brief = 1;
                continue;
            } else if (strcmp(a, "-U") == 0) {
                size_t ctx_n = 0U;
                if (i + 1 >= argc || !cmd_parse_size(argv[i + 1], &ctx_n)) {
                    fprintf(stderr, "diff: invalid context count for -U\n");
                    return 2;
                }
                if (ctx_n > UTILITY_DIFF_MAX_CONTEXT) ctx_n = UTILITY_DIFF_MAX_CONTEXT;
                opts.context_lines = ctx_n;
                i++;
                continue;
            } else if (strncmp(a, "-U", 2) == 0 && a[2] != '\0') {
                size_t ctx_n = 0U;
                if (!cmd_parse_size(a + 2, &ctx_n)) {
                    fprintf(stderr, "diff: invalid context count '%s'\n", a);
                    return 2;
                }
                if (ctx_n > UTILITY_DIFF_MAX_CONTEXT) ctx_n = UTILITY_DIFF_MAX_CONTEXT;
                opts.context_lines = ctx_n;
                continue;
            } else if (strcmp(a, "-L") == 0) {
                if (i + 1 >= argc) {
                    fprintf(stderr, "diff: option -L requires an argument\n");
                    return 2;
                }
                if (label_count >= 2U) {
                    fprintf(stderr, "diff: too many -L label options (maximum 2)\n");
                    return 2;
                }
                labels[label_count++] = argv[++i];
                continue;
            } else if (strncmp(a, "-L", 2) == 0 && a[2] != '\0') {
                if (label_count >= 2U) {
                    fprintf(stderr, "diff: too many -L label options (maximum 2)\n");
                    return 2;
                }
                labels[label_count++] = a + 2;
                continue;
            } else {
                fprintf(stderr, "diff: unknown option '%s'\n", a);
                return 2;
            }
        } else {
            if (op_count >= 2U) {
                fprintf(stderr, "diff: extra operand '%s'\n", a);
                return 2;
            }
            operands[op_count++] = a;
        }
    }

    if (op_count != 2U) {
        cmd_diff_usage(stderr);
        return 2;
    }

    /* Handle "diff - -" cleanly as identical without double-reading stdin. */
    if (strcmp(operands[0], "-") == 0 && strcmp(operands[1], "-") == 0) {
        return 0;
    }

    if (!cmd_resolve_io_path(ctx, operands[0], 0, old_io, sizeof(old_io))) {
        fprintf(stderr, "diff: invalid or confined path '%s'\n", operands[0]);
        return 2;
    }
    if (!cmd_resolve_io_path(ctx, operands[1], 0, new_io, sizeof(new_io))) {
        fprintf(stderr, "diff: invalid or confined path '%s'\n", operands[1]);
        return 2;
    }

    if (!cmd_read_path_bounded(old_io, max_bytes, 0, &old_buf, &old_len, NULL, &too_large, NULL)) {
        fprintf(stderr, "diff: cannot read '%s'%s\n",
                operands[0], too_large ? " (exceeds size limit)" : "");
        return 2;
    }
    if (!cmd_read_path_bounded(new_io, max_bytes, 0, &new_buf, &new_len, NULL, &too_large, NULL)) {
        fprintf(stderr, "diff: cannot read '%s'%s\n",
                operands[1], too_large ? " (exceeds size limit)" : "");
        free(old_buf);
        return 2;
    }

    opts.old_label = utility_slice_from_cstr(labels[0] ? labels[0] : operands[0]);
    opts.new_label = utility_slice_from_cstr(labels[1] ? labels[1] : operands[1]);

    /* Size arenas proportionally to actual input sizes (clamped by hard caps). */
    sum_len = old_len + new_len;
    init_blk = 4096U;
    if (sum_len > 2048U) {
        init_blk = sum_len * 2U;
        if (init_blk > 1048576U) init_blk = 1048576U;
    }
    scratch_cap = (sum_len < 65536U) ? (1024U * 1024U) : (sum_len * 4U + 8U * 1024U * 1024U);
    if (scratch_cap < 12U * 1024U * 1024U) {
        /* Allow room for Myers triangular trace when needed, allocated lazily on demand. */
        scratch_cap = 12U * 1024U * 1024U;
    }
    if (scratch_cap > max_bytes && max_bytes >= 1024U * 1024U) {
        scratch_cap = max_bytes;
    }
    out_cap = sum_len * 2U + 65536U;
    if (out_cap > max_bytes && max_bytes >= 65536U) {
        out_cap = max_bytes;
    }

    memset(&scratch_arena, 0, sizeof(scratch_arena));
    memset(&out_arena, 0, sizeof(out_arena));
    if (utility_arena_init_heap(&scratch_arena, init_blk, scratch_cap) != UTILITY_SUCCESS ||
        utility_arena_init_heap(&out_arena, init_blk, out_cap) != UTILITY_SUCCESS) {
        utility_arena_destroy(&scratch_arena);
        utility_arena_destroy(&out_arena);
        free(old_buf);
        free(new_buf);
        fprintf(stderr, "diff: arena initialization failed\n");
        return 2;
    }

    old_slice.data = (const char *)old_buf;
    old_slice.len  = old_len;
    new_slice.data = (const char *)new_buf;
    new_slice.len  = new_len;
    diff_out = utility_slice_empty();
    memset(&stats, 0, sizeof(stats));
    utility_diag_clear(&diag);

    rc = utility_diff_unified(
        old_slice, new_slice, &opts,
        &scratch_arena, &out_arena,
        &diff_out, &stats, &diag
    );

    if (rc != UTILITY_SUCCESS) {
        fprintf(stderr, "diff: %s (code %d)\n",
                diag.msg ? diag.msg : "diff generation failed", (int)rc);
        exit_code = 2;
    } else if (stats.identical) {
        exit_code = 0;
    } else {
        if (brief) {
            printf("Files %s and %s differ\n", operands[0], operands[1]);
        } else if (diff_out.len > 0U && diff_out.data) {
            if (fwrite(diff_out.data, 1U, diff_out.len, stdout) != diff_out.len) {
                fprintf(stderr, "diff: write error\n");
                exit_code = 2;
                goto diff_cleanup;
            }
        }
        exit_code = 1;
    }

diff_cleanup:
    utility_arena_destroy(&scratch_arena);
    utility_arena_destroy(&out_arena);
    free(old_buf);
    free(new_buf);
    return exit_code;
}

int utility_cmd_diff(int argc, char **argv) {
    return utility_cmd_diff_ctx(NULL, argc, argv);
}

/* ============================================================================
 * 3. PATCH COMMAND (utility_cmd_patch / utility_cmd_patch_ctx)
 * ========================================================================== */

static unsigned long g_cmd_tmp_seq = 0UL;

static void cmd_patch_usage(FILE *out) {
    fprintf(out, "Usage: patch [-p N] [-i FILE] [-F 0..2] [-r REJFILE] [--dry-run] [--allow-partial]\n");
}

/* Probe all directory components and leaf of rel_path under root via lstat(). */
static int cmd_probe_symlinks_rel(
    const utility_nullmatter_ctx_t *ctx,
    const char                     *rel_path,
    utility_sec_symlink_table_t    *symlinks
) {
    size_t i = 0U;
    char prefix[UTILITY_SEC_PATH_CAP];
    char full_io[CMD_PATH_CAP];

    if (!rel_path || rel_path[0] == '\0' || !symlinks) return 0;

    while (1) {
        if (rel_path[i] == '/' || rel_path[i] == '\0') {
            if (i > 0U) {
                struct stat st;
                if (i >= sizeof(prefix)) return 0;
                memcpy(prefix, rel_path, i);
                prefix[i] = '\0';
                if (!cmd_resolve_io_path(ctx, prefix, 1, full_io, sizeof(full_io))) {
                    return 0;
                }
                if (lstat(full_io, &st) == 0 && S_ISLNK(st.st_mode)) {
                    if (utility_sec_symlink_record(symlinks, prefix, "link") != UTILITY_SUCCESS) {
                        return 0;
                    }
                }
            }
            if (rel_path[i] == '\0') break;
        }
        i++;
    }
    return 1;
}

/* Verify no parent directory of full_path is a symlink; create missing dirs if requested. */
static int cmd_prepare_parent_dirs_safe(
    const utility_nullmatter_ctx_t *ctx,
    const char                     *rel_path,
    int                             create_missing
) {
    size_t i = 0U;
    char prefix[CMD_PATH_CAP];
    char full_io[CMD_PATH_CAP];

    if (!rel_path || rel_path[0] == '\0') return 0;

    for (i = 0U; rel_path[i] != '\0'; i++) {
        if (rel_path[i] == '/' && i > 0U) {
            struct stat st;
            if (i >= sizeof(prefix)) return 0;
            memcpy(prefix, rel_path, i);
            prefix[i] = '\0';
            if (!cmd_resolve_io_path(ctx, prefix, 1, full_io, sizeof(full_io))) {
                return 0;
            }
            if (lstat(full_io, &st) == 0) {
                if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
                    return 0;
                }
            } else if (errno == ENOENT && create_missing) {
                if (mkdir(full_io, (mode_t)0755) != 0 && errno != EEXIST) {
                    return 0;
                }
                if (lstat(full_io, &st) != 0 || S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
                    return 0;
                }
            } else {
                return 0;
            }
        }
    }
    return 1;
}

/* Write exact bytes to fd handling short writes and EINTR. */
static int cmd_write_all_fd(int fd, const char *data, size_t len) {
    size_t off = 0U;
    while (off < len) {
        ssize_t w = write(fd, data + off, len - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            return 0;
        }
        if (w == 0) return 0;
        off += (size_t)w;
    }
    return 1;
}

/*
 * TOCTOU-hardened atomic file replacement:
 *   1. Confirms target leaf is not a symlink (if it exists).
 *   2. Opens sibling temp file with O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW (0600).
 *   3. Restores permissions via fchmod(fd, mode & 0777) (explicitly strips setuid/setgid/sticky).
 *   4. Unlinks temp file on ANY error prior to rename().
 */
static int cmd_write_atomic_nofollow(
    const utility_nullmatter_ctx_t *ctx,
    const char                     *rel_target,
    const char                     *data,
    size_t                          len,
    mode_t                          orig_mode,
    int                             create_dirs
) {
    char dest_io[CMD_PATH_CAP];
    char tmp_io[CMD_PATH_CAP];
    struct stat st;
    int fd = -1;
    int attempt;
    mode_t safe_mode = (mode_t)(orig_mode & (mode_t)0777);

    if (!cmd_prepare_parent_dirs_safe(ctx, rel_target, create_dirs)) {
        return 0;
    }
    if (!cmd_resolve_io_path(ctx, rel_target, 1, dest_io, sizeof(dest_io))) {
        return 0;
    }
    if (lstat(dest_io, &st) == 0 && S_ISLNK(st.st_mode)) {
        return 0;
    }

    for (attempt = 0; attempt < 16; attempt++) {
        unsigned long pid_v = (unsigned long)getpid();
        unsigned long seq_v = ++g_cmd_tmp_seq;
        size_t dlen = strlen(dest_io);
        if (dlen + 40U >= sizeof(tmp_io)) return 0;
        sprintf(tmp_io, "%s.tmp.%lu.%lu", dest_io, pid_v, seq_v);
        fd = open(tmp_io, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, (mode_t)0600);
        if (fd >= 0) break;
        if (errno != EEXIST) return 0;
    }
    if (fd < 0) return 0;

    if (len > 0U && !cmd_write_all_fd(fd, data, len)) {
        close(fd);
        (void)unlink(tmp_io);
        return 0;
    }
    if (fchmod(fd, safe_mode) != 0) {
        close(fd);
        (void)unlink(tmp_io);
        return 0;
    }
    if (close(fd) != 0) {
        (void)unlink(tmp_io);
        return 0;
    }
    /* Re-verify destination leaf did not become a symlink before rename(). */
    if (lstat(dest_io, &st) == 0 && S_ISLNK(st.st_mode)) {
        (void)unlink(tmp_io);
        return 0;
    }
    if (rename(tmp_io, dest_io) != 0) {
        (void)unlink(tmp_io);
        return 0;
    }
    return 1;
}

/*
 * Confined, O_NOFOLLOW reject-file writer for both -r <rejfile> and <target>.rej.
 * Rejects symlinks at any parent directory or leaf and enforces --sysroot confinement.
 */
static int cmd_write_reject_nofollow(
    const utility_nullmatter_ctx_t *ctx,
    const char                     *rej_spec,
    int                             is_relative_default,
    const char                     *data,
    size_t                          len
) {
    char rej_io[CMD_PATH_CAP];
    struct stat st;
    int fd;

    if (!rej_spec || rej_spec[0] == '\0') return 0;
    if (ctx && ctx->sysroot && ctx->sysroot[0] != '\0') {
        if (rej_spec[0] == '/' || cmd_path_has_traversal_or_ctrl(rej_spec)) {
            return 0;
        }
        if (!cmd_prepare_parent_dirs_safe(ctx, rej_spec, 0)) {
            return 0;
        }
        if (!cmd_resolve_io_path(ctx, rej_spec, 1, rej_io, sizeof(rej_io))) {
            return 0;
        }
    } else if (is_relative_default) {
        if (cmd_path_has_traversal_or_ctrl(rej_spec)) return 0;
        if (!cmd_prepare_parent_dirs_safe(NULL, rej_spec, 0)) return 0;
        if (!cmd_resolve_io_path(NULL, rej_spec, 1, rej_io, sizeof(rej_io))) return 0;
    } else {
        size_t rlen = strlen(rej_spec);
        if (rlen == 0U || rlen >= sizeof(rej_io)) return 0;
        memcpy(rej_io, rej_spec, rlen + 1U);
    }

    if (lstat(rej_io, &st) == 0 && S_ISLNK(st.st_mode)) {
        return 0;
    }

    fd = open(rej_io, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, (mode_t)0644);
    if (fd < 0) return 0;

    if (len > 0U && !cmd_write_all_fd(fd, data, len)) {
        close(fd);
        return 0;
    }
    if (close(fd) != 0) return 0;
    return 1;
}

typedef struct {
    size_t start;
    size_t end;
} cmd_patch_section_t;

static int cmd_line_starts_with(const char *p, size_t len, const char *lit) {
    size_t n = strlen(lit);
    return (len >= n && memcmp(p, lit, n) == 0) ? 1 : 0;
}

static int cmd_is_git_preamble_line(const char *p, size_t len) {
    if (cmd_line_starts_with(p, len, "diff --git ")) return 1;
    if (cmd_line_starts_with(p, len, "index ")) return 1;
    if (cmd_line_starts_with(p, len, "old mode ")) return 1;
    if (cmd_line_starts_with(p, len, "new mode ")) return 1;
    if (cmd_line_starts_with(p, len, "new file mode ")) return 1;
    if (cmd_line_starts_with(p, len, "deleted file mode ")) return 1;
    if (cmd_line_starts_with(p, len, "similarity index ")) return 1;
    if (cmd_line_starts_with(p, len, "dissimilarity index ")) return 1;
    if (cmd_line_starts_with(p, len, "rename from ")) return 1;
    if (cmd_line_starts_with(p, len, "rename to ")) return 1;
    if (cmd_line_starts_with(p, len, "copy from ")) return 1;
    if (cmd_line_starts_with(p, len, "copy to ")) return 1;
    return 0;
}

static int cmd_parse_hunk_counts(const char *line, size_t len, size_t *out_old, size_t *out_new) {
    size_t i = 0U;
    size_t old_cnt = 1U;
    size_t new_cnt = 1U;
    size_t tmp;

    if (!cmd_line_starts_with(line, len, "@@ -")) return 0;
    i = 4U;
    if (i >= len || !cmd_is_digit((unsigned char)line[i])) return 0;
    while (i < len && cmd_is_digit((unsigned char)line[i])) i++;
    if (i < len && line[i] == ',') {
        i++;
        if (i >= len || !cmd_is_digit((unsigned char)line[i])) return 0;
        tmp = 0U;
        while (i < len && cmd_is_digit((unsigned char)line[i])) {
            size_t d = (size_t)((unsigned char)line[i] - (unsigned char)'0');
            if (tmp > (((size_t)-1) - d) / 10U) return 0;
            tmp = tmp * 10U + d;
            i++;
        }
        old_cnt = tmp;
    }
    if (i + 1U >= len || line[i] != ' ' || line[i + 1U] != '+') return 0;
    i += 2U;
    if (i >= len || !cmd_is_digit((unsigned char)line[i])) return 0;
    while (i < len && cmd_is_digit((unsigned char)line[i])) i++;
    if (i < len && line[i] == ',') {
        i++;
        if (i >= len || !cmd_is_digit((unsigned char)line[i])) return 0;
        tmp = 0U;
        while (i < len && cmd_is_digit((unsigned char)line[i])) {
            size_t d = (size_t)((unsigned char)line[i] - (unsigned char)'0');
            if (tmp > (((size_t)-1) - d) / 10U) return 0;
            tmp = tmp * 10U + d;
            i++;
        }
        new_cnt = tmp;
    }
    if (i + 2U >= len || memcmp(line + i, " @@", 3U) != 0) return 0;
    *out_old = old_cnt;
    *out_new = new_cnt;
    return 1;
}

/*
 * Split a unified patch buffer into single-file sections:
 *   - Tracks hunk line counts (rem_old, rem_new) so removed "-- foo" lines inside
 *     active hunks never prematurely start a new file section.
 *   - Attaches trailing "\ No newline at end of file" lines to the active section
 *     without decrementing rem_old/rem_new.
 *   - Cleanly skips git inter-file preambles (diff --git, index, mode lines).
 */
static int cmd_split_unified_patch(
    const char          *buf,
    size_t               len,
    cmd_patch_section_t *sections,
    size_t               max_sections,
    size_t              *out_count
) {
    size_t pos = 0U;
    size_t count = 0U;
    int in_section = 0;
    size_t sec_start = 0U;
    size_t sec_end = 0U;
    size_t rem_old = 0U;
    size_t rem_new = 0U;

    *out_count = 0U;

    while (pos < len) {
        size_t line_start = pos;
        size_t line_end = pos;
        size_t line_len;
        const char *lp;

        while (line_end < len && buf[line_end] != '\n') {
            line_end++;
        }
        line_len = line_end - line_start;
        if (line_end < len && buf[line_end] == '\n') {
            pos = line_end + 1U;
        } else {
            pos = line_end;
        }
        lp = buf + line_start;

        if (rem_old > 0U || rem_new > 0U) {
            if (line_len > 0U && lp[0] == '\\') {
                /* "\ No newline at end of file" does NOT decrement rem_old/rem_new. */
                sec_end = pos;
                continue;
            }
            if (line_len == 0U) {
                if (rem_old > 0U) rem_old--;
                if (rem_new > 0U) rem_new--;
            } else if (lp[0] == ' ') {
                if (rem_old > 0U) rem_old--;
                if (rem_new > 0U) rem_new--;
            } else if (lp[0] == '-') {
                if (rem_old > 0U) rem_old--;
            } else if (lp[0] == '+') {
                if (rem_new > 0U) rem_new--;
            }
            sec_end = pos;
            continue;
        }

        /* Outside active hunk (rem_old == 0 && rem_new == 0). */
        if (in_section && line_len > 0U && lp[0] == '\\') {
            /* Attach trailing "\ No newline at end of file" to active file section. */
            sec_end = pos;
            continue;
        }

        if (cmd_is_git_preamble_line(lp, line_len)) {
            if (in_section) {
                if (count >= max_sections) return 0;
                sections[count].start = sec_start;
                sections[count].end   = sec_end;
                count++;
                in_section = 0;
            }
            continue;
        }

        if (cmd_line_starts_with(lp, line_len, "--- ")) {
            /* Peek next line to confirm "+++ " opens a unified file header pair. */
            size_t next_end = pos;
            size_t next_len;
            while (next_end < len && buf[next_end] != '\n') {
                next_end++;
            }
            next_len = next_end - pos;
            if (cmd_line_starts_with(buf + pos, next_len, "+++ ")) {
                if (in_section) {
                    if (count >= max_sections) return 0;
                    sections[count].start = sec_start;
                    sections[count].end   = sec_end;
                    count++;
                }
                in_section = 1;
                sec_start = line_start;
                sec_end = (next_end < len && buf[next_end] == '\n') ? (next_end + 1U) : next_end;
                pos = sec_end;
                continue;
            }
        }

        if (in_section) {
            if (cmd_line_starts_with(lp, line_len, "@@ -")) {
                size_t oc = 0U;
                size_t nc = 0U;
                if (cmd_parse_hunk_counts(lp, line_len, &oc, &nc)) {
                    rem_old = oc;
                    rem_new = nc;
                }
            }
            sec_end = pos;
        }
    }

    if (in_section) {
        if (count >= max_sections) return 0;
        sections[count].start = sec_start;
        sections[count].end   = sec_end;
        count++;
    }

    /* Fallback: if no "--- "/"+++ " header pair was found, pass entire patch to engine to fail cleanly. */
    if (count == 0U && len > 0U) {
        sections[0].start = 0U;
        sections[0].end   = len;
        count = 1U;
    }

    *out_count = count;
    return 1;
}

/* Extract raw header path from "--- <path>[\t<ts>]" or "+++ <path>[\t<ts>]". */
static int cmd_extract_hdr_path(
    const char *sec,
    size_t      sec_len,
    const char *prefix,
    char       *out_path,
    size_t      out_cap
) {
    size_t pos = 0U;
    size_t pref_len = strlen(prefix);

    while (pos < sec_len) {
        size_t line_end = pos;
        size_t line_len;
        while (line_end < sec_len && sec[line_end] != '\n') line_end++;
        line_len = line_end - pos;
        if (line_len > 0U && sec[pos + line_len - 1U] == '\r') {
            line_len--;
        }
        if (line_len >= pref_len && memcmp(sec + pos, prefix, pref_len) == 0) {
            const char *p = sec + pos + pref_len;
            size_t plen = line_len - pref_len;
            size_t k;
            /* Strip trailing \t<timestamp> before -pN stripping and /dev/null check. */
            for (k = 0U; k < plen; k++) {
                if (p[k] == '\t') {
                    plen = k;
                    break;
                }
            }
            if (plen == 0U || plen >= out_cap) return 0;
            memcpy(out_path, p, plen);
            out_path[plen] = '\0';
            return 1;
        }
        pos = (line_end < sec_len && sec[line_end] == '\n') ? (line_end + 1U) : line_end;
    }
    return 0;
}

/* Strip -pN leading components from raw header path for pre-apply symlink probing. */
static int cmd_strip_p_components(
    const char *raw_path,
    size_t      strip_n,
    char       *out_rel,
    size_t      out_cap
) {
    const char *p = raw_path;
    size_t stripped = 0U;
    size_t plen;

    if (!raw_path || raw_path[0] == '\0') return 0;
    if (strcmp(raw_path, "/dev/null") == 0) {
        if (out_cap < 10U) return 0;
        memcpy(out_rel, "/dev/null", 10U);
        return 1;
    }
    if (raw_path[0] == '/' || cmd_path_has_traversal_or_ctrl(raw_path)) return 0;

    while (stripped < strip_n) {
        const char *slash = strchr(p, '/');
        if (!slash || slash[1] == '\0') return 0;
        p = slash + 1;
        stripped++;
    }
    plen = strlen(p);
    if (plen == 0U || plen >= out_cap) return 0;
    memcpy(out_rel, p, plen + 1U);
    return 1;
}

int utility_cmd_patch_ctx(
    const utility_nullmatter_ctx_t *ctx,
    int                             argc,
    char                          **argv
) {
    size_t max_bytes = cmd_effective_max_bytes(ctx);
    utility_patch_opts_t opts;
    const char *input_path = "-";
    const char *explicit_rej = NULL;
    int end_opts = 0;
    int i;
    char in_io[CMD_PATH_CAP];
    unsigned char *patch_buf = NULL;
    size_t patch_len = 0U;
    int too_large = 0;
    cmd_patch_section_t *sections = NULL;
    size_t sec_count = 0U;
    size_t sidx;
    int had_reject = 0;
    int exit_code = 0;

    utility_patch_opts_defaults(&opts);

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!end_opts && strcmp(a, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && a[0] == '-' && a[1] != '\0') {
            if (strcmp(a, "--help") == 0) {
                cmd_patch_usage(stdout);
                return 0;
            } else if (strcmp(a, "--dry-run") == 0) {
                opts.flags |= UTILITY_PATCH_DRY_RUN;
            } else if (strcmp(a, "--allow-partial") == 0) {
                opts.flags |= UTILITY_PATCH_ALLOW_PARTIAL;
            } else if (strcmp(a, "-p") == 0) {
                size_t pn = 0U;
                if (i + 1 >= argc || !cmd_parse_size(argv[i + 1], &pn)) {
                    fprintf(stderr, "patch: invalid -p strip count\n");
                    return 2;
                }
                opts.strip_components = pn;
                i++;
            } else if (strncmp(a, "-p", 2) == 0 && a[2] != '\0') {
                size_t pn = 0U;
                if (!cmd_parse_size(a + 2, &pn)) {
                    fprintf(stderr, "patch: invalid option '%s'\n", a);
                    return 2;
                }
                opts.strip_components = pn;
            } else if (strcmp(a, "-F") == 0) {
                size_t fn = 0U;
                if (i + 1 >= argc || !cmd_parse_size(argv[i + 1], &fn) || fn > UTILITY_DIFF_MAX_FUZZ) {
                    fprintf(stderr, "patch: invalid -F fuzz value (allowed 0..2)\n");
                    return 2;
                }
                opts.max_fuzz = fn;
                i++;
            } else if (strncmp(a, "-F", 2) == 0 && a[2] != '\0') {
                size_t fn = 0U;
                if (!cmd_parse_size(a + 2, &fn) || fn > UTILITY_DIFF_MAX_FUZZ) {
                    fprintf(stderr, "patch: invalid option '%s' (allowed 0..2)\n", a);
                    return 2;
                }
                opts.max_fuzz = fn;
            } else if (strcmp(a, "-i") == 0) {
                if (i + 1 >= argc) {
                    fprintf(stderr, "patch: option -i requires a filename\n");
                    return 2;
                }
                input_path = argv[++i];
            } else if (strncmp(a, "-i", 2) == 0 && a[2] != '\0') {
                input_path = a + 2;
            } else if (strcmp(a, "-r") == 0) {
                if (i + 1 >= argc) {
                    fprintf(stderr, "patch: option -r requires a filename\n");
                    return 2;
                }
                explicit_rej = argv[++i];
            } else if (strncmp(a, "-r", 2) == 0 && a[2] != '\0') {
                explicit_rej = a + 2;
            } else {
                fprintf(stderr, "patch: unknown option '%s'\n", a);
                return 2;
            }
        } else {
            fprintf(stderr, "patch: unexpected positional argument '%s' (use -i <patchfile>)\n", a);
            return 2;
        }
    }

    if (strcmp(input_path, "-") == 0) {
        in_io[0] = '-';
        in_io[1] = '\0';
    } else {
        size_t ilen = strlen(input_path);
        if (ilen == 0U || ilen >= sizeof(in_io)) {
            fprintf(stderr, "patch: invalid input path\n");
            return 2;
        }
        memcpy(in_io, input_path, ilen + 1U);
    }

    if (!cmd_read_path_bounded(in_io, max_bytes, 0, &patch_buf, &patch_len, NULL, &too_large, NULL)) {
        fprintf(stderr, "patch: cannot read patch '%s'%s\n",
                input_path, too_large ? " (exceeds size limit)" : "");
        return 2;
    }

    if (patch_len == 0U) {
        free(patch_buf);
        return 0;
    }

    sections = (cmd_patch_section_t *)calloc(CMD_PATCH_MAX_FILES, sizeof(cmd_patch_section_t));
    if (!sections) {
        free(patch_buf);
        return 2;
    }
    if (!cmd_split_unified_patch((const char *)patch_buf, patch_len,
                                 sections, CMD_PATCH_MAX_FILES, &sec_count)) {
        fprintf(stderr, "patch: too many file sections in patch\n");
        free(sections);
        free(patch_buf);
        return 2;
    }

    for (sidx = 0U; sidx < sec_count; sidx++) {
        const char *sec_ptr = (const char *)patch_buf + sections[sidx].start;
        size_t sec_len = sections[sidx].end - sections[sidx].start;
        char raw_old[CMD_PATH_CAP];
        char raw_new[CMD_PATH_CAP];
        char rel_old[CMD_PATH_CAP];
        char rel_new[CMD_PATH_CAP];
        const char *load_rel = NULL;
        int is_create = 0;
        int is_delete = 0;
        utility_sec_symlink_table_t symlinks;
        unsigned char *base_buf = NULL;
        size_t base_len = 0U;
        mode_t base_mode = (mode_t)0644;
        int is_sym = 0;
        utility_arena_t scratch_arena;
        utility_arena_t out_arena;
        utility_slice_t base_slice;
        utility_slice_t sec_slice;
        utility_slice_t patched_slice;
        utility_slice_t rejects_slice;
        utility_patch_result_t res;
        utility_diag_t diag;
        utility_error_t rc;
        size_t alloc_hint;
        size_t cap_hint;

        utility_sec_symlink_init(&symlinks);
        raw_old[0] = '\0';
        raw_new[0] = '\0';
        rel_old[0] = '\0';
        rel_new[0] = '\0';

        if (cmd_extract_hdr_path(sec_ptr, sec_len, "--- ", raw_old, sizeof(raw_old)) &&
            cmd_extract_hdr_path(sec_ptr, sec_len, "+++ ", raw_new, sizeof(raw_new))) {
            is_create = (strcmp(raw_old, "/dev/null") == 0) ? 1 : 0;
            is_delete = (strcmp(raw_new, "/dev/null") == 0) ? 1 : 0;

            if (!is_create && cmd_strip_p_components(raw_old, opts.strip_components, rel_old, sizeof(rel_old))) {
                if (!cmd_probe_symlinks_rel(ctx, rel_old, &symlinks)) {
                    fprintf(stderr, "patch: symlink/path confinement violation on '%s'\n", rel_old);
                    exit_code = 2;
                    break;
                }
            }
            if (!is_delete && cmd_strip_p_components(raw_new, opts.strip_components, rel_new, sizeof(rel_new))) {
                if (!cmd_probe_symlinks_rel(ctx, rel_new, &symlinks)) {
                    fprintf(stderr, "patch: symlink/path confinement violation on '%s'\n", rel_new);
                    exit_code = 2;
                    break;
                }
            }
            if (!is_create) {
                load_rel = rel_old[0] ? rel_old : (rel_new[0] ? rel_new : NULL);
            }
        }

        if (!is_create && load_rel && load_rel[0] != '\0') {
            char load_io[CMD_PATH_CAP];
            if (!cmd_resolve_io_path(ctx, load_rel, 1, load_io, sizeof(load_io))) {
                fprintf(stderr, "patch: confined target path rejected '%s'\n", load_rel);
                exit_code = 2;
                break;
            }
            if (!cmd_read_path_bounded(load_io, max_bytes, 1, &base_buf, &base_len,
                                       &base_mode, &too_large, &is_sym)) {
                if (is_sym) {
                    fprintf(stderr, "patch: symlink escape blocked on target '%s'\n", load_rel);
                    exit_code = 2;
                    break;
                }
                if (too_large) {
                    fprintf(stderr, "patch: target '%s' exceeds size cap\n", load_rel);
                    exit_code = 2;
                    break;
                }
                /* If missing on MODIFY, fail cleanly with rc=2. */
                fprintf(stderr, "patch: cannot open target file '%s'\n", load_rel);
                exit_code = 2;
                break;
            }
        }

        alloc_hint = base_len + sec_len + 8192U;
        if (alloc_hint > 1048576U) alloc_hint = 1048576U;
        cap_hint = (base_len + sec_len) * 4U + 1048576U;
        if (cap_hint > max_bytes && max_bytes >= 1048576U) cap_hint = max_bytes;

        memset(&scratch_arena, 0, sizeof(scratch_arena));
        memset(&out_arena, 0, sizeof(out_arena));
        if (utility_arena_init_heap(&scratch_arena, alloc_hint, cap_hint) != UTILITY_SUCCESS ||
            utility_arena_init_heap(&out_arena, alloc_hint, cap_hint) != UTILITY_SUCCESS) {
            utility_arena_destroy(&scratch_arena);
            utility_arena_destroy(&out_arena);
            free(base_buf);
            fprintf(stderr, "patch: arena initialization failed\n");
            exit_code = 2;
            break;
        }

        base_slice.data = base_buf ? (const char *)base_buf : "";
        base_slice.len  = base_len;
        sec_slice.data  = sec_ptr;
        sec_slice.len   = sec_len;
        patched_slice   = utility_slice_empty();
        rejects_slice   = utility_slice_empty();
        memset(&res, 0, sizeof(res));
        utility_diag_clear(&diag);

        rc = utility_diff_patch_apply(
            base_slice, sec_slice, &opts, &symlinks,
            &scratch_arena, &out_arena,
            &patched_slice, &rejects_slice, &res, &diag
        );

        if (rc == UTILITY_SUCCESS) {
            char target_cstr[CMD_PATH_CAP];
            if (utility_slice_copy_to_cstr(res.target_path, target_cstr, sizeof(target_cstr)) != UTILITY_SUCCESS) {
                fprintf(stderr, "patch: resolved target path overflow\n");
                exit_code = 2;
            } else if ((opts.flags & UTILITY_PATCH_DRY_RUN) == 0U) {
                if (res.file_action == UTILITY_DIFF_ACTION_DELETE) {
                    char del_io[CMD_PATH_CAP];
                    struct stat dst;
                    if (!cmd_resolve_io_path(ctx, target_cstr, 1, del_io, sizeof(del_io)) ||
                        (lstat(del_io, &dst) == 0 && S_ISLNK(dst.st_mode)) ||
                        unlink(del_io) != 0) {
                        fprintf(stderr, "patch: failed to delete '%s'\n", target_cstr);
                        exit_code = 2;
                    }
                } else {
                    mode_t mode_to_set = (res.file_action == UTILITY_DIFF_ACTION_CREATE)
                                       ? (mode_t)0644 : base_mode;
                    int create_dirs = (res.file_action == UTILITY_DIFF_ACTION_CREATE) ? 1 : 0;
                    if (!cmd_write_atomic_nofollow(ctx, target_cstr,
                                                   patched_slice.data ? patched_slice.data : "",
                                                   patched_slice.len, mode_to_set, create_dirs)) {
                        fprintf(stderr, "patch: atomic write failed for '%s'\n", target_cstr);
                        exit_code = 2;
                    }
                }
            }
        } else if (res.hunks_rejected > 0U && res.target_path.len > 0U) {
            /* Clean-parse hunk rejection: rc=1, write rejects (and partial file ONLY if --allow-partial). */
            char target_cstr[CMD_PATH_CAP];
            char default_rej[CMD_PATH_CAP];
            had_reject = 1;

            if (utility_slice_copy_to_cstr(res.target_path, target_cstr, sizeof(target_cstr)) != UTILITY_SUCCESS) {
                fprintf(stderr, "patch: resolved target path overflow\n");
                exit_code = 2;
            } else if ((opts.flags & UTILITY_PATCH_DRY_RUN) == 0U) {
                const char *rej_path = explicit_rej;
                int rej_is_default = 0;

                if (!rej_path) {
                    size_t tlen = strlen(target_cstr);
                    if (tlen + 5U >= sizeof(default_rej)) {
                        fprintf(stderr, "patch: reject path overflow\n");
                        exit_code = 2;
                        goto sec_cleanup;
                    }
                    memcpy(default_rej, target_cstr, tlen);
                    memcpy(default_rej + tlen, ".rej", 5U);
                    rej_path = default_rej;
                    rej_is_default = 1;
                }

                if (rejects_slice.len > 0U && rejects_slice.data) {
                    if (!cmd_write_reject_nofollow(ctx, rej_path, rej_is_default,
                                                   rejects_slice.data, rejects_slice.len)) {
                        fprintf(stderr, "patch: confined reject write failed for '%s'\n", rej_path);
                        exit_code = 2;
                        goto sec_cleanup;
                    }
                }

                if ((opts.flags & UTILITY_PATCH_ALLOW_PARTIAL) != 0U &&
                    patched_slice.data != NULL) {
                    mode_t mode_to_set = (res.file_action == UTILITY_DIFF_ACTION_CREATE)
                                       ? (mode_t)0644 : base_mode;
                    int create_dirs = (res.file_action == UTILITY_DIFF_ACTION_CREATE) ? 1 : 0;
                    if (!cmd_write_atomic_nofollow(ctx, target_cstr,
                                                   patched_slice.data, patched_slice.len,
                                                   mode_to_set, create_dirs)) {
                        fprintf(stderr, "patch: atomic partial write failed for '%s'\n", target_cstr);
                        exit_code = 2;
                        goto sec_cleanup;
                    }
                }
            }
            fprintf(stderr, "patch: %lu of %lu hunk(s) FAILED for '%.*s'\n",
                    (unsigned long)res.hunks_rejected,
                    (unsigned long)res.hunks_total,
                    (int)res.target_path.len,
                    res.target_path.data ? res.target_path.data : "");
        } else {
            fprintf(stderr, "patch: %s (code %d)\n",
                    diag.msg ? diag.msg : "patch failed", (int)rc);
            exit_code = 2;
        }

sec_cleanup:
        utility_arena_destroy(&scratch_arena);
        utility_arena_destroy(&out_arena);
        free(base_buf);
        if (exit_code == 2) break;
    }

    free(sections);
    free(patch_buf);
    if (exit_code == 2) return 2;
    return had_reject ? 1 : 0;
}

int utility_cmd_patch(int argc, char **argv) {
    return utility_cmd_patch_ctx(NULL, argc, argv);
}

/* ============================================================================
 * 4. GREP COMMAND (utility_cmd_grep / utility_cmd_grep_ctx — grep/egrep/fgrep)
 * ========================================================================== */

typedef struct {
    int                 is_fixed;
    int                 is_empty;
    utility_slice_t     lit_slice;
    utility_regex_t     re;
    utility_regex_ctx_t ctx;
} cmd_grep_pat_t;

static void cmd_grep_usage(FILE *out) {
    fprintf(out, "Usage: grep [-E|-F] [-ivncqlHh] [-e PATTERN]... [--] [PATTERN] [FILE...]\n");
}

static int cmd_grep_line_matches(
    cmd_grep_pat_t *pats,
    size_t          pat_count,
    utility_u32_t   re_flags,
    utility_slice_t line,
    int            *out_matched
) {
    size_t k;
    *out_matched = 0;

    for (k = 0U; k < pat_count; k++) {
        int found = 0;
        if (pats[k].is_empty) {
            *out_matched = 1;
            return 1;
        }
        if (pats[k].is_fixed) {
            if (utility_regex_find_literal(line, pats[k].lit_slice, re_flags, 0U,
                                           &found, NULL) != UTILITY_SUCCESS) {
                return 0;
            }
        } else {
            if (utility_regex_search(&pats[k].re, &pats[k].ctx, line, 0U,
                                     &found, NULL, NULL) != UTILITY_SUCCESS) {
                return 0;
            }
        }
        if (found) {
            *out_matched = 1;
            return 1;
        }
    }
    return 1;
}

typedef struct {
    int             invert;
    int             show_linenum;
    int             count_only;
    int             quiet;
    int             list_files;
    int             show_filename;
    utility_u32_t   re_flags;
    size_t          max_bytes;
    int             use_color;
    utility_ui_theme_t theme;
    cmd_grep_pat_t *pats;
    size_t          pat_count;
} cmd_grep_run_t;

static int cmd_grep_emit_line(
    const cmd_grep_run_t *run,
    const char           *disp_name,
    size_t                line_no,
    const char           *line_ptr,
    size_t                line_len
) {
    const char *c_cyan   = run->use_color ? run->theme.color_accent : "";
    const char *c_gold   = run->use_color ? run->theme.color_gold   : "";
    const char *c_silver = run->use_color ? run->theme.color_silver : "";
    const char *c_reset  = run->use_color ? run->theme.color_reset  : "";

    if (run->show_filename) {
        fprintf(stdout, "%s%s%s%s:%s", c_cyan, disp_name, c_reset, c_silver, c_reset);
    }
    if (run->show_linenum) {
        fprintf(stdout, "%s%lu%s%s:%s", c_gold, (unsigned long)line_no, c_reset, c_silver, c_reset);
    }
    if (line_len > 0U) {
        if (fwrite(line_ptr, 1U, line_len, stdout) != line_len) return 0;
    }
    if (fputc('\n', stdout) == EOF) return 0;
    return 1;
}

/*
 * Stream FILE* using fread() chunks into a bounded growable line buffer.
 * Never uses fgets() or strlen(): preserves embedded NUL bytes, arbitrary line
 * lengths up to max_bytes, and final lines lacking a trailing '\n'.
 */
static int cmd_grep_stream_fp(
    const cmd_grep_run_t *run,
    FILE                 *fp,
    const char           *disp_name,
    int                  *out_matched_any,
    int                  *out_short_circuit
) {
    unsigned char chunk[CMD_GREP_CHUNK_SZ];
    char *lbuf = NULL;
    size_t lcap = 4096U;
    size_t llen = 0U;
    size_t line_no = 0U;
    size_t match_count = 0U;
    int file_matched = 0;
    int ok = 1;

    *out_short_circuit = 0;
    if (lcap > run->max_bytes + 1U) lcap = run->max_bytes + 1U;
    if (lcap < 64U) lcap = 64U;
    lbuf = (char *)malloc(lcap);
    if (!lbuf) return 0;

    for (;;) {
        size_t got = fread(chunk, 1U, sizeof(chunk), fp);
        size_t off = 0U;

        while (off < got) {
            const unsigned char *nl = (const unsigned char *)memchr(chunk + off, '\n', got - off);
            size_t seg_len = nl ? (size_t)(nl - (chunk + off)) : (got - off);

            if (llen + seg_len > run->max_bytes) {
                fprintf(stderr, "grep: line exceeds maximum byte limit (%lu bytes)\n",
                        (unsigned long)run->max_bytes);
                ok = 0;
                goto stream_done;
            }
            if (llen + seg_len + 1U > lcap) {
                size_t new_cap = lcap;
                char *nb;
                while (new_cap < llen + seg_len + 1U) {
                    if (new_cap <= (run->max_bytes + 1U) / 2U) {
                        new_cap *= 2U;
                    } else {
                        new_cap = run->max_bytes + 1U;
                        break;
                    }
                }
                nb = (char *)realloc(lbuf, new_cap);
                if (!nb) {
                    ok = 0;
                    goto stream_done;
                }
                lbuf = nb;
                lcap = new_cap;
            }
            if (seg_len > 0U) {
                memcpy(lbuf + llen, chunk + off, seg_len);
                llen += seg_len;
            }

            if (nl) {
                utility_slice_t line_slice;
                int matched = 0;
                line_no++;
                line_slice.data = lbuf;
                line_slice.len  = llen;
                if (!cmd_grep_line_matches(run->pats, run->pat_count, run->re_flags,
                                           line_slice, &matched)) {
                    fprintf(stderr, "grep: regex step budget exceeded\n");
                    ok = 0;
                    goto stream_done;
                }
                if (run->invert) matched = matched ? 0 : 1;
                if (matched) {
                    file_matched = 1;
                    *out_matched_any = 1;
                    match_count++;
                    if (run->quiet) {
                        *out_short_circuit = 1;
                        goto stream_done;
                    }
                    if (run->list_files) {
                        fprintf(stdout, "%s\n", disp_name);
                        goto stream_done;
                    }
                    if (!run->count_only) {
                        if (!cmd_grep_emit_line(run, disp_name, line_no, lbuf, llen)) {
                            ok = 0;
                            goto stream_done;
                        }
                    }
                }
                llen = 0U;
                off += seg_len + 1U;
            } else {
                off += seg_len;
            }
        }

        if (got < sizeof(chunk)) {
            if (ferror(fp)) {
                ok = 0;
                goto stream_done;
            }
            break;
        }
    }

    /* Final line without trailing '\n'. */
    if (llen > 0U) {
        utility_slice_t line_slice;
        int matched = 0;
        line_no++;
        line_slice.data = lbuf;
        line_slice.len  = llen;
        if (!cmd_grep_line_matches(run->pats, run->pat_count, run->re_flags,
                                   line_slice, &matched)) {
            fprintf(stderr, "grep: regex step budget exceeded\n");
            ok = 0;
            goto stream_done;
        }
        if (run->invert) matched = matched ? 0 : 1;
        if (matched) {
            file_matched = 1;
            *out_matched_any = 1;
            match_count++;
            if (run->quiet) {
                *out_short_circuit = 1;
                goto stream_done;
            }
            if (run->list_files) {
                fprintf(stdout, "%s\n", disp_name);
                goto stream_done;
            }
            if (!run->count_only) {
                if (!cmd_grep_emit_line(run, disp_name, line_no, lbuf, llen)) {
                    ok = 0;
                    goto stream_done;
                }
            }
        }
    }

    if (run->count_only && !run->quiet && !run->list_files) {
        if (run->show_filename) {
            fprintf(stdout, "%s:%lu\n", disp_name, (unsigned long)match_count);
        } else {
            fprintf(stdout, "%lu\n", (unsigned long)match_count);
        }
    }

    (void)file_matched;

stream_done:
    free(lbuf);
    return ok;
}

int utility_cmd_grep_ctx(
    const utility_nullmatter_ctx_t *ctx,
    int                             argc,
    char                          **argv
) {
    const char *prog = (argc > 0 && argv && argv[0]) ? cmd_basename(argv[0]) : "grep";
    int mode_ere = (strcmp(prog, "egrep") == 0) ? 1 : 0;
    int mode_fixed = (strcmp(prog, "fgrep") == 0) ? 1 : 0;
    int icase = 0;
    int invert = 0;
    int show_linenum = 0;
    int count_only = 0;
    int quiet = 0;
    int list_files = 0;
    int force_H = 0;
    int force_h = 0;
    const char *raw_pats[CMD_GREP_MAX_PATS];
    size_t raw_pat_count = 0U;
    const char **files = NULL;
    size_t file_count = 0U;
    int end_opts = 0;
    int i;
    size_t k;
    utility_arena_t pat_arena;
    utility_arena_t scratch_arena;
    cmd_grep_pat_t *pats = NULL;
    cmd_grep_run_t run;
    int matched_any = 0;
    int had_error = 0;
    int short_circuit = 0;
    int exit_code = 2;

    files = (const char **)calloc((size_t)(argc + 1), sizeof(const char *));
    if (!files) return 2;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!end_opts && strcmp(a, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && a[0] == '-' && a[1] != '\0') {
            if (strcmp(a, "--help") == 0) {
                cmd_grep_usage(stdout);
                free(files);
                return 0;
            } else if (strcmp(a, "-e") == 0) {
                if (i + 1 >= argc) {
                    fprintf(stderr, "grep: option -e requires a pattern\n");
                    free(files);
                    return 2;
                }
                if (raw_pat_count >= CMD_GREP_MAX_PATS) {
                    fprintf(stderr, "grep: too many -e patterns\n");
                    free(files);
                    return 2;
                }
                raw_pats[raw_pat_count++] = argv[++i];
            } else {
                const char *p = a + 1;
                while (*p != '\0') {
                    if (*p == 'E') {
                        mode_ere = 1;
                        mode_fixed = 0;
                    } else if (*p == 'F') {
                        mode_fixed = 1;
                        mode_ere = 0;
                    } else if (*p == 'i') {
                        icase = 1;
                    } else if (*p == 'v') {
                        invert = 1;
                    } else if (*p == 'n') {
                        show_linenum = 1;
                    } else if (*p == 'c') {
                        count_only = 1;
                    } else if (*p == 'q') {
                        quiet = 1;
                    } else if (*p == 'l') {
                        list_files = 1;
                    } else if (*p == 'H') {
                        force_H = 1;
                        force_h = 0;
                    } else if (*p == 'h') {
                        force_h = 1;
                        force_H = 0;
                    } else if (*p == 'e') {
                        if (raw_pat_count >= CMD_GREP_MAX_PATS) {
                            fprintf(stderr, "grep: too many -e patterns\n");
                            free(files);
                            return 2;
                        }
                        if (p[1] != '\0') {
                            raw_pats[raw_pat_count++] = p + 1;
                            break;
                        }
                        if (i + 1 >= argc) {
                            fprintf(stderr, "grep: option -e requires a pattern\n");
                            free(files);
                            return 2;
                        }
                        raw_pats[raw_pat_count++] = argv[++i];
                        break;
                    } else {
                        fprintf(stderr, "grep: unknown option '-%c'\n", *p);
                        free(files);
                        return 2;
                    }
                    p++;
                }
            }
        } else {
            if (raw_pat_count == 0U) {
                raw_pats[raw_pat_count++] = a;
            } else {
                files[file_count++] = a;
            }
        }
    }

    if (raw_pat_count == 0U) {
        cmd_grep_usage(stderr);
        free(files);
        return 2;
    }

    memset(&pat_arena, 0, sizeof(pat_arena));
    memset(&scratch_arena, 0, sizeof(scratch_arena));
    if (utility_arena_init_heap(&pat_arena, 16384U, 8U * 1024U * 1024U) != UTILITY_SUCCESS ||
        utility_arena_init_heap(&scratch_arena, 32768U, 16U * 1024U * 1024U) != UTILITY_SUCCESS) {
        utility_arena_destroy(&pat_arena);
        utility_arena_destroy(&scratch_arena);
        free(files);
        return 2;
    }

    pats = (cmd_grep_pat_t *)calloc(raw_pat_count, sizeof(cmd_grep_pat_t));
    if (!pats) {
        utility_arena_destroy(&pat_arena);
        utility_arena_destroy(&scratch_arena);
        free(files);
        return 2;
    }

    memset(&run, 0, sizeof(run));
    run.invert        = invert;
    run.show_linenum  = show_linenum;
    run.count_only    = count_only;
    run.quiet         = quiet;
    run.list_files    = list_files;
    run.show_filename = force_H ? 1 : (force_h ? 0 : ((file_count > 1U) ? 1 : 0));
    run.re_flags      = UTILITY_REGEX_NOSUB | (icase ? UTILITY_REGEX_ICASE : UTILITY_REGEX_NONE);
    run.max_bytes     = cmd_effective_max_bytes(ctx);
    run.use_color     = utility_ui_use_color(stdout);
    utility_ui_theme_arch_utils(&run.theme);
    run.pats          = pats;
    run.pat_count     = raw_pat_count;

    for (k = 0U; k < raw_pat_count; k++) {
        utility_slice_t raw_s = utility_slice_from_cstr(raw_pats[k]);
        utility_diag_t diag;
        utility_error_t rc;

        utility_diag_clear(&diag);
        if (raw_s.len == 0U) {
            pats[k].is_empty = 1;
            continue;
        }
        if (mode_fixed) {
            pats[k].is_fixed  = 1;
            pats[k].lit_slice = raw_s;
            continue;
        }

        if (!mode_ere) {
            utility_slice_t ere_s = utility_slice_empty();
            rc = utility_regex_bre_to_ere(raw_s, &pat_arena, &ere_s, &diag);
            if (rc != UTILITY_SUCCESS) {
                fprintf(stderr, "grep: %s (code %d)\n",
                        diag.msg ? diag.msg : "invalid BRE pattern", (int)rc);
                goto grep_cleanup;
            }
            raw_s = ere_s;
        }

        rc = utility_regex_compile(&pats[k].re, raw_s, run.re_flags, &pat_arena, &diag);
        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "grep: %s (code %d)\n",
                    diag.msg ? diag.msg : "invalid regex pattern", (int)rc);
            goto grep_cleanup;
        }
        rc = utility_regex_ctx_init(&pats[k].ctx, &pats[k].re, &scratch_arena, 0U);
        if (rc != UTILITY_SUCCESS) {
            fprintf(stderr, "grep: failed to initialize Pike VM context (code %d)\n", (int)rc);
            goto grep_cleanup;
        }
    }

    if (file_count == 0U) {
        if (!cmd_grep_stream_fp(&run, stdin, "(standard input)", &matched_any, &short_circuit)) {
            had_error = 1;
        }
    } else {
        for (k = 0U; k < file_count; k++) {
            const char *fname = files[k];
            if (strcmp(fname, "-") == 0) {
                if (!cmd_grep_stream_fp(&run, stdin, "(standard input)", &matched_any, &short_circuit)) {
                    had_error = 1;
                }
            } else {
                char io_path[CMD_PATH_CAP];
                FILE *fp;
                if (!cmd_resolve_io_path(ctx, fname, 0, io_path, sizeof(io_path))) {
                    fprintf(stderr, "grep: invalid or confined path '%s'\n", fname);
                    had_error = 1;
                    continue;
                }
                fp = fopen(io_path, "rb");
                if (!fp) {
                    fprintf(stderr, "grep: %s: cannot open file\n", fname);
                    had_error = 1;
                    continue;
                }
                if (!cmd_grep_stream_fp(&run, fp, fname, &matched_any, &short_circuit)) {
                    had_error = 1;
                }
                fclose(fp);
            }
            if (short_circuit) {
                exit_code = 0;
                goto grep_cleanup;
            }
        }
    }

    if (short_circuit) {
        exit_code = 0;
    } else if (had_error) {
        exit_code = 2;
    } else {
        exit_code = matched_any ? 0 : 1;
    }

grep_cleanup:
    free(pats);
    utility_arena_destroy(&scratch_arena);
    utility_arena_destroy(&pat_arena);
    free(files);
    return exit_code;
}

int utility_cmd_grep(int argc, char **argv) {
    return utility_cmd_grep_ctx(NULL, argc, argv);
}

/* ============================================================================
 * 5. EXPR COMMAND (utility_cmd_expr / utility_cmd_expr_ctx)
 * ========================================================================== */

static void cmd_expr_usage(FILE *out) {
    fprintf(out, "Usage: expr [--checked64|--wrap32|--u64] [--] <expression...>\n");
}

static int cmd_expr_is_unsupported_string_op(const char *tok) {
    if (!tok) return 0;
    if (strcmp(tok, ":") == 0) return 1;
    if (strcmp(tok, "match") == 0) return 1;
    if (strcmp(tok, "substr") == 0) return 1;
    if (strcmp(tok, "index") == 0) return 1;
    if (strcmp(tok, "length") == 0) return 1;
    return 0;
}

int utility_cmd_expr_ctx(
    const utility_nullmatter_ctx_t *ctx,
    int                             argc,
    char                          **argv
) {
    size_t max_bytes = cmd_effective_max_bytes(ctx);
    utility_expr_cfg_t cfg = utility_expr_cfg_default();
    utility_expr_result_t res;
    utility_diag_t diag;
    int first_expr = 1;
    int i;
    size_t total_len = 0U;
    char *joined = NULL;
    size_t pos = 0U;
    utility_slice_t expr_slice;
    utility_error_t rc;
    char out_num[32];
    int is_zero = 0;

    while (first_expr < argc) {
        const char *a = argv[first_expr];
        if (strcmp(a, "--") == 0) {
            first_expr++;
            break;
        } else if (strcmp(a, "--help") == 0) {
            cmd_expr_usage(stdout);
            return 0;
        } else if (strcmp(a, "--checked64") == 0) {
            cfg.mode = UTILITY_EXPR_CHECKED64;
            first_expr++;
        } else if (strcmp(a, "--wrap32") == 0) {
            cfg.mode = UTILITY_EXPR_WRAP32;
            first_expr++;
        } else if (strcmp(a, "--u64") == 0) {
            cfg.mode = UTILITY_EXPR_WRAP64_UNSIGNED;
            first_expr++;
        } else if (a[0] == '-' && a[1] == '-') {
            fprintf(stderr, "expr: unknown option '%s'\n", a);
            return 2;
        } else {
            break;
        }
    }

    if (first_expr >= argc) {
        fprintf(stderr, "expr: missing operand\n");
        return 2;
    }

    for (i = first_expr; i < argc; i++) {
        size_t tlen;
        if (cmd_expr_is_unsupported_string_op(argv[i])) {
            fprintf(stderr, "expr: unsupported string operator '%s' (integer arithmetic only)\n", argv[i]);
            return 2;
        }
        tlen = strlen(argv[i]);
        if (tlen > max_bytes || total_len + tlen + 1U > max_bytes) {
            fprintf(stderr, "expr: expression exceeds size limit\n");
            return 2;
        }
        total_len += tlen + 1U;
    }

    joined = (char *)malloc(total_len + 1U);
    if (!joined) {
        fprintf(stderr, "expr: out of memory\n");
        return 2;
    }
    for (i = first_expr; i < argc; i++) {
        size_t tlen = strlen(argv[i]);
        if (i > first_expr) {
            joined[pos++] = ' ';
        }
        memcpy(joined + pos, argv[i], tlen);
        pos += tlen;
    }
    joined[pos] = '\0';

    expr_slice.data = joined;
    expr_slice.len  = pos;
    memset(&res, 0, sizeof(res));
    utility_diag_clear(&diag);

    rc = utility_expr_eval(expr_slice, &cfg, &res, &diag);
    free(joined);

    if (rc != UTILITY_SUCCESS) {
        fprintf(stderr, "expr: %s (code %d)\n",
                diag.msg ? diag.msg : "evaluation error", (int)rc);
        return 2;
    }

    if (cfg.mode == UTILITY_EXPR_WRAP64_UNSIGNED) {
        cmd_format_u64(res.u64, out_num, sizeof(out_num));
        is_zero = (res.u64 == (utility_u64_t)0U) ? 1 : 0;
    } else if (cfg.mode == UTILITY_EXPR_WRAP32) {
        /* Base rc=0/1 strictly on the final wrapped 32-bit value. */
        utility_u32_t w32 = (utility_u32_t)(res.u64 & (utility_u64_t)0xFFFFFFFFUL);
        cmd_format_i64(res.i64, out_num, sizeof(out_num));
        is_zero = (w32 == (utility_u32_t)0U) ? 1 : 0;
    } else {
        cmd_format_i64(res.i64, out_num, sizeof(out_num));
        is_zero = (res.i64 == (utility_i64_t)0) ? 1 : 0;
    }

    printf("%s\n", out_num);
    return is_zero ? 1 : 0;
}

int utility_cmd_expr(int argc, char **argv) {
    return utility_cmd_expr_ctx(NULL, argc, argv);
}
