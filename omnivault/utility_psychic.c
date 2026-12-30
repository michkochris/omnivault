#define _POSIX_C_SOURCE 200809L
/******************************************************************************
- Filename:    utility_psychic.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Layer 0 Pure ANSI C89 Tri-Distro Root, Usr-Merge, Dynamic
               Linker & Pure-C89 ELF32/ELF64 Integrity Engine ("doctor"),
               with crash-safe atomic symlink swaps, physical-parent relative
               math, (st_dev, st_ino) self-loop protection, recursive
               EISDIR-safe --merge-split, read-only pkgdeps.bin Provides hints,
               --check-db manifest verification, and modernized legacy runepkg
               multi-arch/prophecy compatibility.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>

#include "utility_psychic.h"
#include "utility_config.h"
#include "utility_tri_pkg.h"
#include "utility_resolver.h"

/* ============================================================================
 * Internal Constants & Pure-ASCII Helpers (No ctype, No snprintf)
 * ========================================================================== */

#define PSY_PATH_MAX        1024U
#define PSY_MAX_SEGS          64U
#define PSY_SEG_MAX          128U
#define PSY_MAX_SYMLINK_HOPS  32U
#define PSY_MAX_RECUR_DEPTH   32U
#define PSY_MAX_PHDRS        256U
#define PSY_MAX_LOADS         64U
#define PSY_MAX_NEEDED        64U
#define PSY_MAX_SEARCH_DIRS   32U
#define PSY_MAX_SONAME_CANDS 512U
#define PSY_MAX_VISITED_DIRS  64U
#define PSY_DYN_MAX_BYTES   65536U
#define PSY_STRTAB_MAX_BYTES (2U * 1024U * 1024U)

/* ELF Constants (Pure C89, zero <elf.h> host coupling) */
#define PSY_ELFCLASS32   1U
#define PSY_ELFCLASS64   2U
#define PSY_ELFDATA2LSB  1U
#define PSY_ELFDATA2MSB  2U
#define PSY_ET_EXEC      2U
#define PSY_ET_DYN       3U
#define PSY_PT_LOAD      1U
#define PSY_PT_DYNAMIC   2U
#define PSY_PT_INTERP    3U
#define PSY_DT_NULL      0U
#define PSY_DT_NEEDED    1U
#define PSY_DT_STRTAB    5U
#define PSY_DT_STRSZ    10U
#define PSY_DT_SONAME   14U
#define PSY_DT_RPATH    15U
#define PSY_DT_RUNPATH  29U

#define PSY_EM_386        3U
#define PSY_EM_ARM       40U
#define PSY_EM_X86_64    62U
#define PSY_EM_AARCH64  183U
#define PSY_EM_RISCV    243U

#define PSY_ELF_NOT_ELF   1
#define PSY_ELF_OK        0
#define PSY_ELF_MALFORMED -1

static int psy_is_space(unsigned char c) {
    return (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f');
}

static char psy_to_lower(unsigned char c) {
    if (c >= 'A' && c <= 'Z') {
        return (char)(c + ('a' - 'A'));
    }
    return (char)c;
}

static int psy_strcasecmp_ascii(const char *a, const char *b) {
    if (!a || !b) {
        return (a == b) ? 0 : (a ? 1 : -1);
    }
    while (*a != '\0' && *b != '\0') {
        char ca = psy_to_lower((unsigned char)*a);
        char cb = psy_to_lower((unsigned char)*b);
        if (ca != cb) {
            return ((unsigned char)ca < (unsigned char)cb) ? -1 : 1;
        }
        a++;
        b++;
    }
    if (*a == *b) {
        return 0;
    }
    return (*a == '\0') ? -1 : 1;
}

static int psy_copy_str(char *dst, size_t dst_sz, const char *src) {
    size_t len;
    if (!dst || dst_sz == 0U || !src) {
        return -1;
    }
    len = strlen(src);
    if (len >= dst_sz) {
        return -1;
    }
    memcpy(dst, src, len + 1U);
    return 0;
}

static int psy_append_str(char *dst, size_t dst_sz, const char *src) {
    size_t cur;
    size_t add;
    if (!dst || dst_sz == 0U || !src) {
        return -1;
    }
    cur = strlen(dst);
    add = strlen(src);
    if (cur >= dst_sz || add >= dst_sz - cur) {
        return -1;
    }
    memcpy(dst + cur, src, add + 1U);
    return 0;
}

static int psy_join2(char *out, size_t out_sz, const char *a, const char *b) {
    size_t alen;
    size_t blen;
    int need_slash;

    if (!out || out_sz == 0U || !a || !b) {
        return -1;
    }
    alen = strlen(a);
    while (alen > 1U && a[alen - 1U] == '/') {
        alen--;
    }
    while (*b == '/') {
        b++;
    }
    blen = strlen(b);

    if (alen == 0U) {
        if (blen + 1U > out_sz) {
            return -1;
        }
        memcpy(out, b, blen + 1U);
        return 0;
    }
    if (blen == 0U) {
        if (alen + 1U > out_sz) {
            return -1;
        }
        memcpy(out, a, alen);
        out[alen] = '\0';
        return 0;
    }
    need_slash = (a[alen - 1U] == '/') ? 0 : 1;
    if (alen + (size_t)need_slash + blen + 1U > out_sz) {
        return -1;
    }
    memcpy(out, a, alen);
    if (need_slash) {
        out[alen] = '/';
        memcpy(out + alen + 1U, b, blen + 1U);
    } else {
        memcpy(out + alen, b, blen + 1U);
    }
    return 0;
}

static int psy_join3(char *out, size_t out_sz, const char *a, const char *b, const char *c) {
    char tmp[PSY_PATH_MAX];
    if (psy_join2(tmp, sizeof(tmp), a, b) != 0) {
        return -1;
    }
    return psy_join2(out, out_sz, tmp, c);
}

static char *psy_dup_range(const char *start, size_t len) {
    char *out;
    if (!start) {
        return NULL;
    }
    out = (char *)malloc(len + 1U);
    if (!out) {
        return NULL;
    }
    if (len > 0U) {
        memcpy(out, start, len);
    }
    out[len] = '\0';
    return out;
}

static char *psy_strdup(const char *s) {
    if (!s) {
        return NULL;
    }
    return psy_dup_range(s, strlen(s));
}

static void psy_dirname_rel(const char *rel_path, char *out_dir, size_t out_sz) {
    const char *sl;
    size_t len;
    if (!out_dir || out_sz == 0U) {
        return;
    }
    out_dir[0] = '\0';
    if (!rel_path || rel_path[0] == '\0') {
        return;
    }
    sl = strrchr(rel_path, '/');
    if (!sl) {
        return;
    }
    len = (size_t)(sl - rel_path);
    if (len >= out_sz) {
        len = out_sz - 1U;
    }
    memcpy(out_dir, rel_path, len);
    out_dir[len] = '\0';
}

static int psy_mkdir_p(const char *path, mode_t mode) {
    char buf[PSY_PATH_MAX];
    size_t i;
    size_t len;
    struct stat st;

    if (!path || path[0] == '\0') {
        return -1;
    }
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        return 0;
    }
    if (psy_copy_str(buf, sizeof(buf), path) != 0) {
        return -1;
    }
    len = strlen(buf);
    while (len > 1U && buf[len - 1U] == '/') {
        buf[--len] = '\0';
    }
    for (i = 1U; i < len; i++) {
        if (buf[i] == '/') {
            buf[i] = '\0';
            if (mkdir(buf, mode) != 0 && errno != EEXIST) {
                return -1;
            }
            buf[i] = '/';
        }
    }
    if (mkdir(buf, mode) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

static uint32_t psy_rd_le32(const unsigned char *p) {
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint16_t psy_elf_rd16(const unsigned char *p, unsigned char ei_data) {
    if (ei_data == PSY_ELFDATA2MSB) {
        return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
    }
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t psy_elf_rd32(const unsigned char *p, unsigned char ei_data) {
    if (ei_data == PSY_ELFDATA2MSB) {
        return ((uint32_t)p[0] << 24) |
               ((uint32_t)p[1] << 16) |
               ((uint32_t)p[2] << 8) |
               ((uint32_t)p[3]);
    }
    return psy_rd_le32(p);
}

static uint64_t psy_elf_rd64(const unsigned char *p, unsigned char ei_data) {
    if (ei_data == PSY_ELFDATA2MSB) {
        return ((uint64_t)psy_elf_rd32(p, ei_data) << 32) |
               (uint64_t)psy_elf_rd32(p + 4, ei_data);
    }
    return (uint64_t)psy_elf_rd32(p, ei_data) |
           ((uint64_t)psy_elf_rd32(p + 4, ei_data) << 32);
}

/* ============================================================================
 * White-Hat Doctor Context & Output Formatting (Blue/Cyan/White/Gold/Silver)
 * ========================================================================== */

typedef struct {
    char                      root[PSY_PATH_MAX];
    uint32_t                  distro_id;
    uint32_t                  flags;
    uint32_t                  max_entries;
    uint32_t                  entries_visited;
    int                       is_live_root;
    int                       want_fix;
    int                       want_merge_split;
    int                       quiet;
    int                       use_color;
    utility_ui_theme_t        theme;
    utility_tri_cfg_t         cfg;
    utility_psychic_report_t *rep;
    utility_pkgdeps_store_t   deps_store;
    int                       deps_store_tried;
    int                       deps_store_open;
} psy_ctx_t;

static void psy_emit_tag(
    const psy_ctx_t *ctx,
    FILE *stream,
    const char *color,
    const char *tag,
    const char *lhs,
    const char *rhs
) {
    const char *c_on;
    const char *c_w;
    const char *c_s;
    const char *c_rst;

    if (!ctx || ctx->quiet || !stream) {
        return;
    }
    c_on  = (ctx->use_color && color) ? color : "";
    c_w   = ctx->use_color ? ctx->theme.color_text : "";
    c_s   = ctx->use_color ? ctx->theme.color_silver : "";
    c_rst = ctx->use_color ? ctx->theme.color_reset : "";

    if (rhs && rhs[0] != '\0') {
        fprintf(stream, "  %s[%s]%s %s%s%s -> %s%s%s\n",
                c_on, tag, c_rst, c_w, lhs ? lhs : "", c_rst, c_s, rhs, c_rst);
    } else {
        fprintf(stream, "  %s[%s]%s %s%s%s\n",
                c_on, tag, c_rst, c_w, lhs ? lhs : "", c_rst);
    }
}

/* ============================================================================
 * Atomic Symlink Swap (Crash-Safe symlink + rename; NEVER unlink-then-symlink)
 * ========================================================================== */

static unsigned long g_psy_tmp_seq = 0UL;

static int psy_atomic_symlink(const char *rel_target, const char *dest_path) {
    char tmp_path[PSY_PATH_MAX + 64U];
    char suffix[48];
    struct stat st;
    int attempt;

    if (!rel_target || rel_target[0] == '\0' || !dest_path || dest_path[0] == '\0') {
        return -1;
    }

    /* POSIX safety: NEVER attempt rename(symlink, existing_dir) -> EISDIR */
    if (lstat(dest_path, &st) == 0 && S_ISDIR(st.st_mode)) {
        errno = EISDIR;
        return -1;
    }

    for (attempt = 0; attempt < 4; attempt++) {
        g_psy_tmp_seq++;
        sprintf(suffix, ".psychic.tmp.%lu.%lu", (unsigned long)getpid(), g_psy_tmp_seq);
        if (psy_copy_str(tmp_path, sizeof(tmp_path), dest_path) != 0 ||
            psy_append_str(tmp_path, sizeof(tmp_path), suffix) != 0) {
            return -1;
        }
        if (symlink(rel_target, tmp_path) == 0) {
            if (rename(tmp_path, dest_path) == 0) {
                return 0;
            }
            (void)unlink(tmp_path);
            return -1;
        }
        if (errno != EEXIST) {
            return -1;
        }
        if (lstat(tmp_path, &st) == 0 && S_ISLNK(st.st_mode)) {
            (void)unlink(tmp_path);
        }
    }
    return -1;
}

/* ============================================================================
 * Confined In-Root Virtual Path Resolver & Physical-Parent Relative Math
 * ========================================================================== */

typedef struct {
    char phys_rel[PSY_PATH_MAX];   /* normalized relative path inside <ROOT> */
    char host_path[PSY_PATH_MAX];  /* <ROOT>/<phys_rel>                      */
    int  exists;
    int  escaped;
    int  looped;
    int  saw_abs_link;
} psy_resolved_t;

static int psy_split_rel_segs(const char *path, char segs[PSY_MAX_SEGS][PSY_SEG_MAX], size_t *out_count) {
    const char *p = path;
    size_t count = 0U;

    if (!out_count) {
        return -1;
    }
    *out_count = 0U;
    if (!path) {
        return 0;
    }
    while (*p != '\0') {
        const char *start;
        size_t len;
        while (*p == '/') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        start = p;
        while (*p != '\0' && *p != '/') {
            p++;
        }
        len = (size_t)(p - start);
        if (len == 1U && start[0] == '.') {
            continue;
        }
        if (count >= PSY_MAX_SEGS || len >= PSY_SEG_MAX) {
            return -1;
        }
        memcpy(segs[count], start, len);
        segs[count][len] = '\0';
        count++;
    }
    *out_count = count;
    return 0;
}

static int psy_build_rel_from_segs(
    char segs[PSY_MAX_SEGS][PSY_SEG_MAX],
    size_t count,
    char *out_rel,
    size_t out_sz
) {
    size_t i;
    if (!out_rel || out_sz == 0U) {
        return -1;
    }
    out_rel[0] = '\0';
    for (i = 0U; i < count; i++) {
        if (i > 0U && psy_append_str(out_rel, out_sz, "/") != 0) {
            return -1;
        }
        if (psy_append_str(out_rel, out_sz, segs[i]) != 0) {
            return -1;
        }
    }
    return 0;
}

/*
 * Resolve rel_path strictly inside root_dir without ever leaving <ROOT>.
 * If follow_final == 0, resolves all parent symlinks but leaves final component
 * unfollowed (ideal for inspecting a link itself and its physical parent dir).
 */
static int psy_resolve_in_root(
    const char *root_dir,
    const char *rel_path,
    int follow_final,
    psy_resolved_t *out
) {
    char stack_segs[PSY_MAX_SEGS][PSY_SEG_MAX];
    size_t stack_len = 0U;
    char queue_segs[PSY_MAX_SEGS * 2U][PSY_SEG_MAX];
    size_t q_head = 0U;
    size_t q_tail = 0U;
    char init_segs[PSY_MAX_SEGS][PSY_SEG_MAX];
    size_t init_cnt = 0U;
    size_t i;
    unsigned int hops = 0U;

    if (!root_dir || !rel_path || !out) {
        return -1;
    }
    memset(out, 0, sizeof(*out));

    if (psy_split_rel_segs(rel_path, init_segs, &init_cnt) != 0) {
        return -1;
    }
    for (i = 0U; i < init_cnt; i++) {
        if (q_tail >= PSY_MAX_SEGS * 2U) {
            return -1;
        }
        memcpy(queue_segs[q_tail], init_segs[i], PSY_SEG_MAX);
        q_tail++;
    }

    while (q_head < q_tail) {
        char cur[PSY_SEG_MAX];
        char cand_rel[PSY_PATH_MAX];
        char cand_host[PSY_PATH_MAX];
        struct stat st;
        int is_last;

        memcpy(cur, queue_segs[q_head], PSY_SEG_MAX);
        q_head++;
        is_last = (q_head == q_tail) ? 1 : 0;

        if (strcmp(cur, ".") == 0) {
            continue;
        }
        if (strcmp(cur, "..") == 0) {
            if (stack_len == 0U) {
                out->escaped = 1;
                return -1;
            }
            stack_len--;
            continue;
        }
        if (stack_len >= PSY_MAX_SEGS) {
            return -1;
        }
        memcpy(stack_segs[stack_len], cur, PSY_SEG_MAX);
        stack_len++;

        if (psy_build_rel_from_segs(stack_segs, stack_len, cand_rel, sizeof(cand_rel)) != 0 ||
            psy_join2(cand_host, sizeof(cand_host), root_dir, cand_rel) != 0) {
            return -1;
        }

        if (lstat(cand_host, &st) != 0) {
            /* Missing component; consume remaining segments lexically to check for '..' escape */
            continue;
        }

        if (S_ISLNK(st.st_mode) && (!is_last || follow_final)) {
            char lnk_buf[PSY_PATH_MAX];
            ssize_t lnk_len;
            char tgt_segs[PSY_MAX_SEGS][PSY_SEG_MAX];
            size_t tgt_cnt = 0U;
            size_t rem_cnt;
            char new_q[PSY_MAX_SEGS * 2U][PSY_SEG_MAX];
            size_t nq = 0U;

            hops++;
            if (hops > PSY_MAX_SYMLINK_HOPS) {
                out->looped = 1;
                return -1;
            }
            lnk_len = readlink(cand_host, lnk_buf, sizeof(lnk_buf) - 1U);
            if (lnk_len < 0) {
                return -1;
            }
            lnk_buf[(size_t)lnk_len] = '\0';

            if (lnk_buf[0] == '/') {
                out->saw_abs_link = 1;
                stack_len = 0U;
            } else {
                stack_len--;
            }

            if (psy_split_rel_segs(lnk_buf, tgt_segs, &tgt_cnt) != 0) {
                return -1;
            }
            rem_cnt = q_tail - q_head;
            if (tgt_cnt + rem_cnt > PSY_MAX_SEGS * 2U) {
                return -1;
            }
            for (i = 0U; i < tgt_cnt; i++) {
                memcpy(new_q[nq++], tgt_segs[i], PSY_SEG_MAX);
            }
            for (i = q_head; i < q_tail; i++) {
                memcpy(new_q[nq++], queue_segs[i], PSY_SEG_MAX);
            }
            for (i = 0U; i < nq; i++) {
                memcpy(queue_segs[i], new_q[i], PSY_SEG_MAX);
            }
            q_head = 0U;
            q_tail = nq;
        }
    }

    if (psy_build_rel_from_segs(stack_segs, stack_len, out->phys_rel, sizeof(out->phys_rel)) != 0 ||
        psy_join2(out->host_path, sizeof(out->host_path), root_dir, out->phys_rel) != 0) {
        return -1;
    }

    {
        struct stat final_st;
        if (lstat(out->host_path, &final_st) == 0) {
            out->exists = 1;
        }
    }
    return 0;
}

/*
 * Compute canonical relative symlink target from resolved physical parent
 * directory `from_dir_rel` inside <ROOT> to resolved target `to_path_rel`.
 * Example:
 *   from_dir_rel = "usr/lib64"
 *   to_path_rel  = "usr/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2"
 *   out_rel      = "../lib/x86_64-linux-gnu/ld-linux-x86-64.so.2"
 */
static int psy_compute_rel_path(
    const char *from_dir_rel,
    const char *to_path_rel,
    char *out_rel,
    size_t out_sz
) {
    char from_segs[PSY_MAX_SEGS][PSY_SEG_MAX];
    char to_segs[PSY_MAX_SEGS][PSY_SEG_MAX];
    size_t from_cnt = 0U;
    size_t to_cnt = 0U;
    size_t common = 0U;
    size_t i;
    int first = 1;

    if (!out_rel || out_sz == 0U || !to_path_rel) {
        return -1;
    }
    out_rel[0] = '\0';

    if (psy_split_rel_segs(from_dir_rel ? from_dir_rel : "", from_segs, &from_cnt) != 0 ||
        psy_split_rel_segs(to_path_rel, to_segs, &to_cnt) != 0) {
        return -1;
    }
    while (common < from_cnt && common < to_cnt &&
           strcmp(from_segs[common], to_segs[common]) == 0) {
        common++;
    }

    for (i = common; i < from_cnt; i++) {
        if (!first && psy_append_str(out_rel, out_sz, "/") != 0) {
            return -1;
        }
        if (psy_append_str(out_rel, out_sz, "..") != 0) {
            return -1;
        }
        first = 0;
    }
    for (i = common; i < to_cnt; i++) {
        if (!first && psy_append_str(out_rel, out_sz, "/") != 0) {
            return -1;
        }
        if (psy_append_str(out_rel, out_sz, to_segs[i]) != 0) {
            return -1;
        }
        first = 0;
    }
    if (out_rel[0] == '\0') {
        if (psy_copy_str(out_rel, out_sz, ".") != 0) {
            return -1;
        }
    }
    return 0;
}

/* ============================================================================
 * Tri-Distro Profile Detector (AUTO -> DEB | RPM | ARCH | MUSL)
 * ========================================================================== */

static uint32_t psy_classify_os_id_token(const char *val) {
    if (!val || val[0] == '\0') {
        return UTILITY_PSYCHIC_DISTRO_AUTO;
    }
    if (psy_strcasecmp_ascii(val, "arch") == 0 ||
        psy_strcasecmp_ascii(val, "cachyos") == 0 ||
        psy_strcasecmp_ascii(val, "endeavouros") == 0 ||
        psy_strcasecmp_ascii(val, "manjaro") == 0 ||
        psy_strcasecmp_ascii(val, "artix") == 0) {
        return UTILITY_PSYCHIC_DISTRO_ARCH;
    }
    if (psy_strcasecmp_ascii(val, "fedora") == 0 ||
        psy_strcasecmp_ascii(val, "rhel") == 0 ||
        psy_strcasecmp_ascii(val, "centos") == 0 ||
        psy_strcasecmp_ascii(val, "rocky") == 0 ||
        psy_strcasecmp_ascii(val, "almalinux") == 0 ||
        psy_strcasecmp_ascii(val, "opensuse") == 0 ||
        psy_strcasecmp_ascii(val, "suse") == 0) {
        return UTILITY_PSYCHIC_DISTRO_RPM;
    }
    if (psy_strcasecmp_ascii(val, "debian") == 0 ||
        psy_strcasecmp_ascii(val, "ubuntu") == 0 ||
        psy_strcasecmp_ascii(val, "kali") == 0 ||
        psy_strcasecmp_ascii(val, "raspbian") == 0 ||
        psy_strcasecmp_ascii(val, "linuxmint") == 0 ||
        psy_strcasecmp_ascii(val, "pop") == 0) {
        return UTILITY_PSYCHIC_DISTRO_DEB;
    }
    if (psy_strcasecmp_ascii(val, "alpine") == 0 ||
        psy_strcasecmp_ascii(val, "adelie") == 0 ||
        psy_strcasecmp_ascii(val, "chimera") == 0) {
        return UTILITY_PSYCHIC_DISTRO_MUSL;
    }
    return UTILITY_PSYCHIC_DISTRO_AUTO;
}

static uint32_t psy_probe_os_release(const char *root_dir) {
    const char *rel_paths[2];
    size_t p;
    uint32_t like_hit = UTILITY_PSYCHIC_DISTRO_AUTO;

    rel_paths[0] = "etc/os-release";
    rel_paths[1] = "usr/lib/os-release";

    for (p = 0U; p < 2U; p++) {
        psy_resolved_t res;
        FILE *fp;
        char line[256];
        size_t lines_read = 0U;

        if (psy_resolve_in_root(root_dir, rel_paths[p], 1, &res) != 0 || !res.exists) {
            continue;
        }
        fp = fopen(res.host_path, "r");
        if (!fp) {
            continue;
        }
        while (lines_read < 64U && fgets(line, (int)sizeof(line), fp) != NULL) {
            char *eq;
            char *val;
            size_t vlen;
            lines_read++;
            eq = strchr(line, '=');
            if (!eq) {
                continue;
            }
            *eq = '\0';
            val = eq + 1;
            vlen = strlen(val);
            while (vlen > 0U && psy_is_space((unsigned char)val[vlen - 1U])) {
                val[--vlen] = '\0';
            }
            if (vlen >= 2U && (val[0] == '"' || val[0] == '\'') && val[vlen - 1U] == val[0]) {
                val[vlen - 1U] = '\0';
                val++;
            }
            if (strcmp(line, "ID") == 0) {
                uint32_t d = psy_classify_os_id_token(val);
                if (d != UTILITY_PSYCHIC_DISTRO_AUTO) {
                    fclose(fp);
                    return d;
                }
            } else if (strcmp(line, "ID_LIKE") == 0 && like_hit == UTILITY_PSYCHIC_DISTRO_AUTO) {
                char *tok = val;
                while (*tok != '\0') {
                    char *end;
                    char saved;
                    uint32_t d;
                    while (*tok != '\0' && psy_is_space((unsigned char)*tok)) {
                        tok++;
                    }
                    if (*tok == '\0') {
                        break;
                    }
                    end = tok;
                    while (*end != '\0' && !psy_is_space((unsigned char)*end)) {
                        end++;
                    }
                    saved = *end;
                    *end = '\0';
                    d = psy_classify_os_id_token(tok);
                    *end = saved;
                    if (d != UTILITY_PSYCHIC_DISTRO_AUTO) {
                        like_hit = d;
                        break;
                    }
                    tok = end;
                }
            }
        }
        fclose(fp);
        if (like_hit != UTILITY_PSYCHIC_DISTRO_AUTO) {
            return like_hit;
        }
    }
    return UTILITY_PSYCHIC_DISTRO_AUTO;
}

static int psy_dir_has_prefix(const char *dir_path, const char *prefix) {
    DIR *dp;
    struct dirent *de;
    size_t plen;

    if (!dir_path || !prefix) {
        return 0;
    }
    plen = strlen(prefix);
    dp = opendir(dir_path);
    if (!dp) {
        return 0;
    }
    while ((de = readdir(dp)) != NULL) {
        if (strncmp(de->d_name, prefix, plen) == 0) {
            closedir(dp);
            return 1;
        }
    }
    closedir(dp);
    return 0;
}

static uint32_t psy_detect_distro(const char *root_dir) {
    uint32_t osr;
    char probe[PSY_PATH_MAX];
    struct stat st;

    osr = psy_probe_os_release(root_dir);
    if (osr != UTILITY_PSYCHIC_DISTRO_AUTO) {
        return osr;
    }

    /* Structural fallback: musl loader -> Arch usr/lib64->lib -> Debian multiarch -> RPM usr/lib64 */
    if (psy_join2(probe, sizeof(probe), root_dir, "lib") == 0 && psy_dir_has_prefix(probe, "ld-musl-")) {
        return UTILITY_PSYCHIC_DISTRO_MUSL;
    }
    if (psy_join2(probe, sizeof(probe), root_dir, "usr/lib") == 0 && psy_dir_has_prefix(probe, "ld-musl-")) {
        return UTILITY_PSYCHIC_DISTRO_MUSL;
    }

    if (psy_join2(probe, sizeof(probe), root_dir, "usr/lib64") == 0 &&
        lstat(probe, &st) == 0 && S_ISLNK(st.st_mode)) {
        return UTILITY_PSYCHIC_DISTRO_ARCH;
    }

    {
        const char *deb_probes[6];
        size_t i;
        deb_probes[0] = "usr/lib/x86_64-linux-gnu";
        deb_probes[1] = "usr/lib/aarch64-linux-gnu";
        deb_probes[2] = "usr/lib/riscv64-linux-gnu";
        deb_probes[3] = "usr/lib/i386-linux-gnu";
        deb_probes[4] = "usr/lib/arm-linux-gnueabihf";
        deb_probes[5] = "var/lib/dpkg";
        for (i = 0U; i < 6U; i++) {
            if (psy_join2(probe, sizeof(probe), root_dir, deb_probes[i]) == 0 &&
                lstat(probe, &st) == 0) {
                return UTILITY_PSYCHIC_DISTRO_DEB;
            }
        }
    }

    if ((psy_join2(probe, sizeof(probe), root_dir, "usr/lib64") == 0 &&
         lstat(probe, &st) == 0 && S_ISDIR(st.st_mode)) ||
        (psy_join2(probe, sizeof(probe), root_dir, "var/lib/rpm") == 0 &&
         lstat(probe, &st) == 0)) {
        return UTILITY_PSYCHIC_DISTRO_RPM;
    }

    if (psy_join2(probe, sizeof(probe), root_dir, "var/lib/pacman") == 0 &&
        lstat(probe, &st) == 0) {
        return UTILITY_PSYCHIC_DISTRO_ARCH;
    }

    return UTILITY_PSYCHIC_DISTRO_DEB;
}

/* ============================================================================
 * Engine 1 & 6a: Split-Brain Usr-Merge (Recursive Dry Scan + rmdir + rename)
 *                & Absolute-to-Relative Symlink Anchor Audit/Repair
 * ========================================================================== */

static int psy_split_check_collisions(
    const char *src_dir,
    const char *dst_dir,
    unsigned int depth,
    char *err_path,
    size_t err_sz
) {
    DIR *dp;
    struct dirent *de;

    if (depth > PSY_MAX_RECUR_DEPTH) {
        (void)psy_copy_str(err_path, err_sz, src_dir);
        return -1;
    }
    dp = opendir(src_dir);
    if (!dp) {
        (void)psy_copy_str(err_path, err_sz, src_dir);
        return -1;
    }
    while ((de = readdir(dp)) != NULL) {
        char sp[PSY_PATH_MAX];
        char dp_path[PSY_PATH_MAX];
        struct stat sst;
        struct stat dst;

        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        if (psy_join2(sp, sizeof(sp), src_dir, de->d_name) != 0 ||
            psy_join2(dp_path, sizeof(dp_path), dst_dir, de->d_name) != 0) {
            closedir(dp);
            (void)psy_copy_str(err_path, err_sz, de->d_name);
            return -1;
        }
        if (lstat(sp, &sst) != 0) {
            closedir(dp);
            (void)psy_copy_str(err_path, err_sz, sp);
            return -1;
        }
        if (lstat(dp_path, &dst) != 0) {
            if (errno == ENOENT) {
                continue; /* Destination absent -> safe to move */
            }
            closedir(dp);
            (void)psy_copy_str(err_path, err_sz, dp_path);
            return -1;
        }

        /* Both exist: overlapping directories merge recursively */
        if (S_ISDIR(sst.st_mode) && S_ISDIR(dst.st_mode)) {
            if (psy_split_check_collisions(sp, dp_path, depth + 1U, err_path, err_sz) != 0) {
                closedir(dp);
                return -1;
            }
            continue;
        }

        /* Identical symlinks are idempotent; differing symlinks collide */
        if (S_ISLNK(sst.st_mode) && S_ISLNK(dst.st_mode)) {
            char sl[PSY_PATH_MAX];
            char dl[PSY_PATH_MAX];
            ssize_t slen = readlink(sp, sl, sizeof(sl) - 1U);
            ssize_t dlen = readlink(dp_path, dl, sizeof(dl) - 1U);
            if (slen >= 0 && dlen >= 0 && slen == dlen) {
                sl[(size_t)slen] = '\0';
                dl[(size_t)dlen] = '\0';
                if (strcmp(sl, dl) == 0) {
                    continue;
                }
            }
        }

        /* File collision or type mismatch -> abort cleanly before ANY write */
        closedir(dp);
        (void)psy_copy_str(err_path, err_sz, dp_path);
        return -1;
    }
    closedir(dp);
    return 0;
}

static int psy_split_move_tree(const char *src_dir, const char *dst_dir, unsigned int depth) {
    DIR *dp;
    struct dirent *de;

    if (depth > PSY_MAX_RECUR_DEPTH) {
        return -1;
    }
    dp = opendir(src_dir);
    if (!dp) {
        return -1;
    }
    while ((de = readdir(dp)) != NULL) {
        char sp[PSY_PATH_MAX];
        char dp_path[PSY_PATH_MAX];
        struct stat sst;
        struct stat dst;

        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        if (psy_join2(sp, sizeof(sp), src_dir, de->d_name) != 0 ||
            psy_join2(dp_path, sizeof(dp_path), dst_dir, de->d_name) != 0) {
            closedir(dp);
            return -1;
        }
        if (lstat(sp, &sst) != 0) {
            closedir(dp);
            return -1;
        }
        if (lstat(dp_path, &dst) == 0) {
            if (S_ISDIR(sst.st_mode) && S_ISDIR(dst.st_mode)) {
                if (psy_split_move_tree(sp, dp_path, depth + 1U) != 0) {
                    closedir(dp);
                    return -1;
                }
                if (rmdir(sp) != 0) {
                    closedir(dp);
                    return -1;
                }
                continue;
            }
            if (S_ISLNK(sst.st_mode) && S_ISLNK(dst.st_mode)) {
                if (unlink(sp) != 0) {
                    closedir(dp);
                    return -1;
                }
                continue;
            }
            closedir(dp);
            return -1;
        }

        if (rename(sp, dp_path) != 0) {
            closedir(dp);
            return -1;
        }
    }
    closedir(dp);
    return 0;
}

/*
 * Audit (and optionally repair) a single symlink at `link_rel` inside <ROOT>.
 * If expected_target_rel != NULL, also verifies the resolved target matches it.
 */
static void psy_audit_symlink_anchor(
    psy_ctx_t *ctx,
    const char *link_rel,
    const char *expected_rel_target,
    const char *expected_dest_rel
) {
    char host_link[PSY_PATH_MAX];
    char raw_tgt[PSY_PATH_MAX];
    ssize_t tlen;
    struct stat st;
    psy_resolved_t parent_res;
    psy_resolved_t full_res;
    char parent_rel[PSY_PATH_MAX];
    char want_rel[PSY_PATH_MAX];

    if (psy_join2(host_link, sizeof(host_link), ctx->root, link_rel) != 0) {
        return;
    }
    if (lstat(host_link, &st) != 0) {
        /* Missing canonical usr-merge link */
        if (expected_rel_target && expected_dest_rel) {
            char dest_host[PSY_PATH_MAX];
            struct stat dst_st;
            if (psy_join2(dest_host, sizeof(dest_host), ctx->root, expected_dest_rel) == 0 &&
                lstat(dest_host, &dst_st) == 0) {
                ctx->rep->issues_found++;
                if (ctx->want_fix) {
                    psy_dirname_rel(link_rel, parent_rel, sizeof(parent_rel));
                    if (parent_rel[0] != '\0') {
                        char p_host[PSY_PATH_MAX];
                        if (psy_join2(p_host, sizeof(p_host), ctx->root, parent_rel) == 0) {
                            (void)psy_mkdir_p(p_host, 0755);
                        }
                    }
                    if (psy_atomic_symlink(expected_rel_target, host_link) == 0) {
                        ctx->rep->issues_fixed++;
                        psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "FIXED", link_rel, expected_rel_target);
                    } else {
                        ctx->rep->fatal_errors++;
                        psy_emit_tag(ctx, stderr, ctx->theme.color_error, "FAIL", link_rel, "atomic symlink failed");
                    }
                } else {
                    psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "MISSING-LINK", link_rel, expected_rel_target);
                }
            }
        }
        return;
    }

    /* Split-brain check: real directory where canonical usr-merge symlink belongs */
    if (S_ISDIR(st.st_mode) && expected_rel_target && expected_dest_rel) {
        char dest_host[PSY_PATH_MAX];
        char coll_buf[PSY_PATH_MAX];

        ctx->rep->split_brain_dirs++;
        ctx->rep->issues_found++;

        if (!ctx->want_fix) {
            psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "SPLIT-BRAIN", link_rel, expected_dest_rel);
            return;
        }
        if (!ctx->want_merge_split) {
            ctx->rep->fatal_errors++;
            psy_emit_tag(ctx, stderr, ctx->theme.color_error, "REFUSED",
                         link_rel, "split-brain dir requires --merge-split");
            return;
        }
        if (ctx->is_live_root) {
            ctx->rep->fatal_errors++;
            psy_emit_tag(ctx, stderr, ctx->theme.color_error, "REFUSED",
                         link_rel, "--merge-split is forbidden on live host '/'");
            return;
        }

        if (psy_join2(dest_host, sizeof(dest_host), ctx->root, expected_dest_rel) != 0) {
            ctx->rep->fatal_errors++;
            return;
        }
        if (psy_mkdir_p(dest_host, 0755) != 0) {
            ctx->rep->fatal_errors++;
            psy_emit_tag(ctx, stderr, ctx->theme.color_error, "FAIL", expected_dest_rel, "mkdir failed");
            return;
        }

        coll_buf[0] = '\0';
        if (psy_split_check_collisions(host_link, dest_host, 0U, coll_buf, sizeof(coll_buf)) != 0) {
            ctx->rep->fatal_errors++;
            psy_emit_tag(ctx, stderr, ctx->theme.color_error, "COLLISION", link_rel, coll_buf);
            return;
        }

        if (psy_split_move_tree(host_link, dest_host, 0U) != 0 || rmdir(host_link) != 0) {
            ctx->rep->fatal_errors++;
            psy_emit_tag(ctx, stderr, ctx->theme.color_error, "FAIL", link_rel, "split-brain merge/rmdir failed");
            return;
        }
        if (psy_atomic_symlink(expected_rel_target, host_link) != 0) {
            ctx->rep->fatal_errors++;
            psy_emit_tag(ctx, stderr, ctx->theme.color_error, "FAIL", link_rel, "atomic symlink after rmdir failed");
            return;
        }
        ctx->rep->issues_fixed++;
        psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "MERGED", link_rel, expected_rel_target);
        return;
    }

    if (!S_ISLNK(st.st_mode)) {
        return;
    }

    tlen = readlink(host_link, raw_tgt, sizeof(raw_tgt) - 1U);
    if (tlen < 0) {
        ctx->rep->dangling_links++;
        ctx->rep->issues_found++;
        return;
    }
    raw_tgt[(size_t)tlen] = '\0';

    /* Check confined resolution */
    if (psy_resolve_in_root(ctx->root, link_rel, 1, &full_res) != 0) {
        if (full_res.escaped) {
            ctx->rep->escaping_links++;
            ctx->rep->issues_found++;
            psy_emit_tag(ctx, stdout, ctx->theme.color_error, "ESCAPE-LINK", link_rel, raw_tgt);
        } else {
            ctx->rep->dangling_links++;
            ctx->rep->issues_found++;
            psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DANGLING-LINK", link_rel, raw_tgt);
        }
        if (ctx->want_fix && expected_rel_target) {
            if (psy_atomic_symlink(expected_rel_target, host_link) == 0) {
                ctx->rep->issues_fixed++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "FIXED", link_rel, expected_rel_target);
            } else {
                ctx->rep->fatal_errors++;
            }
        }
        return;
    }

    /* Absolute symlink target check (breaks host-relative alt-root inspection) */
    if (raw_tgt[0] == '/') {
        ctx->rep->abs_links_found++;
        ctx->rep->issues_found++;

        if (!full_res.exists && !expected_rel_target) {
            ctx->rep->dangling_links++;
            psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "ABS-LINK", link_rel, raw_tgt);
            return;
        }

        psy_dirname_rel(link_rel, parent_rel, sizeof(parent_rel));
        if (parent_rel[0] != '\0') {
            if (psy_resolve_in_root(ctx->root, parent_rel, 1, &parent_res) == 0 && parent_res.exists) {
                (void)psy_copy_str(parent_rel, sizeof(parent_rel), parent_res.phys_rel);
            }
        }
        if (expected_rel_target) {
            (void)psy_copy_str(want_rel, sizeof(want_rel), expected_rel_target);
        } else if (psy_compute_rel_path(parent_rel, full_res.phys_rel, want_rel, sizeof(want_rel)) != 0) {
            want_rel[0] = '\0';
        }

        if (ctx->want_fix && want_rel[0] != '\0') {
            if (psy_atomic_symlink(want_rel, host_link) == 0) {
                ctx->rep->issues_fixed++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "FIXED", link_rel, want_rel);
            } else {
                ctx->rep->fatal_errors++;
                psy_emit_tag(ctx, stderr, ctx->theme.color_error, "FAIL", link_rel, want_rel);
            }
        } else {
            psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "ABS-LINK", link_rel, raw_tgt);
        }
        return;
    }

    if (!full_res.exists) {
        ctx->rep->dangling_links++;
        ctx->rep->issues_found++;
        if (ctx->want_fix && expected_rel_target && expected_dest_rel) {
            char dest_host[PSY_PATH_MAX];
            struct stat dst_st;
            if (psy_join2(dest_host, sizeof(dest_host), ctx->root, expected_dest_rel) == 0 &&
                lstat(dest_host, &dst_st) == 0 &&
                psy_atomic_symlink(expected_rel_target, host_link) == 0) {
                ctx->rep->issues_fixed++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "FIXED", link_rel, expected_rel_target);
                return;
            }
        }
        psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DANGLING-LINK", link_rel, raw_tgt);
        return;
    }

    /* Wrong canonical usr-merge target (e.g., Arch lib64 pointing to usr/lib64 instead of usr/lib) */
    if (expected_rel_target && strcmp(raw_tgt, expected_rel_target) != 0) {
        ctx->rep->issues_found++;
        if (ctx->want_fix) {
            if (psy_atomic_symlink(expected_rel_target, host_link) == 0) {
                ctx->rep->issues_fixed++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "FIXED", link_rel, expected_rel_target);
            } else {
                ctx->rep->fatal_errors++;
            }
        } else {
            psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "WRONG-LINK", link_rel, raw_tgt);
        }
    }
}

static void psy_run_usrmerge_engine(psy_ctx_t *ctx) {
    if (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_ARCH) {
        /*
         * Arch Linux mandatory usr-merge invariants:
         *   bin -> usr/bin, sbin -> usr/bin, usr/sbin -> bin,
         *   lib -> usr/lib, lib64 -> usr/lib, usr/lib64 -> lib.
         * CRITICAL: NEVER create a real /usr/lib64 directory on Arch!
         */
        psy_audit_symlink_anchor(ctx, "bin",       "usr/bin", "usr/bin");
        psy_audit_symlink_anchor(ctx, "sbin",      "usr/bin", "usr/bin");
        psy_audit_symlink_anchor(ctx, "usr/sbin",  "bin",     "usr/bin");
        psy_audit_symlink_anchor(ctx, "lib",       "usr/lib", "usr/lib");
        psy_audit_symlink_anchor(ctx, "lib64",     "usr/lib", "usr/lib");
        psy_audit_symlink_anchor(ctx, "usr/lib64", "lib",     "usr/lib");
    } else if (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_RPM) {
        psy_audit_symlink_anchor(ctx, "bin",   "usr/bin",   "usr/bin");
        psy_audit_symlink_anchor(ctx, "sbin",  "usr/sbin",  "usr/sbin");
        psy_audit_symlink_anchor(ctx, "lib",   "usr/lib",   "usr/lib");
        psy_audit_symlink_anchor(ctx, "lib64", "usr/lib64", "usr/lib64");
    } else if (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_DEB) {
        char probe_u64[PSY_PATH_MAX];
        char probe_l64[PSY_PATH_MAX];
        struct stat st;
        psy_audit_symlink_anchor(ctx, "bin",  "usr/bin",  "usr/bin");
        psy_audit_symlink_anchor(ctx, "sbin", "usr/sbin", "usr/sbin");
        psy_audit_symlink_anchor(ctx, "lib",  "usr/lib",  "usr/lib");
        if ((psy_join2(probe_u64, sizeof(probe_u64), ctx->root, "usr/lib64") == 0 && lstat(probe_u64, &st) == 0) ||
            (psy_join2(probe_l64, sizeof(probe_l64), ctx->root, "lib64") == 0 && lstat(probe_l64, &st) == 0)) {
            psy_audit_symlink_anchor(ctx, "lib64", "usr/lib64", "usr/lib64");
        }
    } else if (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_MUSL) {
        /* Audit any existing symlinks without forcing glibc lib64 */
        psy_audit_symlink_anchor(ctx, "bin",  NULL, NULL);
        psy_audit_symlink_anchor(ctx, "sbin", NULL, NULL);
        psy_audit_symlink_anchor(ctx, "lib",  NULL, NULL);
    }
}

/* ============================================================================
 * Engine 2: Dynamic Linker Integrity & Self-Loop-Safe Atomic Repair
 * ========================================================================== */

static void psy_check_and_repair_single_loader(
    psy_ctx_t *ctx,
    const char *canon_dir_rel,
    const char *loader_name,
    const char *const *real_candidates,
    size_t cand_count
) {
    char real_rel[PSY_PATH_MAX];
    char real_host[PSY_PATH_MAX];
    struct stat real_st;
    int found_real = 0;
    size_t i;
    psy_resolved_t parent_res;
    char phys_parent_rel[PSY_PATH_MAX];
    char canon_rel[PSY_PATH_MAX];
    char canon_host[PSY_PATH_MAX];
    struct stat canon_lst;
    struct stat canon_st;

    real_rel[0] = '\0';
    real_host[0] = '\0';

    /* 1. Locate the real regular ELF loader binary inside <ROOT> */
    for (i = 0U; i < cand_count; i++) {
        psy_resolved_t cand_res;
        struct stat st;
        if (psy_resolve_in_root(ctx->root, real_candidates[i], 1, &cand_res) == 0 &&
            cand_res.exists &&
            lstat(cand_res.host_path, &st) == 0 &&
            S_ISREG(st.st_mode)) {
            (void)psy_copy_str(real_rel, sizeof(real_rel), cand_res.phys_rel);
            (void)psy_copy_str(real_host, sizeof(real_host), cand_res.host_path);
            real_st = st;
            found_real = 1;
            break;
        }
    }

    if (!found_real) {
        return; /* Loader for this arch not present in root */
    }

    /* Check executable bit on the real loader binary */
    if ((real_st.st_mode & 0111) == 0) {
        ctx->rep->perm_issues++;
        ctx->rep->issues_found++;
        if (ctx->want_fix) {
            if (chmod(real_host, (real_st.st_mode & 07777) | 0755) == 0) {
                ctx->rep->issues_fixed++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "FIXED-PERM", real_rel, "0755");
            } else {
                ctx->rep->fatal_errors++;
                psy_emit_tag(ctx, stderr, ctx->theme.color_error, "FAIL", real_rel, "chmod 0755 failed");
            }
        } else {
            psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "PERM-DRIFT", real_rel, "loader missing exec bit");
        }
    }

    /* 2. Resolve the canonical link's PHYSICAL parent directory inside <ROOT> */
    if (psy_resolve_in_root(ctx->root, canon_dir_rel, 1, &parent_res) != 0 || !parent_res.exists) {
        if (parent_res.escaped) {
            ctx->rep->escaping_links++;
            ctx->rep->issues_found++;
            psy_emit_tag(ctx, stderr, ctx->theme.color_error, "ESCAPE-LINK", canon_dir_rel, "loader parent escapes root");
            return;
        }
        /* Canonical parent dir does not exist yet */
        if (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_ARCH && strcmp(canon_dir_rel, "lib64") == 0) {
            /* On Arch, NEVER create a real /usr/lib64 or /lib64 dir; lib64 must symlink to usr/lib */
            (void)psy_copy_str(phys_parent_rel, sizeof(phys_parent_rel), "usr/lib");
        } else if (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_DEB && strcmp(canon_dir_rel, "lib64") == 0) {
            char u64[PSY_PATH_MAX];
            if (ctx->want_fix && psy_join2(u64, sizeof(u64), ctx->root, "usr/lib64") == 0) {
                (void)psy_mkdir_p(u64, 0755);
                {
                    char l64[PSY_PATH_MAX];
                    if (psy_join2(l64, sizeof(l64), ctx->root, "lib64") == 0) {
                        (void)psy_atomic_symlink("usr/lib64", l64);
                    }
                }
            }
            (void)psy_copy_str(phys_parent_rel, sizeof(phys_parent_rel), "usr/lib64");
        } else {
            (void)psy_copy_str(phys_parent_rel, sizeof(phys_parent_rel), canon_dir_rel);
            if (ctx->want_fix) {
                char p_host[PSY_PATH_MAX];
                if (psy_join2(p_host, sizeof(p_host), ctx->root, phys_parent_rel) == 0) {
                    (void)psy_mkdir_p(p_host, 0755);
                }
            }
        }
    } else {
        (void)psy_copy_str(phys_parent_rel, sizeof(phys_parent_rel), parent_res.phys_rel);
    }

    if (psy_join2(canon_rel, sizeof(canon_rel), phys_parent_rel, loader_name) != 0 ||
        psy_join2(canon_host, sizeof(canon_host), ctx->root, canon_rel) != 0) {
        return;
    }

    /*
     * 3. CRITICAL SELF-LOOP PROTECTION (Arch lib64->usr/lib & Fedora lib64->usr/lib64):
     * If the resolved canonical loader path IS the real regular ELF loader binary
     * itself (matching (st_dev, st_ino) or identical resolved physical path),
     * NEVER overwrite it with a symlink!
     */
    if (strcmp(canon_rel, real_rel) == 0) {
        psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "OK", canon_rel, "real loader binary");
        return;
    }
    if (lstat(canon_host, &canon_lst) == 0) {
        if (S_ISREG(canon_lst.st_mode) &&
            canon_lst.st_dev == real_st.st_dev &&
            canon_lst.st_ino == real_st.st_ino) {
            psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "OK", canon_rel, "real loader binary");
            return;
        }
        /* Even if it's a regular file with same loader name, never clobber a real binary */
        if (S_ISREG(canon_lst.st_mode)) {
            psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "OK", canon_rel, "regular loader binary");
            return;
        }
        if (S_ISLNK(canon_lst.st_mode)) {
            char cur_tgt[PSY_PATH_MAX];
            ssize_t clen = readlink(canon_host, cur_tgt, sizeof(cur_tgt) - 1U);
            psy_resolved_t lnk_res;

            if (clen >= 0) {
                cur_tgt[(size_t)clen] = '\0';
                if (cur_tgt[0] != '/' &&
                    psy_resolve_in_root(ctx->root, canon_rel, 1, &lnk_res) == 0 &&
                    lnk_res.exists &&
                    stat(lnk_res.host_path, &canon_st) == 0 &&
                    canon_st.st_dev == real_st.st_dev &&
                    canon_st.st_ino == real_st.st_ino) {
                    psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "OK", canon_rel, cur_tgt);
                    return;
                }
                if (cur_tgt[0] == '/') {
                    ctx->rep->abs_links_found++;
                } else {
                    ctx->rep->dangling_links++;
                }
            }
        }
    }

    /* 4. Real loader lives in a different directory (e.g., Debian usr/lib/<triplet>/):
     *    Compute relative target strictly from resolved PHYSICAL parent directory! */
    {
        char rel_target[PSY_PATH_MAX];
        if (psy_compute_rel_path(phys_parent_rel, real_rel, rel_target, sizeof(rel_target)) != 0) {
            ctx->rep->fatal_errors++;
            return;
        }
        ctx->rep->issues_found++;
        if (ctx->want_fix) {
            char p_host[PSY_PATH_MAX];
            if (psy_join2(p_host, sizeof(p_host), ctx->root, phys_parent_rel) == 0) {
                (void)psy_mkdir_p(p_host, 0755);
            }
            if (psy_atomic_symlink(rel_target, canon_host) == 0) {
                ctx->rep->issues_fixed++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "FIXED", canon_rel, rel_target);
            } else {
                ctx->rep->fatal_errors++;
                psy_emit_tag(ctx, stderr, ctx->theme.color_error, "FAIL", canon_rel, rel_target);
            }
        } else {
            psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "LD-ANCHOR", canon_rel, rel_target);
        }
    }
}

static void psy_run_linker_engine(psy_ctx_t *ctx) {
    if (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_MUSL) {
        static const char *const musl_arches[] = {
            "ld-musl-x86_64.so.1",
            "ld-musl-aarch64.so.1",
            "ld-musl-riscv64.so.1",
            "ld-musl-i386.so.1",
            "ld-musl-armhf.so.1"
        };
        static const char *const musl_libc_cands[] = {
            "lib/libc.so",
            "usr/lib/libc.so",
            "lib/libc.musl-x86_64.so.1",
            "usr/lib/libc.musl-x86_64.so.1"
        };
        size_t i;
        int found_any = 0;
        for (i = 0U; i < sizeof(musl_arches) / sizeof(musl_arches[0]); i++) {
            char lp[PSY_PATH_MAX];
            struct stat st;
            if (psy_join3(lp, sizeof(lp), ctx->root, "lib", musl_arches[i]) == 0 &&
                lstat(lp, &st) == 0) {
                found_any = 1;
                psy_check_and_repair_single_loader(ctx, "lib", musl_arches[i], musl_libc_cands, 4U);
            }
        }
        if (!found_any) {
            psy_check_and_repair_single_loader(ctx, "lib", "ld-musl-x86_64.so.1", musl_libc_cands, 4U);
        }
        return;
    }

    /* x86_64 glibc loader */
    {
        static const char *const x64_cands[] = {
            "usr/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2",
            "lib/x86_64-linux-gnu/ld-linux-x86-64.so.2",
            "usr/lib64/ld-linux-x86-64.so.2",
            "usr/lib/ld-linux-x86-64.so.2",
            "lib64/ld-linux-x86-64.so.2"
        };
        psy_check_and_repair_single_loader(ctx, "lib64", "ld-linux-x86-64.so.2", x64_cands, 5U);
    }

    /* aarch64 glibc loader */
    {
        static const char *const arm64_cands[] = {
            "usr/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1",
            "lib/aarch64-linux-gnu/ld-linux-aarch64.so.1",
            "usr/lib/ld-linux-aarch64.so.1",
            "lib/ld-linux-aarch64.so.1"
        };
        psy_check_and_repair_single_loader(ctx, "lib", "ld-linux-aarch64.so.1", arm64_cands, 4U);
    }

    /* riscv64 glibc loader */
    {
        static const char *const rv64_cands[] = {
            "usr/lib/riscv64-linux-gnu/ld-linux-riscv64-lp64d.so.1",
            "lib/riscv64-linux-gnu/ld-linux-riscv64-lp64d.so.1",
            "usr/lib/ld-linux-riscv64-lp64d.so.1",
            "lib/ld-linux-riscv64-lp64d.so.1"
        };
        psy_check_and_repair_single_loader(ctx, "lib", "ld-linux-riscv64-lp64d.so.1", rv64_cands, 4U);
    }

    /* i386 glibc loader */
    {
        static const char *const i386_cands[] = {
            "usr/lib/i386-linux-gnu/ld-linux.so.2",
            "lib/i386-linux-gnu/ld-linux.so.2",
            "usr/lib/ld-linux.so.2",
            "lib/ld-linux.so.2"
        };
        psy_check_and_repair_single_loader(ctx, "lib", "ld-linux.so.2", i386_cands, 4U);
    }

    /* armhf glibc loader */
    {
        static const char *const armhf_cands[] = {
            "usr/lib/arm-linux-gnueabihf/ld-linux-armhf.so.3",
            "lib/arm-linux-gnueabihf/ld-linux-armhf.so.3",
            "usr/lib/ld-linux-armhf.so.3",
            "lib/ld-linux-armhf.so.3"
        };
        psy_check_and_repair_single_loader(ctx, "lib", "ld-linux-armhf.so.3", armhf_cands, 4U);
    }
}

/* ============================================================================
 * Engine 6b: Critical FHS Permissions Audit
 * ========================================================================== */

static void psy_check_dir_perm(psy_ctx_t *ctx, const char *rel_dir, mode_t want_mode, int require_sticky) {
    char host_path[PSY_PATH_MAX];
    struct stat st;
    mode_t actual;
    int bad = 0;

    if (rel_dir[0] == '\0') {
        (void)psy_copy_str(host_path, sizeof(host_path), ctx->root);
    } else if (psy_join2(host_path, sizeof(host_path), ctx->root, rel_dir) != 0) {
        return;
    }

    if (lstat(host_path, &st) != 0 || !S_ISDIR(st.st_mode)) {
        return;
    }
    actual = st.st_mode & 07777;
    if (require_sticky) {
        if ((actual & 01777) != 01777) {
            bad = 1;
        }
    } else {
        /* Must be readable/traversable (0755) and not world-writable */
        if ((actual & 0002) != 0 || (actual & 0555) != 0555) {
            bad = 1;
        }
    }
    if (bad) {
        ctx->rep->perm_issues++;
        ctx->rep->issues_found++;
        if (ctx->want_fix) {
            if (chmod(host_path, want_mode) == 0) {
                ctx->rep->issues_fixed++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "FIXED-PERM",
                             rel_dir[0] ? rel_dir : "/",
                             require_sticky ? "1777" : "0755");
            } else {
                ctx->rep->fatal_errors++;
                psy_emit_tag(ctx, stderr, ctx->theme.color_error, "FAIL",
                             rel_dir[0] ? rel_dir : "/", "chmod failed");
            }
        } else {
            psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "PERM-DRIFT",
                         rel_dir[0] ? rel_dir : "/",
                         require_sticky ? "expected 1777" : "expected 0755");
        }
    }
}

static void psy_run_perm_engine(psy_ctx_t *ctx) {
    psy_check_dir_perm(ctx, "",         0755, 0);
    psy_check_dir_perm(ctx, "tmp",      01777, 1);
    psy_check_dir_perm(ctx, "usr",      0755, 0);
    psy_check_dir_perm(ctx, "usr/bin",  0755, 0);
    psy_check_dir_perm(ctx, "usr/sbin", 0755, 0);
    psy_check_dir_perm(ctx, "usr/lib",  0755, 0);
    if (ctx->distro_id != UTILITY_PSYCHIC_DISTRO_ARCH) {
        psy_check_dir_perm(ctx, "usr/lib64", 0755, 0);
    }
}

/* ============================================================================
 * Engines 3, 4 & 5: Pure-C89 Bounded ELF32/ELF64 Inspector
 *   - Quietly skips non-\x7fELF files (ASCII GNU ld scripts libc.so/libgcc_s.so)
 *   - Overflow-safe uint64_t bounds + DT_STRSZ clamping
 *   - Self-named DT_SONAME guard + utility_tri_vercmp_ex() tie-breaking
 *   - $ORIGIN / ${ORIGIN} confined expansion + EI_CLASS/e_machine matching
 *   - Read-only pkgdeps.bin Provides hint lookup
 * ========================================================================== */

typedef struct {
    uint64_t vaddr;
    uint64_t offset;
    uint64_t filesz;
} psy_elf_load_t;

typedef struct {
    unsigned char ei_class;
    unsigned char ei_data;
    uint16_t      e_type;
    uint16_t      e_machine;
    int           has_interp;
    char          interp[256];
    int           has_soname;
    char          soname[256];
    int           has_runpath;
    char          runpath[PSY_PATH_MAX];
    int           has_rpath;
    char          rpath[PSY_PATH_MAX];
    char          needed[PSY_MAX_NEEDED][256];
    size_t        needed_count;
} psy_elf_info_t;

static int psy_read_at_exact(int fd, uint64_t off, unsigned char *buf, size_t len) {
    size_t got = 0U;
    if (lseek(fd, (off_t)off, SEEK_SET) == (off_t)-1) {
        return -1;
    }
    while (got < len) {
        ssize_t n = read(fd, buf + got, len - got);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        got += (size_t)n;
    }
    return 0;
}

static int psy_vaddr_to_file_off(
    const psy_elf_load_t *loads,
    size_t load_count,
    uint64_t vaddr,
    uint64_t *out_off,
    uint64_t *out_seg_rem
) {
    size_t i;
    for (i = 0U; i < load_count; i++) {
        if (vaddr >= loads[i].vaddr && (vaddr - loads[i].vaddr) < loads[i].filesz) {
            uint64_t delta = vaddr - loads[i].vaddr;
            if (loads[i].offset > ((~(uint64_t)0) >> 1) - delta) {
                return -1;
            }
            *out_off = loads[i].offset + delta;
            if (out_seg_rem) {
                *out_seg_rem = loads[i].filesz - delta;
            }
            return 0;
        }
    }
    return -1;
}

static int psy_read_strtab_cstr(
    const unsigned char *strtab,
    size_t strtab_len,
    uint64_t str_off,
    char *out_buf,
    size_t out_sz
) {
    size_t i;
    size_t start;

    if (!strtab || !out_buf || out_sz == 0U) {
        return -1;
    }
    if (str_off >= (uint64_t)strtab_len) {
        return -1;
    }
    start = (size_t)str_off;
    for (i = 0U; start + i < strtab_len && i + 1U < out_sz; i++) {
        unsigned char c = strtab[start + i];
        out_buf[i] = (char)c;
        if (c == 0U) {
            return 0;
        }
    }
    return -1; /* Unterminated string or exceeds buffer */
}

/*
 * Fast ELF header-only probe (for verifying EI_CLASS + e_machine on DT_NEEDED
 * and PT_INTERP candidates without parsing dynamic sections).
 */
static int psy_probe_elf_arch(
    const char *host_path,
    unsigned char *out_class,
    uint16_t *out_machine
) {
    int fd;
    unsigned char hdr[64];
    ssize_t n;
    unsigned char ei_class;
    unsigned char ei_data;

    fd = open(host_path, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) {
        return PSY_ELF_NOT_ELF;
    }
    n = read(fd, hdr, sizeof(hdr));
    close(fd);

    if (n < 20 || hdr[0] != 0x7FU || hdr[1] != 'E' || hdr[2] != 'L' || hdr[3] != 'F') {
        return PSY_ELF_NOT_ELF;
    }
    ei_class = hdr[4];
    ei_data  = hdr[5];
    if ((ei_class != PSY_ELFCLASS32 && ei_class != PSY_ELFCLASS64) ||
        (ei_data != PSY_ELFDATA2LSB && ei_data != PSY_ELFDATA2MSB)) {
        return PSY_ELF_MALFORMED;
    }
    if (out_class) {
        *out_class = ei_class;
    }
    if (out_machine) {
        *out_machine = psy_elf_rd16(hdr + 18, ei_data);
    }
    return PSY_ELF_OK;
}

static int psy_parse_elf_file(const char *host_path, psy_elf_info_t *info) {
    int fd;
    struct stat st;
    uint64_t file_size;
    unsigned char ehdr[64];
    ssize_t n;
    uint64_t e_phoff;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t min_phent;
    uint64_t ph_bytes;
    unsigned char *ph_buf = NULL;
    psy_elf_load_t loads[PSY_MAX_LOADS];
    size_t load_count = 0U;
    int has_dynamic = 0;
    uint64_t dyn_off = 0U;
    uint64_t dyn_sz = 0U;
    uint16_t pi;

    if (!host_path || !info) {
        return PSY_ELF_MALFORMED;
    }
    memset(info, 0, sizeof(*info));

    fd = open(host_path, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) {
        return PSY_ELF_NOT_ELF;
    }
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 4) {
        close(fd);
        return PSY_ELF_NOT_ELF;
    }
    file_size = (uint64_t)st.st_size;

    /* Peek first 4 bytes to quietly skip ASCII GNU ld scripts (GROUP (...)) and text scripts */
    n = read(fd, ehdr, 4U);
    if (n < 4 || ehdr[0] != 0x7FU || ehdr[1] != 'E' || ehdr[2] != 'L' || ehdr[3] != 'F') {
        close(fd);
        return PSY_ELF_NOT_ELF;
    }

    /* Now read full ELF header */
    if (file_size < 52U || psy_read_at_exact(fd, 0U, ehdr, (file_size >= 64U) ? 64U : 52U) != 0) {
        close(fd);
        return PSY_ELF_MALFORMED;
    }

    info->ei_class = ehdr[4];
    info->ei_data  = ehdr[5];
    if ((info->ei_class != PSY_ELFCLASS32 && info->ei_class != PSY_ELFCLASS64) ||
        (info->ei_data != PSY_ELFDATA2LSB && info->ei_data != PSY_ELFDATA2MSB)) {
        close(fd);
        return PSY_ELF_MALFORMED;
    }
    if (info->ei_class == PSY_ELFCLASS64 && file_size < 64U) {
        close(fd);
        return PSY_ELF_MALFORMED;
    }

    info->e_type    = psy_elf_rd16(ehdr + 16, info->ei_data);
    info->e_machine = psy_elf_rd16(ehdr + 18, info->ei_data);

    if (info->ei_class == PSY_ELFCLASS64) {
        e_phoff     = psy_elf_rd64(ehdr + 32, info->ei_data);
        e_phentsize = psy_elf_rd16(ehdr + 54, info->ei_data);
        e_phnum     = psy_elf_rd16(ehdr + 56, info->ei_data);
        min_phent   = 56U;
    } else {
        e_phoff     = (uint64_t)psy_elf_rd32(ehdr + 28, info->ei_data);
        e_phentsize = psy_elf_rd16(ehdr + 42, info->ei_data);
        e_phnum     = psy_elf_rd16(ehdr + 44, info->ei_data);
        min_phent   = 32U;
    }

    if (e_phnum == 0U) {
        close(fd);
        return PSY_ELF_OK;
    }
    if (e_phnum > PSY_MAX_PHDRS || e_phentsize < min_phent) {
        close(fd);
        return PSY_ELF_MALFORMED;
    }

    ph_bytes = (uint64_t)e_phnum * (uint64_t)e_phentsize;
    if (e_phoff > file_size || ph_bytes > file_size - e_phoff) {
        close(fd);
        return PSY_ELF_MALFORMED;
    }

    ph_buf = (unsigned char *)malloc((size_t)ph_bytes);
    if (!ph_buf) {
        close(fd);
        return PSY_ELF_MALFORMED;
    }
    if (psy_read_at_exact(fd, e_phoff, ph_buf, (size_t)ph_bytes) != 0) {
        free(ph_buf);
        close(fd);
        return PSY_ELF_MALFORMED;
    }

    for (pi = 0U; pi < e_phnum; pi++) {
        const unsigned char *ph = ph_buf + ((size_t)pi * (size_t)e_phentsize);
        uint32_t p_type = psy_elf_rd32(ph, info->ei_data);
        uint64_t p_offset;
        uint64_t p_vaddr;
        uint64_t p_filesz;

        if (info->ei_class == PSY_ELFCLASS64) {
            p_offset = psy_elf_rd64(ph + 8,  info->ei_data);
            p_vaddr  = psy_elf_rd64(ph + 16, info->ei_data);
            p_filesz = psy_elf_rd64(ph + 32, info->ei_data);
        } else {
            p_offset = (uint64_t)psy_elf_rd32(ph + 4,  info->ei_data);
            p_vaddr  = (uint64_t)psy_elf_rd32(ph + 8,  info->ei_data);
            p_filesz = (uint64_t)psy_elf_rd32(ph + 16, info->ei_data);
        }

        if (p_type == PSY_PT_LOAD) {
            if (p_offset <= file_size && p_filesz <= file_size - p_offset && load_count < PSY_MAX_LOADS) {
                loads[load_count].vaddr  = p_vaddr;
                loads[load_count].offset = p_offset;
                loads[load_count].filesz = p_filesz;
                load_count++;
            }
        } else if (p_type == PSY_PT_INTERP) {
            unsigned char ibuf[256];
            size_t ilen;
            if (p_filesz == 0U || p_filesz > sizeof(ibuf) ||
                p_offset > file_size || p_filesz > file_size - p_offset) {
                free(ph_buf);
                close(fd);
                return PSY_ELF_MALFORMED;
            }
            ilen = (size_t)p_filesz;
            if (psy_read_at_exact(fd, p_offset, ibuf, ilen) != 0) {
                free(ph_buf);
                close(fd);
                return PSY_ELF_MALFORMED;
            }
            if (ibuf[ilen - 1U] != 0U) {
                free(ph_buf);
                close(fd);
                return PSY_ELF_MALFORMED;
            }
            (void)psy_copy_str(info->interp, sizeof(info->interp), (const char *)ibuf);
            info->has_interp = 1;
        } else if (p_type == PSY_PT_DYNAMIC) {
            if (p_offset > file_size || p_filesz > file_size - p_offset) {
                free(ph_buf);
                close(fd);
                return PSY_ELF_MALFORMED;
            }
            has_dynamic = 1;
            dyn_off = p_offset;
            dyn_sz  = p_filesz;
        }
    }
    free(ph_buf);
    ph_buf = NULL;

    /* Parse PT_DYNAMIC -> DT_STRTAB (+ DT_STRSZ clamping) -> DT_SONAME / DT_NEEDED / DT_RUNPATH / DT_RPATH */
    if (has_dynamic && dyn_sz > 0U) {
        size_t ent_sz = (info->ei_class == PSY_ELFCLASS64) ? 16U : 8U;
        size_t read_dyn = (dyn_sz > (uint64_t)PSY_DYN_MAX_BYTES) ? PSY_DYN_MAX_BYTES : (size_t)dyn_sz;
        unsigned char *dbuf;
        int has_strtab = 0;
        uint64_t strtab_vaddr = 0U;
        int has_strsz = 0;
        uint64_t strtab_sz = 0U;
        int has_soname_off = 0;
        uint64_t soname_off = 0U;
        int has_runpath_off = 0;
        uint64_t runpath_off = 0U;
        int has_rpath_off = 0;
        uint64_t rpath_off = 0U;
        uint64_t needed_offs[PSY_MAX_NEEDED];
        size_t needed_off_cnt = 0U;
        size_t pos;

        read_dyn = (read_dyn / ent_sz) * ent_sz;
        if (read_dyn > 0U) {
            dbuf = (unsigned char *)malloc(read_dyn);
            if (!dbuf) {
                close(fd);
                return PSY_ELF_MALFORMED;
            }
            if (psy_read_at_exact(fd, dyn_off, dbuf, read_dyn) != 0) {
                free(dbuf);
                close(fd);
                return PSY_ELF_MALFORMED;
            }

            for (pos = 0U; pos + ent_sz <= read_dyn; pos += ent_sz) {
                uint64_t d_tag;
                uint64_t d_val;
                if (info->ei_class == PSY_ELFCLASS64) {
                    d_tag = psy_elf_rd64(dbuf + pos, info->ei_data);
                    d_val = psy_elf_rd64(dbuf + pos + 8U, info->ei_data);
                } else {
                    d_tag = (uint64_t)psy_elf_rd32(dbuf + pos, info->ei_data);
                    d_val = (uint64_t)psy_elf_rd32(dbuf + pos + 4U, info->ei_data);
                }
                if (d_tag == PSY_DT_NULL) {
                    break;
                } else if (d_tag == PSY_DT_STRTAB) {
                    has_strtab = 1;
                    strtab_vaddr = d_val;
                } else if (d_tag == PSY_DT_STRSZ) {
                    has_strsz = 1;
                    strtab_sz = d_val;
                } else if (d_tag == PSY_DT_SONAME) {
                    has_soname_off = 1;
                    soname_off = d_val;
                } else if (d_tag == PSY_DT_RUNPATH) {
                    has_runpath_off = 1;
                    runpath_off = d_val;
                } else if (d_tag == PSY_DT_RPATH) {
                    has_rpath_off = 1;
                    rpath_off = d_val;
                } else if (d_tag == PSY_DT_NEEDED) {
                    if (needed_off_cnt < PSY_MAX_NEEDED) {
                        needed_offs[needed_off_cnt++] = d_val;
                    }
                }
            }
            free(dbuf);

            if (has_strtab) {
                uint64_t str_file_off = 0U;
                uint64_t seg_rem = 0U;
                uint64_t eff_len = 0U;
                int have_off = 0;

                if (load_count > 0U &&
                    psy_vaddr_to_file_off(loads, load_count, strtab_vaddr, &str_file_off, &seg_rem) == 0) {
                    have_off = 1;
                } else if (strtab_vaddr < file_size) {
                    /* Fallback for synthetic/simple flat ELFs where vaddr == file offset */
                    str_file_off = strtab_vaddr;
                    seg_rem = file_size - str_file_off;
                    have_off = 1;
                }

                if (have_off && str_file_off < file_size) {
                    uint64_t file_rem = file_size - str_file_off;
                    eff_len = (seg_rem < file_rem) ? seg_rem : file_rem;
                    /* Clamp DT_STRTAB reads strictly to DT_STRSZ when present */
                    if (has_strsz && strtab_sz < eff_len) {
                        eff_len = strtab_sz;
                    }
                    if (eff_len > (uint64_t)PSY_STRTAB_MAX_BYTES) {
                        eff_len = (uint64_t)PSY_STRTAB_MAX_BYTES;
                    }
                    if (eff_len > 0U) {
                        unsigned char *sbuf = (unsigned char *)malloc((size_t)eff_len);
                        if (sbuf) {
                            if (psy_read_at_exact(fd, str_file_off, sbuf, (size_t)eff_len) == 0) {
                                size_t ni;
                                if (has_soname_off &&
                                    psy_read_strtab_cstr(sbuf, (size_t)eff_len, soname_off,
                                                         info->soname, sizeof(info->soname)) == 0) {
                                    info->has_soname = 1;
                                }
                                if (has_runpath_off &&
                                    psy_read_strtab_cstr(sbuf, (size_t)eff_len, runpath_off,
                                                         info->runpath, sizeof(info->runpath)) == 0) {
                                    info->has_runpath = 1;
                                }
                                if (has_rpath_off &&
                                    psy_read_strtab_cstr(sbuf, (size_t)eff_len, rpath_off,
                                                         info->rpath, sizeof(info->rpath)) == 0) {
                                    info->has_rpath = 1;
                                }
                                for (ni = 0U; ni < needed_off_cnt; ni++) {
                                    if (psy_read_strtab_cstr(sbuf, (size_t)eff_len, needed_offs[ni],
                                                             info->needed[info->needed_count],
                                                             sizeof(info->needed[0])) == 0) {
                                        info->needed_count++;
                                    }
                                }
                            }
                            free(sbuf);
                        }
                    }
                }
            }
        }
    }

    close(fd);
    return PSY_ELF_OK;
}

/* --- Read-Only pkgdeps.bin Provides Hint Lookup (Zero Downloads) --- */

static utility_distro_id_t psy_to_tri_distro(uint32_t psychic_distro) {
    if (psychic_distro == UTILITY_PSYCHIC_DISTRO_RPM) {
        return UTILITY_DISTRO_FEDORA;
    }
    if (psychic_distro == UTILITY_PSYCHIC_DISTRO_ARCH) {
        return UTILITY_DISTRO_ARCH;
    }
    return UTILITY_DISTRO_DEBIAN;
}

static void psy_ensure_pkgdeps_open(psy_ctx_t *ctx) {
    utility_repo_paths_t paths;
    utility_distro_id_t td;

    if (ctx->deps_store_tried) {
        return;
    }
    ctx->deps_store_tried = 1;
    if (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_MUSL) {
        return;
    }
    td = psy_to_tri_distro(ctx->distro_id);
    if (utility_tri_cfg_resolve_paths(&ctx->cfg, td, &paths) != UTILITY_SUCCESS) {
        return;
    }
    if (utility_pkgdeps_open(&ctx->deps_store, paths.pkgdeps_bin, (uint32_t)td, 0xFFFFFFFFU) == UTILITY_SUCCESS) {
        ctx->deps_store_open = 1;
    }
}

static int psy_lookup_soname_hint(
    psy_ctx_t *ctx,
    const char *soname,
    unsigned char ei_class,
    char *out_pkg,
    size_t out_sz
) {
    size_t lo = 0U;
    size_t hi = 0U;
    const char *prov = NULL;
    size_t prov_len = 0U;
    char alt_key[320];

    if (!ctx || !soname || !out_pkg || out_sz == 0U) {
        return 0;
    }
    out_pkg[0] = '\0';
    psy_ensure_pkgdeps_open(ctx);
    if (!ctx->deps_store_open) {
        return 0;
    }

    /* 1. Direct soname match (e.g. libz.so.1) */
    if (utility_pkgdeps_find_provides_range(&ctx->deps_store, soname, &lo, &hi) == UTILITY_SUCCESS &&
        lo < hi &&
        utility_pkgdeps_get_provide(&ctx->deps_store, lo, &prov, &prov_len, NULL, NULL) == UTILITY_SUCCESS &&
        prov && prov_len > 0U && prov_len < out_sz) {
        memcpy(out_pkg, prov, prov_len);
        out_pkg[prov_len] = '\0';
        return 1;
    }

    /* 2. RPM 64-bit soname convention: <soname>()(64bit) */
    if (ei_class == PSY_ELFCLASS64) {
        if (psy_copy_str(alt_key, sizeof(alt_key), soname) == 0 &&
            psy_append_str(alt_key, sizeof(alt_key), "()(64bit)") == 0 &&
            utility_pkgdeps_find_provides_range(&ctx->deps_store, alt_key, &lo, &hi) == UTILITY_SUCCESS &&
            lo < hi &&
            utility_pkgdeps_get_provide(&ctx->deps_store, lo, &prov, &prov_len, NULL, NULL) == UTILITY_SUCCESS &&
            prov && prov_len > 0U && prov_len < out_sz) {
            memcpy(out_pkg, prov, prov_len);
            out_pkg[prov_len] = '\0';
            return 1;
        }
    }

    /* 3. Arch ALPM soname convention: libfoo.so.1 -> libfoo.so */
    {
        const char *so_pos = strstr(soname, ".so.");
        if (so_pos) {
            size_t base_len = (size_t)(so_pos - soname) + 3U;
            if (base_len < sizeof(alt_key)) {
                memcpy(alt_key, soname, base_len);
                alt_key[base_len] = '\0';
                if (utility_pkgdeps_find_provides_range(&ctx->deps_store, alt_key, &lo, &hi) == UTILITY_SUCCESS &&
                    lo < hi &&
                    utility_pkgdeps_get_provide(&ctx->deps_store, lo, &prov, &prov_len, NULL, NULL) == UTILITY_SUCCESS &&
                    prov && prov_len > 0U && prov_len < out_sz) {
                    memcpy(out_pkg, prov, prov_len);
                    out_pkg[prov_len] = '\0';
                    return 1;
                }
            }
        }
    }

    return 0;
}

/* --- Profile Library Directory Collection (Deduplicated by st_dev/st_ino) --- */

typedef struct {
    char  rel_dirs[PSY_MAX_SEARCH_DIRS][PSY_PATH_MAX];
    char  host_dirs[PSY_MAX_SEARCH_DIRS][PSY_PATH_MAX];
    dev_t devs[PSY_MAX_SEARCH_DIRS];
    ino_t inos[PSY_MAX_SEARCH_DIRS];
    size_t count;
} psy_dir_list_t;

static void psy_dir_list_add(psy_ctx_t *ctx, psy_dir_list_t *list, const char *rel_dir) {
    psy_resolved_t res;
    struct stat st;
    size_t i;

    if (!list || list->count >= PSY_MAX_SEARCH_DIRS || !rel_dir || rel_dir[0] == '\0') {
        return;
    }
    if (psy_resolve_in_root(ctx->root, rel_dir, 1, &res) != 0 || !res.exists) {
        return;
    }
    if (stat(res.host_path, &st) != 0 || !S_ISDIR(st.st_mode)) {
        return;
    }
    for (i = 0U; i < list->count; i++) {
        if (list->devs[i] == st.st_dev && list->inos[i] == st.st_ino) {
            return;
        }
    }
    (void)psy_copy_str(list->rel_dirs[list->count], PSY_PATH_MAX, res.phys_rel);
    (void)psy_copy_str(list->host_dirs[list->count], PSY_PATH_MAX, res.host_path);
    list->devs[list->count] = st.st_dev;
    list->inos[list->count] = st.st_ino;
    list->count++;
}

static void psy_collect_profile_libdirs(psy_ctx_t *ctx, psy_dir_list_t *list) {
    memset(list, 0, sizeof(*list));
    if (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_DEB) {
        psy_dir_list_add(ctx, list, "usr/lib/x86_64-linux-gnu");
        psy_dir_list_add(ctx, list, "usr/lib/aarch64-linux-gnu");
        psy_dir_list_add(ctx, list, "usr/lib/riscv64-linux-gnu");
        psy_dir_list_add(ctx, list, "usr/lib/i386-linux-gnu");
        psy_dir_list_add(ctx, list, "usr/lib/arm-linux-gnueabihf");
        psy_dir_list_add(ctx, list, "usr/lib");
        psy_dir_list_add(ctx, list, "usr/lib64");
        psy_dir_list_add(ctx, list, "lib/x86_64-linux-gnu");
        psy_dir_list_add(ctx, list, "lib/aarch64-linux-gnu");
        psy_dir_list_add(ctx, list, "lib");
        psy_dir_list_add(ctx, list, "lib64");
    } else if (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_RPM) {
        psy_dir_list_add(ctx, list, "usr/lib64");
        psy_dir_list_add(ctx, list, "usr/lib");
        psy_dir_list_add(ctx, list, "lib64");
        psy_dir_list_add(ctx, list, "lib");
    } else if (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_ARCH) {
        psy_dir_list_add(ctx, list, "usr/lib");
        psy_dir_list_add(ctx, list, "lib");
    } else {
        psy_dir_list_add(ctx, list, "lib");
        psy_dir_list_add(ctx, list, "usr/lib");
    }
}

/* --- Engine 4: DT_SONAME Builder (Self-Name Guard + vercmp Tie-Breaking) --- */

typedef struct {
    char soname[256];
    char best_file[256];
    char best_ver[256];
} psy_soname_entry_t;

static void psy_extract_so_version(const char *soname, const char *filename, char *out_ver, size_t out_sz) {
    size_t slen = strlen(soname);
    size_t flen = strlen(filename);
    if (flen > slen && strncmp(filename, soname, slen) == 0) {
        const char *suf = filename + slen;
        if (*suf == '.') {
            suf++;
        }
        if (*suf != '\0') {
            (void)psy_copy_str(out_ver, out_sz, suf);
            return;
        }
    }
    (void)psy_copy_str(out_ver, out_sz, filename);
}

static int psy_is_safe_soname(const char *soname) {
    if (!soname || soname[0] == '\0') {
        return 0;
    }
    if (strcmp(soname, ".") == 0 || strcmp(soname, "..") == 0) {
        return 0;
    }
    if (strchr(soname, '/') != NULL) {
        return 0;
    }
    return 1;
}

static void psy_run_soname_dir(psy_ctx_t *ctx, const char *dir_rel, const char *dir_host) {
    DIR *dp;
    struct dirent *de;
    psy_soname_entry_t *cands;
    size_t cand_count = 0U;
    utility_distro_id_t ver_distro = psy_to_tri_distro(ctx->distro_id);
    size_t i;

    dp = opendir(dir_host);
    if (!dp) {
        return;
    }
    cands = (psy_soname_entry_t *)calloc(PSY_MAX_SONAME_CANDS, sizeof(psy_soname_entry_t));
    if (!cands) {
        closedir(dp);
        return;
    }

    while ((de = readdir(dp)) != NULL) {
        char fpath[PSY_PATH_MAX];
        struct stat st;
        psy_elf_info_t einfo;
        int prc;
        char cver[256];
        int matched = 0;

        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        if (ctx->entries_visited >= ctx->max_entries) {
            break;
        }
        ctx->entries_visited++;

        if (psy_join2(fpath, sizeof(fpath), dir_host, de->d_name) != 0) {
            continue;
        }
        if (lstat(fpath, &st) != 0 || !S_ISREG(st.st_mode)) {
            continue;
        }

        prc = psy_parse_elf_file(fpath, &einfo);
        if (prc == PSY_ELF_NOT_ELF) {
            /* Quietly skip ASCII GNU ld scripts (libc.so / libgcc_s.so) */
            continue;
        }
        if (prc == PSY_ELF_MALFORMED) {
            ctx->rep->warnings++;
            psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "ELF-MALFORMED", de->d_name, dir_rel);
            continue;
        }
        ctx->rep->elf_scanned++;

        if (!einfo.has_soname || !psy_is_safe_soname(einfo.soname)) {
            continue;
        }

        /*
         * CRITICAL SELF-NAMED SONAME PROTECTION:
         * Never create a DT_SONAME symlink when soname equals the file's own
         * basename (prevents self-looping libc.so.6, libpthread.so.0, ld-linux).
         */
        if (strcmp(einfo.soname, de->d_name) == 0) {
            continue;
        }

        psy_extract_so_version(einfo.soname, de->d_name, cver, sizeof(cver));

        for (i = 0U; i < cand_count; i++) {
            if (strcmp(cands[i].soname, einfo.soname) == 0) {
                int vcmp = 0;
                if (utility_tri_vercmp_ex(ver_distro, cands[i].best_ver, cver, &vcmp) == UTILITY_SUCCESS) {
                    if (vcmp < 0 || (vcmp == 0 && strcmp(de->d_name, cands[i].best_file) > 0)) {
                        (void)psy_copy_str(cands[i].best_file, sizeof(cands[i].best_file), de->d_name);
                        (void)psy_copy_str(cands[i].best_ver, sizeof(cands[i].best_ver), cver);
                    }
                } else if (strcmp(de->d_name, cands[i].best_file) > 0) {
                    (void)psy_copy_str(cands[i].best_file, sizeof(cands[i].best_file), de->d_name);
                    (void)psy_copy_str(cands[i].best_ver, sizeof(cands[i].best_ver), cver);
                }
                matched = 1;
                break;
            }
        }
        if (!matched && cand_count < PSY_MAX_SONAME_CANDS) {
            (void)psy_copy_str(cands[cand_count].soname, sizeof(cands[cand_count].soname), einfo.soname);
            (void)psy_copy_str(cands[cand_count].best_file, sizeof(cands[cand_count].best_file), de->d_name);
            (void)psy_copy_str(cands[cand_count].best_ver, sizeof(cands[cand_count].best_ver), cver);
            cand_count++;
        }
    }
    closedir(dp);

    /* Materialize / audit winning DT_SONAME symlinks */
    for (i = 0U; i < cand_count; i++) {
        char link_host[PSY_PATH_MAX];
        char link_rel[PSY_PATH_MAX];
        struct stat st;
        int need_link = 0;

        if (psy_join2(link_host, sizeof(link_host), dir_host, cands[i].soname) != 0 ||
            psy_join2(link_rel, sizeof(link_rel), dir_rel, cands[i].soname) != 0) {
            continue;
        }
        if (lstat(link_host, &st) != 0) {
            need_link = 1;
        } else if (S_ISREG(st.st_mode)) {
            /* Never overwrite an existing real regular shared library */
            need_link = 0;
        } else if (S_ISLNK(st.st_mode)) {
            char cur_tgt[PSY_PATH_MAX];
            ssize_t clen = readlink(link_host, cur_tgt, sizeof(cur_tgt) - 1U);
            if (clen < 0) {
                need_link = 1;
            } else {
                psy_resolved_t res;
                cur_tgt[(size_t)clen] = '\0';
                if (cur_tgt[0] == '/') {
                    ctx->rep->abs_links_found++;
                    need_link = 1;
                } else if (psy_resolve_in_root(ctx->root, link_rel, 1, &res) != 0 || !res.exists) {
                    ctx->rep->dangling_links++;
                    need_link = 1;
                }
            }
        }

        if (need_link) {
            ctx->rep->soname_missing++;
            ctx->rep->issues_found++;
            if (ctx->want_fix) {
                if (psy_atomic_symlink(cands[i].best_file, link_host) == 0) {
                    ctx->rep->soname_created++;
                    ctx->rep->issues_fixed++;
                    psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "FIXED-SONAME", link_rel, cands[i].best_file);
                } else {
                    ctx->rep->fatal_errors++;
                    psy_emit_tag(ctx, stderr, ctx->theme.color_error, "FAIL", link_rel, cands[i].best_file);
                }
            } else {
                psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "SONAME-MISSING", link_rel, cands[i].best_file);
            }
        }
    }

    free(cands);
}

/* --- Engine 3 & 5: PT_INTERP + DT_NEEDED Audit (with $ORIGIN/${ORIGIN}) --- */

static int psy_expand_origin_segment(
    const char *seg,
    const char *bin_dir_rel,
    char *out_rel,
    size_t out_sz
) {
    char tmp[PSY_PATH_MAX];
    size_t i = 0U;
    size_t o = 0U;
    size_t slen;
    size_t olen;

    if (!seg || !out_rel || out_sz == 0U) {
        return -1;
    }
    slen = strlen(seg);
    olen = bin_dir_rel ? strlen(bin_dir_rel) : 0U;

    while (i < slen) {
        if (strncmp(seg + i, "${ORIGIN}", 9U) == 0) {
            if (o + olen + 1U >= sizeof(tmp)) {
                return -1;
            }
            if (olen > 0U) {
                memcpy(tmp + o, bin_dir_rel, olen);
                o += olen;
            }
            i += 9U;
        } else if (strncmp(seg + i, "$ORIGIN", 7U) == 0 &&
                   (seg[i + 7U] == '\0' || seg[i + 7U] == '/' || seg[i + 7U] == ':')) {
            if (o + olen + 1U >= sizeof(tmp)) {
                return -1;
            }
            if (olen > 0U) {
                memcpy(tmp + o, bin_dir_rel, olen);
                o += olen;
            }
            i += 7U;
        } else {
            if (o + 2U >= sizeof(tmp)) {
                return -1;
            }
            tmp[o++] = seg[i++];
        }
    }
    tmp[o] = '\0';
    return psy_copy_str(out_rel, out_sz, tmp);
}

static void psy_collect_runpath_dirs(
    psy_ctx_t *ctx,
    const char *raw_rpath,
    const char *bin_dir_rel,
    psy_dir_list_t *out_list
) {
    const char *p;
    if (!raw_rpath || raw_rpath[0] == '\0' || !out_list) {
        return;
    }
    p = raw_rpath;
    while (*p != '\0' && out_list->count < PSY_MAX_SEARCH_DIRS) {
        const char *colon = strchr(p, ':');
        size_t slen = colon ? (size_t)(colon - p) : strlen(p);
        char seg[PSY_PATH_MAX];
        char exp_rel[PSY_PATH_MAX];

        if (slen > 0U && slen < sizeof(seg)) {
            memcpy(seg, p, slen);
            seg[slen] = '\0';
            if (psy_expand_origin_segment(seg, bin_dir_rel, exp_rel, sizeof(exp_rel)) == 0) {
                psy_dir_list_add(ctx, out_list, exp_rel);
            }
        }
        if (!colon) {
            break;
        }
        p = colon + 1;
    }
}

static int psy_find_matching_so(
    psy_ctx_t *ctx,
    const psy_dir_list_t *rpath_dirs,
    const psy_dir_list_t *prof_dirs,
    const char *soname,
    unsigned char want_class,
    uint16_t want_machine
) {
    const psy_dir_list_t *lists[2];
    size_t li;

    if (!soname || soname[0] == '\0' || strchr(soname, '/') != NULL) {
        return 0;
    }
    lists[0] = rpath_dirs;
    lists[1] = prof_dirs;

    for (li = 0U; li < 2U; li++) {
        size_t di;
        if (!lists[li]) {
            continue;
        }
        for (di = 0U; di < lists[li]->count; di++) {
            char cand_rel[PSY_PATH_MAX];
            psy_resolved_t res;
            struct stat st;
            unsigned char got_class = 0U;
            uint16_t got_machine = 0U;

            if (psy_join2(cand_rel, sizeof(cand_rel), lists[li]->rel_dirs[di], soname) != 0) {
                continue;
            }
            if (psy_resolve_in_root(ctx->root, cand_rel, 1, &res) != 0 || !res.exists) {
                continue;
            }
            if (lstat(res.host_path, &st) != 0 || !S_ISREG(st.st_mode)) {
                continue;
            }
            if (psy_probe_elf_arch(res.host_path, &got_class, &got_machine) == PSY_ELF_OK &&
                got_class == want_class &&
                got_machine == want_machine) {
                return 1;
            }
        }
    }
    return 0;
}

static void psy_audit_single_elf(
    psy_ctx_t *ctx,
    const char *bin_rel,
    const char *bin_host,
    const psy_dir_list_t *prof_libdirs
) {
    psy_elf_info_t einfo;
    int prc;
    size_t ni;

    prc = psy_parse_elf_file(bin_host, &einfo);
    if (prc == PSY_ELF_NOT_ELF) {
        /* Quietly skip shell scripts, GNU ld scripts, and non-ELF assets */
        return;
    }
    if (prc == PSY_ELF_MALFORMED) {
        ctx->rep->warnings++;
        psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "ELF-MALFORMED", bin_rel, "truncated or invalid headers");
        return;
    }
    ctx->rep->elf_scanned++;

    /* Engine 3: PT_INTERP Verification */
    if (einfo.has_interp) {
        psy_resolved_t ires;
        struct stat ist;
        unsigned char iclass = 0U;
        uint16_t imach = 0U;
        int interp_ok = 0;

        if (einfo.interp[0] == '/' &&
            psy_resolve_in_root(ctx->root, einfo.interp + 1, 1, &ires) == 0 &&
            ires.exists &&
            lstat(ires.host_path, &ist) == 0 &&
            S_ISREG(ist.st_mode)) {
            if ((ist.st_mode & 0111) == 0) {
                ctx->rep->perm_issues++;
                ctx->rep->issues_found++;
                if (ctx->want_fix && chmod(ires.host_path, (ist.st_mode & 07777) | 0755) == 0) {
                    ctx->rep->issues_fixed++;
                    psy_emit_tag(ctx, stdout, ctx->theme.color_accent, "FIXED-PERM", ires.phys_rel, "0755");
                    ist.st_mode |= 0755;
                } else {
                    psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "PERM-DRIFT", ires.phys_rel, "interpreter not executable");
                }
            }
            if ((ist.st_mode & 0111) != 0 &&
                psy_probe_elf_arch(ires.host_path, &iclass, &imach) == PSY_ELF_OK &&
                iclass == einfo.ei_class &&
                imach == einfo.e_machine) {
                interp_ok = 1;
            }
        }

        if (!interp_ok) {
            ctx->rep->elf_bad_interp++;
            ctx->rep->issues_found++;
            psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "BAD-INTERP", bin_rel, einfo.interp);
        }
    }

    /* Engine 5: DT_NEEDED Missing-Library Audit */
    if (einfo.needed_count > 0U) {
        psy_dir_list_t rpath_dirs;
        char bin_dir_rel[PSY_PATH_MAX];
        const char *eff_rpath = einfo.has_runpath ? einfo.runpath :
                                (einfo.has_rpath ? einfo.rpath : NULL);

        memset(&rpath_dirs, 0, sizeof(rpath_dirs));
        psy_dirname_rel(bin_rel, bin_dir_rel, sizeof(bin_dir_rel));
        if (eff_rpath) {
            psy_collect_runpath_dirs(ctx, eff_rpath, bin_dir_rel, &rpath_dirs);
        }

        for (ni = 0U; ni < einfo.needed_count; ni++) {
            const char *need = einfo.needed[ni];
            if (!psy_find_matching_so(ctx, &rpath_dirs, prof_libdirs, need,
                                      einfo.ei_class, einfo.e_machine)) {
                char hint_pkg[128];
                ctx->rep->needed_missing++;
                ctx->rep->issues_found++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "MISSING-SO", bin_rel, need);

                if (psy_lookup_soname_hint(ctx, need, einfo.ei_class, hint_pkg, sizeof(hint_pkg))) {
                    char cmd_buf[PSY_PATH_MAX + 192U];
                    const char *dcli = (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_RPM) ? "rpm" :
                                       (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_ARCH) ? "arch" : "deb";
                    if (psy_copy_str(cmd_buf, sizeof(cmd_buf), "arch-utils ") == 0 &&
                        psy_append_str(cmd_buf, sizeof(cmd_buf), dcli) == 0 &&
                        psy_append_str(cmd_buf, sizeof(cmd_buf), " --root ") == 0 &&
                        psy_append_str(cmd_buf, sizeof(cmd_buf), ctx->root) == 0 &&
                        psy_append_str(cmd_buf, sizeof(cmd_buf), " --install ") == 0 &&
                        psy_append_str(cmd_buf, sizeof(cmd_buf), hint_pkg) == 0) {
                        psy_emit_tag(ctx, stdout, ctx->theme.color_silver, "HINT", need, cmd_buf);
                    }
                }
            }
        }
    }
}

static void psy_run_elf_engine(psy_ctx_t *ctx) {
    psy_dir_list_t prof_libdirs;
    psy_dir_list_t scan_dirs;
    size_t di;

    psy_collect_profile_libdirs(ctx, &prof_libdirs);

    /* Phase 1: DT_SONAME builder across profile library directories first */
    for (di = 0U; di < prof_libdirs.count; di++) {
        psy_run_soname_dir(ctx, prof_libdirs.rel_dirs[di], prof_libdirs.host_dirs[di]);
    }

    /* Phase 2: PT_INTERP & DT_NEEDED audit across bin, sbin, and profile library dirs */
    memset(&scan_dirs, 0, sizeof(scan_dirs));
    psy_dir_list_add(ctx, &scan_dirs, "usr/bin");
    psy_dir_list_add(ctx, &scan_dirs, "usr/sbin");
    psy_dir_list_add(ctx, &scan_dirs, "bin");
    psy_dir_list_add(ctx, &scan_dirs, "sbin");
    for (di = 0U; di < prof_libdirs.count; di++) {
        psy_dir_list_add(ctx, &scan_dirs, prof_libdirs.rel_dirs[di]);
    }

    for (di = 0U; di < scan_dirs.count; di++) {
        DIR *dp = opendir(scan_dirs.host_dirs[di]);
        struct dirent *de;
        if (!dp) {
            continue;
        }
        while ((de = readdir(dp)) != NULL) {
            char fhost[PSY_PATH_MAX];
            char frel[PSY_PATH_MAX];
            struct stat st;

            if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
                continue;
            }
            if (ctx->entries_visited >= ctx->max_entries) {
                break;
            }
            ctx->entries_visited++;

            if (psy_join2(fhost, sizeof(fhost), scan_dirs.host_dirs[di], de->d_name) != 0 ||
                psy_join2(frel, sizeof(frel), scan_dirs.rel_dirs[di], de->d_name) != 0) {
                continue;
            }
            if (lstat(fhost, &st) != 0) {
                continue;
            }
            if (S_ISLNK(st.st_mode)) {
                /* Audit dangling or escaping symlinks in bin/lib dirs too */
                psy_resolved_t lres;
                if (psy_resolve_in_root(ctx->root, frel, 1, &lres) != 0) {
                    if (lres.escaped) {
                        ctx->rep->escaping_links++;
                        ctx->rep->issues_found++;
                        psy_emit_tag(ctx, stdout, ctx->theme.color_error, "ESCAPE-LINK", frel, "escapes target root");
                    } else {
                        ctx->rep->dangling_links++;
                        ctx->rep->issues_found++;
                        psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DANGLING-LINK", frel, "broken symlink");
                    }
                } else if (!lres.exists) {
                    ctx->rep->dangling_links++;
                    ctx->rep->issues_found++;
                    psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DANGLING-LINK", frel, "missing target");
                }
                continue;
            }
            if (S_ISREG(st.st_mode)) {
                psy_audit_single_elf(ctx, frel, fhost, &prof_libdirs);
            }
        }
        closedir(dp);
    }
}

/* ============================================================================
 * Engine 6c: --check-db Installed Manifest Verification
 *            (Presence, Permissions/Exec Bits, and Symlink Targets)
 * ========================================================================== */

static int psy_is_bin_rel_path(const char *rel) {
    if (!rel) {
        return 0;
    }
    if (strncmp(rel, "bin/", 4U) == 0 ||
        strncmp(rel, "sbin/", 5U) == 0 ||
        strncmp(rel, "usr/bin/", 8U) == 0 ||
        strncmp(rel, "usr/sbin/", 9U) == 0) {
        return 1;
    }
    return 0;
}

static void psy_verify_manifest_file(psy_ctx_t *ctx, const char *pkg_name, const char *manifest_path) {
    FILE *fp;
    char line[PSY_PATH_MAX + 16U];

    if (!manifest_path || manifest_path[0] == '\0') {
        return;
    }
    fp = fopen(manifest_path, "r");
    if (!fp) {
        ctx->rep->db_drift_count++;
        ctx->rep->issues_found++;
        psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DB-DRIFT", pkg_name, "missing files.list manifest");
        return;
    }

    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        size_t len = strlen(line);
        char kind = '\0';
        const char *p = line;
        char rel[PSY_PATH_MAX];
        char host_entry[PSY_PATH_MAX];
        struct stat st;

        while (len > 0U && (line[len - 1U] == '\n' || line[len - 1U] == '\r')) {
            line[--len] = '\0';
        }
        if (len == 0U) {
            continue;
        }
        if ((p[0] == 'F' || p[0] == 'D' || p[0] == 'L') && p[1] == ' ') {
            kind = p[0];
            p += 2;
        }
        while (*p == '/' || (p[0] == '.' && p[1] == '/')) {
            if (*p == '/') {
                p++;
            } else {
                p += 2;
            }
        }
        if (*p == '\0') {
            continue;
        }
        /* Reject traversal segments in manifest */
        if (strstr(p, "..") != NULL) {
            ctx->rep->db_drift_count++;
            ctx->rep->escaping_links++;
            ctx->rep->issues_found++;
            psy_emit_tag(ctx, stdout, ctx->theme.color_error, "DB-DRIFT", pkg_name, p);
            continue;
        }
        if (psy_copy_str(rel, sizeof(rel), p) != 0 ||
            psy_join2(host_entry, sizeof(host_entry), ctx->root, rel) != 0) {
            continue;
        }

        if (ctx->entries_visited >= ctx->max_entries) {
            break;
        }
        ctx->entries_visited++;

        if (lstat(host_entry, &st) != 0) {
            ctx->rep->db_drift_count++;
            ctx->rep->issues_found++;
            psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DB-DRIFT", pkg_name, rel);
            continue;
        }

        if (S_ISLNK(st.st_mode)) {
            psy_resolved_t lres;
            char raw_tgt[PSY_PATH_MAX];
            ssize_t tlen = readlink(host_entry, raw_tgt, sizeof(raw_tgt) - 1U);
            if (tlen < 0) {
                ctx->rep->db_drift_count++;
                ctx->rep->dangling_links++;
                ctx->rep->issues_found++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DB-DRIFT", pkg_name, rel);
                continue;
            }
            raw_tgt[(size_t)tlen] = '\0';
            if (psy_resolve_in_root(ctx->root, rel, 1, &lres) != 0 || !lres.exists) {
                ctx->rep->db_drift_count++;
                if (lres.escaped) {
                    ctx->rep->escaping_links++;
                } else {
                    ctx->rep->dangling_links++;
                }
                ctx->rep->issues_found++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DB-DRIFT", rel, raw_tgt);
            } else if (raw_tgt[0] == '/') {
                ctx->rep->abs_links_found++;
                ctx->rep->db_drift_count++;
                ctx->rep->issues_found++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DB-DRIFT", rel, raw_tgt);
            }
        } else if (kind == 'D') {
            if (!S_ISDIR(st.st_mode)) {
                ctx->rep->db_drift_count++;
                ctx->rep->issues_found++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DB-DRIFT", rel, "expected directory");
            }
        } else if (S_ISREG(st.st_mode)) {
            mode_t m = st.st_mode & 07777;
            if (m == 0U || (m & 0002) != 0 || (psy_is_bin_rel_path(rel) && (m & 0111) == 0)) {
                ctx->rep->db_drift_count++;
                ctx->rep->perm_issues++;
                ctx->rep->issues_found++;
                psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DB-DRIFT", rel, "permission drift");
            }
        }
    }

    fclose(fp);
}

static void psy_run_db_engine(psy_ctx_t *ctx) {
    utility_repo_paths_t paths;
    utility_distro_id_t td;
    FILE *fp;
    unsigned char hdr[16];
    uint32_t ver;
    uint32_t count;
    uint32_t rec_sz;
    uint32_t idx;

    if (ctx->distro_id == UTILITY_PSYCHIC_DISTRO_MUSL) {
        return;
    }
    td = psy_to_tri_distro(ctx->distro_id);
    if (utility_tri_cfg_resolve_paths(&ctx->cfg, td, &paths) != UTILITY_SUCCESS) {
        return;
    }

    fp = fopen(paths.installed_pkg_bin, "rb");
    if (!fp) {
        /* No installed DB yet in this root -> not fatal unless strict */
        return;
    }
    if (fread(hdr, 1U, sizeof(hdr), fp) != sizeof(hdr) ||
        memcmp(hdr, "AUIP", 4U) != 0) {
        fclose(fp);
        ctx->rep->db_drift_count++;
        ctx->rep->issues_found++;
        psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DB-DRIFT", paths.installed_pkg_bin, "corrupt AUIP header");
        return;
    }
    ver    = psy_rd_le32(hdr + 4);
    count  = psy_rd_le32(hdr + 8);
    rec_sz = psy_rd_le32(hdr + 12);
    if (ver != 1U || rec_sz != 496U || count > 200000U) {
        fclose(fp);
        ctx->rep->db_drift_count++;
        ctx->rep->issues_found++;
        psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DB-DRIFT", paths.installed_pkg_bin, "invalid AUIP layout");
        return;
    }

    for (idx = 0U; idx < count; idx++) {
        unsigned char rec_buf[496];
        char pkg_name[UTILITY_PKG_NAME_MAX];
        char manifest[UTILITY_PKG_FILE_MAX];

        if (fread(rec_buf, 1U, sizeof(rec_buf), fp) != sizeof(rec_buf)) {
            ctx->rep->db_drift_count++;
            ctx->rep->issues_found++;
            psy_emit_tag(ctx, stdout, ctx->theme.color_gold, "DB-DRIFT", paths.installed_pkg_bin, "truncated record");
            break;
        }
        memcpy(pkg_name, rec_buf, UTILITY_PKG_NAME_MAX);
        pkg_name[UTILITY_PKG_NAME_MAX - 1U] = '\0';
        memcpy(manifest, rec_buf + UTILITY_PKG_NAME_MAX + UTILITY_PKG_VER_MAX + UTILITY_PKG_ARCH_MAX,
               UTILITY_PKG_FILE_MAX);
        manifest[UTILITY_PKG_FILE_MAX - 1U] = '\0';

        if (manifest[0] != '\0') {
            psy_verify_manifest_file(ctx, pkg_name, manifest);
        }
    }

    fclose(fp);
}

/* ============================================================================
 * Public Doctor API: Init, Scan, Repair, and Shared CLI Entrypoint
 * ========================================================================== */

void utility_psychic_opts_init(utility_psychic_opts_t *opts) {
    if (!opts) {
        return;
    }
    memset(opts, 0, sizeof(*opts));
    opts->root_dir    = "/";
    opts->distro_id   = UTILITY_PSYCHIC_DISTRO_AUTO;
    opts->flags       = 0U;
    opts->max_entries = UTILITY_PSYCHIC_DEFAULT_MAX_ENTRIES;
    opts->reserved    = 0U;
}

const char *utility_psychic_distro_name(uint32_t distro_id) {
    switch (distro_id) {
        case UTILITY_PSYCHIC_DISTRO_DEB:  return "deb";
        case UTILITY_PSYCHIC_DISTRO_RPM:  return "rpm";
        case UTILITY_PSYCHIC_DISTRO_ARCH: return "arch";
        case UTILITY_PSYCHIC_DISTRO_MUSL: return "musl";
        case UTILITY_PSYCHIC_DISTRO_AUTO:
        default:                          return "auto";
    }
}

static int psy_run_engine(
    const utility_psychic_opts_t *opts,
    utility_psychic_report_t *out_report
) {
    psy_ctx_t ctx;
    utility_psychic_report_t local_rep;
    utility_psychic_report_t *rep;
    const char *raw_root;
    utility_error_t rc;
    struct stat root_st;
    int exit_code = 0;

    memset(&local_rep, 0, sizeof(local_rep));
    rep = out_report ? out_report : &local_rep;
    memset(rep, 0, sizeof(*rep));

    if (!opts) {
        rep->fatal_errors++;
        return 2;
    }
    if (opts->distro_id > UTILITY_PSYCHIC_DISTRO_MUSL) {
        rep->fatal_errors++;
        return 2;
    }

    memset(&ctx, 0, sizeof(ctx));
    ctx.rep = rep;
    ctx.flags = opts->flags;
    ctx.want_fix = (opts->flags & UTILITY_PSYCHIC_FLAG_FIX) ? 1 : 0;
    ctx.want_merge_split = (opts->flags & UTILITY_PSYCHIC_FLAG_MERGE_SPLIT) ? 1 : 0;
    ctx.quiet = (opts->flags & UTILITY_PSYCHIC_FLAG_QUIET) ? 1 : 0;
    ctx.max_entries = (opts->max_entries == 0U) ? UTILITY_PSYCHIC_DEFAULT_MAX_ENTRIES :
                      (opts->max_entries > UTILITY_PSYCHIC_HARD_MAX_ENTRIES) ? UTILITY_PSYCHIC_HARD_MAX_ENTRIES :
                      opts->max_entries;
    utility_ui_theme_arch_utils(&ctx.theme);
    ctx.use_color = utility_ui_use_color(stdout);

    /* Config-free rescue startup: pure in-memory defaults, zero config-file requirement */
    utility_tri_cfg_init(&ctx.cfg);
    raw_root = (opts->root_dir && opts->root_dir[0] != '\0') ? opts->root_dir : "/";

    /* Gate 0A: Root Confinement */
    rc = utility_tri_cfg_set_cli_root(&ctx.cfg, raw_root);
    if (rc != UTILITY_SUCCESS) {
        rep->fatal_errors++;
        psy_emit_tag(&ctx, stderr, ctx.theme.color_error, "REFUSED",
                     raw_root, "unconfined or unsafe target root");
        return 2;
    }
    if (psy_copy_str(ctx.root, sizeof(ctx.root), ctx.cfg.target_root) != 0) {
        rep->fatal_errors++;
        return 2;
    }
    if (stat(ctx.root, &root_st) != 0 || !S_ISDIR(root_st.st_mode)) {
        rep->fatal_errors++;
        psy_emit_tag(&ctx, stderr, ctx.theme.color_error, "FAIL",
                     ctx.root, "target root does not exist or is not a directory");
        return 2;
    }

    ctx.is_live_root = (strcmp(ctx.root, "/") == 0) ? 1 : 0;
    if (opts->flags & UTILITY_PSYCHIC_FLAG_ALLOW_LIVE) {
        ctx.cfg.allow_live_root = 1;
    }

    /* Gate 0B: Live-Root Protection (Hard Ban on live --merge-split + Dual Latch on --fix) */
    if (ctx.want_fix) {
        int live_flag = 0;
        rc = utility_tri_cfg_check_live_root(&ctx.cfg, &live_flag);
        if (live_flag) {
            ctx.is_live_root = 1;
        }
        if (ctx.is_live_root && ctx.want_merge_split) {
            rep->fatal_errors++;
            psy_emit_tag(&ctx, stderr, ctx.theme.color_error, "REFUSED",
                         "/", "--merge-split is unconditionally forbidden on live root '/'");
            return 2;
        }
        if (rc != UTILITY_SUCCESS) {
            rep->fatal_errors++;
            psy_emit_tag(&ctx, stderr, ctx.theme.color_error, "REFUSED",
                         "/", "live-root --fix requires --allow-live-root AND ARCH_UTILS_ALLOW_LIVE_ROOT=1");
            return 2;
        }
    }

    /* Detect or lock distro profile */
    ctx.distro_id = (opts->distro_id == UTILITY_PSYCHIC_DISTRO_AUTO)
                        ? psy_detect_distro(ctx.root)
                        : opts->distro_id;
    rep->detected_distro = ctx.distro_id;

    if (!ctx.quiet) {
        const char *c_p = ctx.use_color ? ctx.theme.color_primary : "";
        const char *c_a = ctx.use_color ? ctx.theme.color_accent : "";
        const char *c_w = ctx.use_color ? ctx.theme.color_text : "";
        const char *c_r = ctx.use_color ? ctx.theme.color_reset : "";
        fprintf(stdout, "%s[doctor]%s %s%s%s -> profile=%s%s%s mode=%s%s%s\n",
                c_p, c_r,
                c_w, ctx.root, c_r,
                c_a, utility_psychic_distro_name(ctx.distro_id), c_r,
                c_w, ctx.want_fix ? "FIX" : "READ-ONLY", c_r);
    }

    /* Run Core Engines */
    psy_run_usrmerge_engine(&ctx);
    psy_run_linker_engine(&ctx);
    psy_run_perm_engine(&ctx);

    if (ctx.flags & UTILITY_PSYCHIC_FLAG_CHECK_ELF) {
        psy_run_elf_engine(&ctx);
    }
    if (ctx.flags & UTILITY_PSYCHIC_FLAG_CHECK_DB) {
        psy_run_db_engine(&ctx);
    }

    if (ctx.deps_store_open) {
        utility_pkgdeps_close(&ctx.deps_store);
        ctx.deps_store_open = 0;
    }

    /* Determine deterministic exit code: 2 fatal, 1 unresolved issues / strict warnings, 0 clean */
    if (rep->fatal_errors > 0U) {
        exit_code = 2;
    } else if (rep->issues_found > rep->issues_fixed) {
        exit_code = 1;
    } else if ((ctx.flags & UTILITY_PSYCHIC_FLAG_STRICT) != 0U && rep->warnings > 0U) {
        exit_code = 1;
    } else {
        exit_code = 0;
    }

    if (!ctx.quiet) {
        const char *c_p = ctx.use_color ? ctx.theme.color_primary : "";
        const char *c_s = ctx.use_color ? ctx.theme.color_silver : "";
        const char *c_r = ctx.use_color ? ctx.theme.color_reset : "";
        fprintf(stdout, "%s[doctor]%s %sissues=%lu fixed=%lu warnings=%lu fatal=%lu elf=%lu missing_so=%lu db_drift=%lu -> rc=%d%s\n",
                c_p, c_r, c_s,
                (unsigned long)rep->issues_found,
                (unsigned long)rep->issues_fixed,
                (unsigned long)rep->warnings,
                (unsigned long)rep->fatal_errors,
                (unsigned long)rep->elf_scanned,
                (unsigned long)rep->needed_missing,
                (unsigned long)rep->db_drift_count,
                exit_code,
                c_r);
    }

    return exit_code;
}

int utility_psychic_scan(
    const utility_psychic_opts_t *opts,
    utility_psychic_report_t *out_report
) {
    return psy_run_engine(opts, out_report);
}

int utility_psychic_repair(
    const utility_psychic_opts_t *opts,
    utility_psychic_report_t *out_report
) {
    utility_psychic_opts_t eff;
    if (!opts) {
        if (out_report) {
            memset(out_report, 0, sizeof(*out_report));
            out_report->fatal_errors = 1U;
        }
        return 2;
    }
    eff = *opts;
    eff.flags |= UTILITY_PSYCHIC_FLAG_FIX;
    return psy_run_engine(&eff, out_report);
}

static void psy_print_doctor_usage(FILE *out) {
    fprintf(out, "Usage: arch-utils [deb|rpm|arch] doctor [OPTIONS]\n");
    fprintf(out, "   or: omnivault doctor [OPTIONS]\n\n");
    fprintf(out, "Tri-Distro Root, Usr-Merge, Dynamic Linker & ELF Integrity Engine\n\n");
    fprintf(out, "Options:\n");
    fprintf(out, "  --root DIR          Target alternate root (default: live host '/')\n");
    fprintf(out, "  --sysroot DIR       Alias for --root DIR\n");
    fprintf(out, "  --distro PROFILE    Explicit profile: auto, deb, rpm, arch, musl\n");
    fprintf(out, "  --fix               Apply crash-safe atomic repairs (read-only if omitted)\n");
    fprintf(out, "  --merge-split       Allow non-destructive split-brain usr-merge on alt --root\n");
    fprintf(out, "                      (only with --fix; unconditionally forbidden on live '/')\n");
    fprintf(out, "  --check-elf         Run pure-C89 ELF32/64 PT_INTERP, DT_SONAME & DT_NEEDED audit\n");
    fprintf(out, "  --check-db          Audit installed_pkg.bin manifests (presence, perms, symlinks)\n");
    fprintf(out, "  --strict            Treat warnings as exit code 1\n");
    fprintf(out, "  --quiet             Suppress diagnostic output (exit code only)\n");
    fprintf(out, "  --allow-live-root   Permit atomic live '/' --fix (also requires %s=1)\n\n",
            UTILITY_LIVE_ROOT_ENV_VAR);
    fprintf(out, "Exit Codes: 0 = healthy/repaired | 1 = issues/strict-warn | 2 = fatal/refused\n");
}

static int psy_parse_distro_opt(const char *val, uint32_t *out_distro) {
    if (!val || !out_distro) {
        return -1;
    }
    if (psy_strcasecmp_ascii(val, "auto") == 0) {
        *out_distro = UTILITY_PSYCHIC_DISTRO_AUTO;
        return 0;
    }
    if (psy_strcasecmp_ascii(val, "deb") == 0 || psy_strcasecmp_ascii(val, "debian") == 0) {
        *out_distro = UTILITY_PSYCHIC_DISTRO_DEB;
        return 0;
    }
    if (psy_strcasecmp_ascii(val, "rpm") == 0 || psy_strcasecmp_ascii(val, "fedora") == 0) {
        *out_distro = UTILITY_PSYCHIC_DISTRO_RPM;
        return 0;
    }
    if (psy_strcasecmp_ascii(val, "arch") == 0 || psy_strcasecmp_ascii(val, "alpm") == 0) {
        *out_distro = UTILITY_PSYCHIC_DISTRO_ARCH;
        return 0;
    }
    if (psy_strcasecmp_ascii(val, "musl") == 0 || psy_strcasecmp_ascii(val, "alpine") == 0) {
        *out_distro = UTILITY_PSYCHIC_DISTRO_MUSL;
        return 0;
    }
    return -1;
}

int utility_psychic_cmd_doctor(
    uint32_t default_distro_id,
    const char *pre_root,
    int pre_allow_live,
    int argc,
    char **argv
) {
    utility_psychic_opts_t opts;
    utility_psychic_report_t rep;
    int i;

    utility_psychic_opts_init(&opts);
    opts.distro_id = default_distro_id;
    if (pre_root && pre_root[0] != '\0') {
        opts.root_dir = pre_root;
    }
    if (pre_allow_live) {
        opts.flags |= UTILITY_PSYCHIC_FLAG_ALLOW_LIVE;
    }

    for (i = 0; i < argc; i++) {
        const char *a = argv[i];
        if (!a) {
            continue;
        }
        if (i == 0 && strcmp(a, "doctor") == 0) {
            continue;
        }
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            psy_print_doctor_usage(stdout);
            return 0;
        } else if (strncmp(a, "--root=", 7U) == 0) {
            opts.root_dir = a + 7;
        } else if (strcmp(a, "--root") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "doctor: --root requires an argument\n");
                return 2;
            }
            opts.root_dir = argv[++i];
        } else if (strncmp(a, "--sysroot=", 10U) == 0) {
            opts.root_dir = a + 10;
        } else if (strcmp(a, "--sysroot") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "doctor: --sysroot requires an argument\n");
                return 2;
            }
            opts.root_dir = argv[++i];
        } else if (strncmp(a, "--distro=", 9U) == 0) {
            if (psy_parse_distro_opt(a + 9, &opts.distro_id) != 0) {
                fprintf(stderr, "doctor: unknown distro profile '%s'\n", a + 9);
                return 2;
            }
        } else if (strcmp(a, "--distro") == 0) {
            if (i + 1 >= argc || psy_parse_distro_opt(argv[i + 1], &opts.distro_id) != 0) {
                fprintf(stderr, "doctor: --distro requires auto|deb|rpm|arch|musl\n");
                return 2;
            }
            i++;
        } else if (strcmp(a, "--fix") == 0) {
            opts.flags |= UTILITY_PSYCHIC_FLAG_FIX;
        } else if (strcmp(a, "--merge-split") == 0) {
            opts.flags |= UTILITY_PSYCHIC_FLAG_MERGE_SPLIT;
        } else if (strcmp(a, "--check-elf") == 0) {
            opts.flags |= UTILITY_PSYCHIC_FLAG_CHECK_ELF;
        } else if (strcmp(a, "--check-db") == 0) {
            opts.flags |= UTILITY_PSYCHIC_FLAG_CHECK_DB;
        } else if (strcmp(a, "--strict") == 0) {
            opts.flags |= UTILITY_PSYCHIC_FLAG_STRICT;
        } else if (strcmp(a, "--quiet") == 0 || strcmp(a, "-q") == 0) {
            opts.flags |= UTILITY_PSYCHIC_FLAG_QUIET;
        } else if (strcmp(a, "--allow-live-root") == 0) {
            opts.flags |= UTILITY_PSYCHIC_FLAG_ALLOW_LIVE;
        } else if (strncmp(a, "--max-entries=", 14U) == 0) {
            unsigned long mv = strtoul(a + 14, NULL, 10);
            if (mv > 0UL) {
                opts.max_entries = (uint32_t)mv;
            }
        } else {
            fprintf(stderr, "doctor: unknown option '%s'\n", a);
            return 2;
        }
    }

    return utility_psychic_scan(&opts, &rep);
}

/* ============================================================================
 * Preserved Legacy Multi-Arch & Prophecy Helpers (Strict ANSI C89 Modernized)
 * ========================================================================== */

static const char *default_triplet_for_deb_arch(const char *deb_arch) {
    if (!deb_arch) {
        return "x86_64-linux-gnu";
    }
    if (strcmp(deb_arch, UTILITY_ARCH_AMD64) == 0 || strcmp(deb_arch, "x86_64") == 0) {
        return "x86_64-linux-gnu";
    }
    if (strcmp(deb_arch, UTILITY_ARCH_ARM64) == 0 || strcmp(deb_arch, "aarch64") == 0) {
        return "aarch64-linux-gnu";
    }
    if (strcmp(deb_arch, UTILITY_ARCH_RISCV64) == 0) {
        return "riscv64-linux-gnu";
    }
    if (strcmp(deb_arch, UTILITY_ARCH_ARMHF) == 0 || strcmp(deb_arch, "armv7l") == 0) {
        return "arm-linux-gnueabihf";
    }
    if (strcmp(deb_arch, UTILITY_ARCH_I386) == 0 || strcmp(deb_arch, "i686") == 0) {
        return "i386-linux-gnu";
    }
    return "x86_64-linux-gnu";
}

static void trim_line_endings(char *s) {
    size_t len;
    if (!s) {
        return;
    }
    len = strlen(s);
    while (len > 0U && psy_is_space((unsigned char)s[len - 1U])) {
        s[--len] = '\0';
    }
}

void utility_psychic_free_target_spec(utility_target_spec_t *spec) {
    if (!spec) {
        return;
    }
    free(spec->deb_arch);
    free(spec->gnu_triplet);
    spec->deb_arch = NULL;
    spec->gnu_triplet = NULL;
}

int utility_psychic_parse_target_arch(const char *raw_target_arch, utility_target_spec_t *out_spec) {
    const char *colon;
    const char *norm_arch;
    const char *triplet;
    size_t left_len;
    size_t right_len;
    char *raw_left;

    if (!raw_target_arch || raw_target_arch[0] == '\0' || !out_spec) {
        return -1;
    }

    out_spec->deb_arch = NULL;
    out_spec->gnu_triplet = NULL;

    colon = strchr(raw_target_arch, ':');
    if (colon) {
        if (strchr(colon + 1, ':') != NULL) {
            return -1;
        }
        left_len = (size_t)(colon - raw_target_arch);
        right_len = strlen(colon + 1);
        if (left_len == 0U || right_len == 0U) {
            return -1;
        }

        raw_left = psy_dup_range(raw_target_arch, left_len);
        if (!raw_left) {
            return -1;
        }
        norm_arch = utility_psychic_normalize_deb_arch(raw_left);
        out_spec->deb_arch = psy_dup_range(norm_arch, strlen(norm_arch));
        free(raw_left);
        out_spec->gnu_triplet = psy_dup_range(colon + 1, right_len);
        if (!out_spec->deb_arch || !out_spec->gnu_triplet) {
            utility_psychic_free_target_spec(out_spec);
            return -1;
        }
        return 0;
    }

    if (strchr(raw_target_arch, '-') != NULL) {
        norm_arch = utility_psychic_normalize_deb_arch(raw_target_arch);
        out_spec->deb_arch = psy_dup_range(norm_arch, strlen(norm_arch));
        out_spec->gnu_triplet = psy_dup_range(raw_target_arch, strlen(raw_target_arch));
        if (!out_spec->deb_arch || !out_spec->gnu_triplet) {
            utility_psychic_free_target_spec(out_spec);
            return -1;
        }
        return 0;
    }

    norm_arch = utility_psychic_normalize_deb_arch(raw_target_arch);
    triplet = default_triplet_for_deb_arch(norm_arch);

    out_spec->deb_arch = psy_dup_range(norm_arch, strlen(norm_arch));
    out_spec->gnu_triplet = psy_dup_range(triplet, strlen(triplet));
    if (!out_spec->deb_arch || !out_spec->gnu_triplet) {
        utility_psychic_free_target_spec(out_spec);
        return -1;
    }
    return 0;
}

int utility_psychic_parse_qualifier(const char *pkg_spec, char **out_pkg_name, char **out_qualifier) {
    const char *colon;
    size_t pkg_len;
    size_t qual_len;

    if (!pkg_spec || pkg_spec[0] == '\0' || !out_pkg_name || !out_qualifier) {
        return -1;
    }

    *out_pkg_name = NULL;
    *out_qualifier = NULL;

    colon = strchr(pkg_spec, ':');
    if (!colon) {
        *out_pkg_name = psy_dup_range(pkg_spec, strlen(pkg_spec));
        if (!*out_pkg_name) {
            return -1;
        }
        return 0;
    }

    if (strchr(colon + 1, ':') != NULL) {
        return -1;
    }

    pkg_len = (size_t)(colon - pkg_spec);
    qual_len = strlen(colon + 1);
    if (pkg_len == 0U || qual_len == 0U) {
        return -1;
    }

    *out_pkg_name = psy_dup_range(pkg_spec, pkg_len);
    *out_qualifier = psy_dup_range(colon + 1, qual_len);
    if (!*out_pkg_name || !*out_qualifier) {
        free(*out_pkg_name);
        free(*out_qualifier);
        *out_pkg_name = NULL;
        *out_qualifier = NULL;
        return -1;
    }
    return 0;
}

utility_multiarch_mode_t utility_psychic_parse_multiarch_mode(const char *ma_field) {
    if (!ma_field || ma_field[0] == '\0') {
        return UTILITY_MA_NONE;
    }
    if (strcmp(ma_field, "same") == 0) {
        return UTILITY_MA_SAME;
    }
    if (strcmp(ma_field, "foreign") == 0) {
        return UTILITY_MA_FOREIGN;
    }
    if (strcmp(ma_field, "allowed") == 0) {
        return UTILITY_MA_ALLOWED;
    }
    if (strcmp(ma_field, "no") == 0) {
        return UTILITY_MA_NO;
    }
    return UTILITY_MA_NONE;
}

const char *utility_psychic_resolve_dependency_arch(const char *target_arch,
                                                    const char *host_arch,
                                                    const char *qualifier,
                                                    utility_multiarch_mode_t pkg_ma_mode) {
    const char *eff_target;
    const char *eff_host;

    eff_target = (target_arch && target_arch[0] != '\0')
        ? utility_psychic_normalize_deb_arch(target_arch)
        : UTILITY_ARCH_AMD64;
    eff_host = (host_arch && host_arch[0] != '\0')
        ? utility_psychic_normalize_deb_arch(host_arch)
        : eff_target;

    if (qualifier && qualifier[0] != '\0') {
        if (strcmp(qualifier, "native") == 0) {
            return eff_host;
        }
        if (strcmp(qualifier, "any") == 0) {
            return eff_target;
        }
        return utility_psychic_normalize_deb_arch(qualifier);
    }

    if (pkg_ma_mode == UTILITY_MA_FOREIGN && strcmp(eff_target, eff_host) != 0) {
        return eff_host;
    }
    return eff_target;
}

int utility_psychic_is_multiarch_satisfied(const char *candidate_arch,
                                           utility_multiarch_mode_t candidate_ma_mode,
                                           const char *qualifier,
                                           const char *target_arch,
                                           const char *host_arch) {
    const char *cand;
    const char *eff_target;
    const char *eff_host;

    if (!candidate_arch || candidate_arch[0] == '\0') {
        return 0;
    }

    cand = utility_psychic_normalize_deb_arch(candidate_arch);
    eff_target = (target_arch && target_arch[0] != '\0')
        ? utility_psychic_normalize_deb_arch(target_arch)
        : UTILITY_ARCH_AMD64;
    eff_host = (host_arch && host_arch[0] != '\0')
        ? utility_psychic_normalize_deb_arch(host_arch)
        : eff_target;

    if (qualifier && qualifier[0] != '\0') {
        if (strcmp(qualifier, "native") == 0) {
            return (strcmp(cand, eff_host) == 0 || strcmp(cand, "all") == 0) ? 1 : 0;
        }
        if (strcmp(qualifier, "any") == 0) {
            if (candidate_ma_mode == UTILITY_MA_ALLOWED || candidate_ma_mode == UTILITY_MA_FOREIGN) {
                return 1;
            }
            return (strcmp(cand, eff_target) == 0 || strcmp(cand, "all") == 0) ? 1 : 0;
        }
        return (strcmp(cand, utility_psychic_normalize_deb_arch(qualifier)) == 0) ? 1 : 0;
    }

    if (strcmp(cand, eff_target) == 0 || strcmp(cand, "all") == 0) {
        return 1;
    }
    if (strcmp(eff_target, eff_host) != 0 && candidate_ma_mode == UTILITY_MA_FOREIGN) {
        return 1;
    }
    return 0;
}

static void psy_safe_strncpy(char *dst, const char *src, size_t dst_sz) {
    size_t len;
    if (!dst || dst_sz == 0U) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= dst_sz) {
        len = dst_sz - 1U;
    }
    if (len > 0U) {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
}

int utility_psychic_detect_target_arch(const char *sysroot_path, char *arch_buf, size_t buf_sz) {
    char marker_path[PSY_PATH_MAX];
    struct stat st;
    FILE *f;

    if (!arch_buf || buf_sz == 0U) {
        return -1;
    }

    if (sysroot_path && sysroot_path[0] != '\0' &&
        psy_join2(marker_path, sizeof(marker_path), sysroot_path, "etc/utility_target_arch") == 0) {
        if (stat(marker_path, &st) == 0) {
            f = fopen(marker_path, "r");
            if (f) {
                if (fgets(arch_buf, (int)buf_sz, f)) {
                    trim_line_endings(arch_buf);
                    fclose(f);
                    return 0;
                }
                fclose(f);
            }
        }
    }

#if defined(__x86_64__) || defined(_M_X64)
    psy_safe_strncpy(arch_buf, UTILITY_ARCH_AMD64, buf_sz);
#elif defined(__aarch64__) || defined(_M_ARM64)
    psy_safe_strncpy(arch_buf, UTILITY_ARCH_ARM64, buf_sz);
#elif defined(__riscv) && defined(__riscv_xlen) && (__riscv_xlen == 64)
    psy_safe_strncpy(arch_buf, UTILITY_ARCH_RISCV64, buf_sz);
#elif defined(__arm__)
    psy_safe_strncpy(arch_buf, UTILITY_ARCH_ARMHF, buf_sz);
#elif defined(__i386__) || defined(_M_IX86)
    psy_safe_strncpy(arch_buf, UTILITY_ARCH_I386, buf_sz);
#else
    psy_safe_strncpy(arch_buf, UTILITY_ARCH_AMD64, buf_sz);
#endif

    return 0;
}

static const char *get_linker_name_for_deb_arch(const char *deb_arch) {
    if (!deb_arch) {
        return NULL;
    }
    if (strcmp(deb_arch, "arm64") == 0 || strcmp(deb_arch, "aarch64") == 0) {
        return "ld-linux-aarch64.so.1";
    }
    if (strcmp(deb_arch, "amd64") == 0 || strcmp(deb_arch, "x86_64") == 0) {
        return "ld-linux-x86-64.so.2";
    }
    if (strcmp(deb_arch, "armhf") == 0 || strcmp(deb_arch, "armv7l") == 0) {
        return "ld-linux-armhf.so.3";
    }
    if (strcmp(deb_arch, "riscv64") == 0) {
        return "ld-linux-riscv64-lp64d.so.1";
    }
    if (strcmp(deb_arch, "i386") == 0 || strcmp(deb_arch, "i686") == 0) {
        return "ld-linux.so.2";
    }
    return NULL;
}

void utility_psychic_anchor_dynamic_linker(const char *sysroot_path, const char *deb_arch, const char *gnu_triplet) {
    char lib_dir[PSY_PATH_MAX];
    char usr_lib_dir[PSY_PATH_MAX];
    char link_path[PSY_PATH_MAX];
    char target_path[PSY_PATH_MAX];
    char libc_so_path[PSY_PATH_MAX];
    char libc_so_6_path[PSY_PATH_MAX];
    char lib64_dir[PSY_PATH_MAX];
    char usr_lib64_dir[PSY_PATH_MAX];
    const char *linker_name;
    struct stat st;
    const char *root = (sysroot_path && sysroot_path[0] != '\0') ? sysroot_path : "/";

    if (!deb_arch || !gnu_triplet) {
        return;
    }

    if (psy_join2(lib_dir, sizeof(lib_dir), root, "lib") == 0) {
        if (lstat(lib_dir, &st) != 0) {
            (void)psy_mkdir_p(lib_dir, 0755);
        }
    }
    if (psy_join3(usr_lib_dir, sizeof(usr_lib_dir), root, "usr/lib", gnu_triplet) == 0) {
        (void)psy_mkdir_p(usr_lib_dir, 0755);
    }

    linker_name = get_linker_name_for_deb_arch(deb_arch);
    if (linker_name) {
        if (psy_join3(link_path, sizeof(link_path), root, "usr/lib", linker_name) == 0 &&
            psy_join2(target_path, sizeof(target_path), gnu_triplet, linker_name) == 0) {
            if (lstat(link_path, &st) != 0 || !S_ISREG(st.st_mode)) {
                (void)psy_atomic_symlink(target_path, link_path);
            }
        }

        if (strcmp(deb_arch, "amd64") == 0 || strcmp(deb_arch, "x86_64") == 0) {
            if (psy_join2(lib64_dir, sizeof(lib64_dir), root, "lib64") == 0 &&
                psy_join2(usr_lib64_dir, sizeof(usr_lib64_dir), root, "usr/lib64") == 0) {
                if (lstat(usr_lib64_dir, &st) != 0) {
                    (void)psy_mkdir_p(usr_lib64_dir, 0755);
                }
                if (lstat(lib64_dir, &st) != 0 || S_ISLNK(st.st_mode)) {
                    (void)psy_atomic_symlink("usr/lib64", lib64_dir);
                }
                if (psy_join2(link_path, sizeof(link_path), usr_lib64_dir, linker_name) == 0 &&
                    psy_join3(target_path, sizeof(target_path), "../lib", gnu_triplet, linker_name) == 0) {
                    if (lstat(link_path, &st) != 0 || !S_ISREG(st.st_mode)) {
                        (void)psy_atomic_symlink(target_path, link_path);
                    }
                }
            }
        }
    }

    if (psy_join2(libc_so_6_path, sizeof(libc_so_6_path), usr_lib_dir, "libc.so.6") == 0 &&
        psy_join2(libc_so_path, sizeof(libc_so_path), usr_lib_dir, "libc.so") == 0) {
        if (lstat(libc_so_6_path, &st) == 0 && lstat(libc_so_path, &st) != 0) {
            (void)psy_atomic_symlink("libc.so.6", libc_so_path);
        }
    }
}

int utility_psychic_prophecy_check(const char *sysroot_path, const char *target_arch) {
    char dir_buf[PSY_PATH_MAX];
    char marker_path[PSY_PATH_MAX];
    FILE *f;
    utility_target_spec_t spec;
    const char *eff_arch;

    if (!sysroot_path || sysroot_path[0] == '\0') {
        return -1;
    }
    eff_arch = (target_arch && target_arch[0] != '\0') ? target_arch : UTILITY_ARCH_AMD64;

    if (utility_psychic_parse_target_arch(eff_arch, &spec) != 0) {
        return -1;
    }

    (void)psy_mkdir_p(sysroot_path, 0755);
    if (psy_join2(dir_buf, sizeof(dir_buf), sysroot_path, "etc") == 0) {
        (void)psy_mkdir_p(dir_buf, 0755);
    }
    if (psy_join2(dir_buf, sizeof(dir_buf), sysroot_path, "var/lib/dpkg") == 0) {
        (void)psy_mkdir_p(dir_buf, 0755);
    }
    if (psy_join3(dir_buf, sizeof(dir_buf), sysroot_path, "usr/lib", spec.gnu_triplet) == 0) {
        (void)psy_mkdir_p(dir_buf, 0755);
    }
    if (psy_join3(dir_buf, sizeof(dir_buf), sysroot_path, "usr/include", spec.gnu_triplet) == 0) {
        (void)psy_mkdir_p(dir_buf, 0755);
    }

    if (psy_join2(marker_path, sizeof(marker_path), sysroot_path, "etc/utility_target_arch") == 0) {
        f = fopen(marker_path, "w");
        if (f) {
            fprintf(f, "%s:%s\n", spec.deb_arch, spec.gnu_triplet);
            fclose(f);
        }
    }

    utility_psychic_anchor_dynamic_linker(sysroot_path, spec.deb_arch, spec.gnu_triplet);
    utility_psychic_check_fhs_symlinks(sysroot_path);

    utility_psychic_free_target_spec(&spec);
    return 0;
}

int utility_psychic_resolve_virtual(const char *virtual_pkg, char *concrete_buf, size_t buf_sz) {
    if (!virtual_pkg || !concrete_buf || buf_sz == 0U) {
        return -1;
    }

    if (strcmp(virtual_pkg, "default-mta") == 0 || strcmp(virtual_pkg, "mail-transport-agent") == 0) {
        psy_safe_strncpy(concrete_buf, "postfix", buf_sz);
        return 0;
    }
    if (strcmp(virtual_pkg, "libc-dev") == 0) {
        psy_safe_strncpy(concrete_buf, "libc6-dev", buf_sz);
        return 0;
    }
    if (strcmp(virtual_pkg, "c-compiler") == 0) {
        psy_safe_strncpy(concrete_buf, "gcc", buf_sz);
        return 0;
    }
    if (strcmp(virtual_pkg, "cpp-compiler") == 0) {
        psy_safe_strncpy(concrete_buf, "g++", buf_sz);
        return 0;
    }
    if (strcmp(virtual_pkg, "awk") == 0) {
        psy_safe_strncpy(concrete_buf, "gawk", buf_sz);
        return 0;
    }
    if (strcmp(virtual_pkg, "pager") == 0) {
        psy_safe_strncpy(concrete_buf, "less", buf_sz);
        return 0;
    }

    psy_safe_strncpy(concrete_buf, virtual_pkg, buf_sz);
    return -1;
}

static int prefix_has_token(const char *s, size_t len, const char *token) {
    size_t tlen;
    size_t i;

    if (!s || !token || len == 0U) {
        return 0;
    }
    tlen = strlen(token);
    if (tlen == 0U || tlen > len) {
        return 0;
    }
    for (i = 0U; i + tlen <= len; i++) {
        if (strncmp(s + i, token, tlen) == 0) {
            return 1;
        }
    }
    return 0;
}

const char *utility_psychic_normalize_deb_arch(const char *arch) {
    const char *colon;
    size_t len;

    if (!arch) {
        return "amd64";
    }

    colon = strchr(arch, ':');
    if (colon) {
        const char *left = arch;
        len = (size_t)(colon - arch);
        if (len == 0U) {
            return "amd64";
        }

        if ((len == 7U && strncmp(left, "aarch64", 7U) == 0) ||
            (len == 5U && strncmp(left, "arm64", 5U) == 0) ||
            prefix_has_token(left, len, "aarch64") ||
            prefix_has_token(left, len, "arm64")) {
            return "arm64";
        }
        if ((len == 6U && strncmp(left, "x86_64", 6U) == 0) ||
            (len == 5U && strncmp(left, "amd64", 5U) == 0) ||
            prefix_has_token(left, len, "x86_64") ||
            prefix_has_token(left, len, "amd64")) {
            return "amd64";
        }
        if ((len == 7U && strncmp(left, "riscv64", 7U) == 0) ||
            prefix_has_token(left, len, "riscv64")) {
            return "riscv64";
        }
        if ((len == 5U && strncmp(left, "armhf", 5U) == 0) ||
            (len == 6U && strncmp(left, "armv7l", 6U) == 0) ||
            prefix_has_token(left, len, "armhf") ||
            prefix_has_token(left, len, "armv7") ||
            prefix_has_token(left, len, "gnueabihf")) {
            return "armhf";
        }
        if ((len == 4U && strncmp(left, "i386", 4U) == 0) ||
            (len == 4U && strncmp(left, "i686", 4U) == 0) ||
            prefix_has_token(left, len, "i386") ||
            prefix_has_token(left, len, "i686")) {
            return "i386";
        }

        {
            static char ring[4][64];
            static int ring_idx = 0;
            char *buf;
            ring_idx = (ring_idx + 1) % 4;
            buf = ring[ring_idx];
            if (len >= 64U) {
                len = 63U;
            }
            memcpy(buf, arch, len);
            buf[len] = '\0';
            return buf;
        }
    }

    if (strcmp(arch, "aarch64") == 0 || strcmp(arch, "arm64") == 0 ||
        strstr(arch, "aarch64") || strstr(arch, "arm64")) {
        return "arm64";
    }
    if (strcmp(arch, "x86_64") == 0 || strcmp(arch, "amd64") == 0 ||
        strstr(arch, "x86_64") || strstr(arch, "amd64")) {
        return "amd64";
    }
    if (strcmp(arch, "riscv64") == 0 || strstr(arch, "riscv64")) {
        return "riscv64";
    }
    if (strcmp(arch, "armhf") == 0 || strcmp(arch, "armv7l") == 0 ||
        strstr(arch, "armhf") || strstr(arch, "armv7") || strstr(arch, "gnueabihf")) {
        return "armhf";
    }
    if (strcmp(arch, "i386") == 0 || strcmp(arch, "i686") == 0 ||
        strstr(arch, "i386") || strstr(arch, "i686")) {
        return "i386";
    }
    return arch;
}

int utility_psychic_guard_protected_symlink(const char *path) {
    struct stat st;
    char target[PSY_PATH_MAX];
    ssize_t len;
    int col;

    if (!path) {
        return 0;
    }
    if (lstat(path, &st) != 0) {
        return 0;
    }

    col = utility_ui_use_color(stderr);
    if (S_ISLNK(st.st_mode)) {
        len = readlink(path, target, sizeof(target) - 1U);
        if (len < 0) {
            fprintf(stderr, "%s[psychic warning]%s Protected symlink %s is dangling/broken!\n",
                    col ? "\033[1;33m" : "", col ? "\033[0m" : "", path);
            return -1;
        }
        target[(size_t)len] = '\0';
        if (stat(path, &st) != 0) {
            fprintf(stderr, "%s[psychic warning]%s Protected symlink %s -> %s points to non-existent target!\n",
                    col ? "\033[1;33m" : "", col ? "\033[0m" : "", path, target);
            return -1;
        }
    }
    return 0;
}

int utility_psychic_check_fhs_symlinks(const char *sysroot_path) {
    char path_buf[PSY_PATH_MAX];
    char target_dir[PSY_PATH_MAX];
    struct stat st;
    static const char *const fhs_links[4]   = { "lib", "lib64", "bin", "sbin" };
    static const char *const fhs_targets[4] = { "usr/lib", "usr/lib64", "usr/bin", "usr/sbin" };
    size_t i;
    const char *root = (sysroot_path && sysroot_path[0] != '\0') ? sysroot_path : "/";

    for (i = 0U; i < 4U; i++) {
        if (psy_join2(target_dir, sizeof(target_dir), root, fhs_targets[i]) == 0 &&
            lstat(target_dir, &st) != 0) {
            (void)psy_mkdir_p(target_dir, 0755);
        }
    }

    for (i = 0U; i < 4U; i++) {
        if (psy_join2(path_buf, sizeof(path_buf), root, fhs_links[i]) != 0) {
            continue;
        }
        if (lstat(path_buf, &st) == 0) {
            if (S_ISLNK(st.st_mode) && stat(path_buf, &st) != 0) {
                if (psy_join2(target_dir, sizeof(target_dir), root, fhs_targets[i]) == 0) {
                    (void)psy_mkdir_p(target_dir, 0755);
                }
            }
        } else {
            (void)psy_atomic_symlink(fhs_targets[i], path_buf);
        }
    }

    if (psy_join2(path_buf, sizeof(path_buf), root, "bin/ls") == 0) {
        (void)utility_psychic_guard_protected_symlink(path_buf);
    }
    return 0;
}

int utility_psychic_prophesy_missing_package(const char *sysroot_path,
                                              const char *missing_item,
                                              const char *deb_arch,
                                              char *out_pkg_buf,
                                              size_t buf_sz) {
    const char *norm_arch;
    char clean_item[256];
    const char *cand_pkg = NULL;
    int col;

    (void)sysroot_path;
    if (!missing_item || !out_pkg_buf || buf_sz == 0U) {
        return -1;
    }
    norm_arch = utility_psychic_normalize_deb_arch(deb_arch);

    if (missing_item[0] == '<') {
        size_t len = strlen(missing_item);
        if (len > 2U && missing_item[len - 1U] == '>' && len - 2U < sizeof(clean_item)) {
            memcpy(clean_item, missing_item + 1, len - 2U);
            clean_item[len - 2U] = '\0';
        } else {
            (void)psy_copy_str(clean_item, sizeof(clean_item), missing_item);
        }
    } else if (strcmp(missing_item, "-lz") == 0) {
        (void)psy_copy_str(clean_item, sizeof(clean_item), "zlib.h");
    } else if (strcmp(missing_item, "-lssl") == 0 || strcmp(missing_item, "-lcrypto") == 0) {
        (void)psy_copy_str(clean_item, sizeof(clean_item), "openssl/ssl.h");
    } else {
        (void)psy_copy_str(clean_item, sizeof(clean_item), missing_item);
    }

    if (strcmp(clean_item, "zlib.h") == 0) cand_pkg = "zlib1g-dev";
    else if (strcmp(clean_item, "openssl/ssl.h") == 0) cand_pkg = "libssl-dev";
    else if (strcmp(clean_item, "sqlite3.h") == 0) cand_pkg = "libsqlite3-dev";
    else if (strcmp(clean_item, "curl/curl.h") == 0) cand_pkg = "libcurl4-openssl-dev";
    else if (strcmp(clean_item, "ffi.h") == 0) cand_pkg = "libffi-dev";
    else if (strcmp(clean_item, "glib.h") == 0) cand_pkg = "libglib2.0-dev";
    else if (strcmp(clean_item, "libtool") == 0) cand_pkg = "libtool";
    else if (strcmp(clean_item, "m4") == 0) cand_pkg = "m4";

    if (cand_pkg) {
        if (psy_copy_str(out_pkg_buf, buf_sz, cand_pkg) != 0 ||
            psy_append_str(out_pkg_buf, buf_sz, ":") != 0 ||
            psy_append_str(out_pkg_buf, buf_sz, norm_arch) != 0) {
            return -1;
        }
        col = utility_ui_use_color(stdout);
        printf("%s[psychic prophecy]%s Missing '%s' -> %s\n",
               col ? "\033[1;36m" : "", col ? "\033[0m" : "",
               missing_item, out_pkg_buf);
        return 0;
    }

    return -1;
}

int utility_psychic_reconcile_ld_symlink(const char *sysroot_path) {
    utility_psychic_opts_t opts;
    utility_psychic_report_t rep;
    const char *root = (sysroot_path && sysroot_path[0] != '\0') ? sysroot_path : "/";
    char ld_path[PSY_PATH_MAX];
    char sh_path[PSY_PATH_MAX];
    char cand_path[PSY_PATH_MAX];
    struct stat st;
    struct stat target_st;
    int col;

    /* Delegate core usr-merge & atomic dynamic linker reconciliation to doctor engine */
    utility_psychic_opts_init(&opts);
    opts.root_dir = root;
    opts.distro_id = UTILITY_PSYCHIC_DISTRO_AUTO;
    opts.flags = UTILITY_PSYCHIC_FLAG_FIX | UTILITY_PSYCHIC_FLAG_QUIET;
    if (strcmp(root, "/") == 0) {
        const char *env_live = getenv(UTILITY_LIVE_ROOT_ENV_VAR);
        if (env_live && strcmp(env_live, "1") == 0) {
            opts.flags |= UTILITY_PSYCHIC_FLAG_ALLOW_LIVE;
        }
    }
    (void)utility_psychic_repair(&opts, &rep);

    /* Never mutate live "/" for legacy binutils /bin/sh heuristics unless latched */
    if (strcmp(root, "/") == 0) {
        const char *env_live = getenv(UTILITY_LIVE_ROOT_ENV_VAR);
        if (!env_live || strcmp(env_live, "1") != 0) {
            return 0;
        }
    }

    col = utility_ui_use_color(stdout);

    /* Reconcile /usr/bin/ld atomically only if binutils linker candidate is present */
    if (psy_join2(ld_path, sizeof(ld_path), root, "usr/bin/ld") == 0) {
        if (lstat(ld_path, &st) != 0 || (S_ISLNK(st.st_mode) && stat(ld_path, &target_st) != 0)) {
            static const char *const candidates[4] = {
                "x86_64-linux-gnu-ld.bfd",
                "aarch64-linux-gnu-ld.bfd",
                "ld.bfd",
                "ld.gold"
            };
            size_t c;
            for (c = 0U; c < 4U; c++) {
                if (psy_join3(cand_path, sizeof(cand_path), root, "usr/bin", candidates[c]) == 0 &&
                    stat(cand_path, &target_st) == 0) {
                    const char *best = (c == 0U) ? "x86_64-linux-gnu-ld" : candidates[c];
                    if (psy_atomic_symlink(best, ld_path) == 0) {
                        fprintf(stdout, "%s[psychic linker]%s /usr/bin/ld -> %s\n",
                                col ? "\033[1;36m" : "", col ? "\033[0m" : "", best);
                    }
                    break;
                }
            }
        }
    }

    /* Reconcile /bin/sh atomically */
    if (psy_join2(sh_path, sizeof(sh_path), root, "bin/sh") == 0) {
        if (lstat(sh_path, &st) != 0 || (S_ISLNK(st.st_mode) && stat(sh_path, &target_st) != 0)) {
            const char *shell_tgt = "bash";
            if (psy_join2(cand_path, sizeof(cand_path), root, "usr/bin/dash") == 0 &&
                stat(cand_path, &target_st) == 0) {
                shell_tgt = "dash";
            }
            if (psy_atomic_symlink(shell_tgt, sh_path) == 0) {
                fprintf(stdout, "%s[psychic shell]%s /bin/sh -> %s\n",
                        col ? "\033[1;36m" : "", col ? "\033[0m" : "", shell_tgt);
            }
        }
    }

    return 0;
}

int utility_psychic_inject_matryoshka_essentials(
    const char **pkg_names_in,
    int count_in,
    char ***pkg_names_out,
    int *count_out
) {
    int has_libc = 0;
    int has_bash = 0;
    int need_libc = 0;
    int need_bash = 0;
    int new_count;
    int i;
    int out_idx;
    char **out_list;
    struct stat st;
    int col;

    if (!pkg_names_in || count_in <= 0 || !pkg_names_out || !count_out) {
        return -1;
    }

    if (lstat("/lib64", &st) != 0 || stat("/lib64", &st) != 0) {
        need_libc = 1;
    }
    if (lstat("/bin/bash", &st) != 0 || stat("/bin/bash", &st) != 0) {
        need_bash = 1;
    }

    for (i = 0; i < count_in; i++) {
        if (pkg_names_in[i]) {
            if (strcmp(pkg_names_in[i], "libc6") == 0 || strncmp(pkg_names_in[i], "libc6", 5U) == 0) {
                has_libc = 1;
            }
            if (strcmp(pkg_names_in[i], "bash") == 0) {
                has_bash = 1;
            }
        }
    }

    new_count = count_in + ((need_libc && !has_libc) ? 1 : 0) + ((need_bash && !has_bash) ? 1 : 0);
    out_list = (char **)malloc((size_t)new_count * sizeof(char *));
    if (!out_list) {
        return -1;
    }

    col = utility_ui_use_color(stdout);
    out_idx = 0;
    if (need_libc && !has_libc) {
        out_list[out_idx++] = psy_strdup("libc6");
        fprintf(stdout, "%s[psychic matryoshka]%s Injected missing core runtime -> libc6\n",
                col ? "\033[1;36m" : "", col ? "\033[0m" : "");
    }
    if (need_bash && !has_bash) {
        out_list[out_idx++] = psy_strdup("bash");
        fprintf(stdout, "%s[psychic matryoshka]%s Injected missing interpreter -> bash\n",
                col ? "\033[1;36m" : "", col ? "\033[0m" : "");
    }

    for (i = 0; i < count_in; i++) {
        if (pkg_names_in[i]) {
            out_list[out_idx++] = psy_strdup(pkg_names_in[i]);
        }
    }

    *pkg_names_out = out_list;
    *count_out = out_idx;
    return 0;
}
