#define _POSIX_C_SOURCE 200809L
/******************************************************************************
- Filename:    test_utility_psychic.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Strict ANSI C89 unit & adversarial test suite for Layer 0
               utility_psychic ("doctor") tri-distro root, usr-merge,
               dynamic linker, pure-C89 ELF32/ELF64, --merge-split, and
               --check-db integrity engine.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_psychic.h"
#include "utility_resolver.h"
#include "utility_tri_pkg.h"
#include "utility_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>

static unsigned long g_pass = 0UL;
static unsigned long g_fail = 0UL;

static void check_cond(int cond, const char *label) {
    if (cond) {
        g_pass++;
    } else {
        g_fail++;
        fprintf(stderr, "FAIL: %s\n", label);
    }
}

/* --- Pure C89 String & Filesystem Helpers (Zero snprintf / Zero strdup) --- */

static int t_copy(char *dst, size_t dst_sz, const char *src) {
    size_t len;
    if (!dst || !src || dst_sz == 0U) {
        return -1;
    }
    len = strlen(src);
    if (len >= dst_sz) {
        return -1;
    }
    memcpy(dst, src, len + 1U);
    return 0;
}

static int t_append(char *dst, size_t dst_sz, const char *src) {
    size_t dlen;
    size_t slen;
    if (!dst || !src || dst_sz == 0U) {
        return -1;
    }
    dlen = strlen(dst);
    slen = strlen(src);
    if (dlen + slen >= dst_sz) {
        return -1;
    }
    memcpy(dst + dlen, src, slen + 1U);
    return 0;
}

static int t_append_ulong(char *dst, size_t dst_sz, unsigned long val) {
    char tmp[32];
    size_t idx = 0U;
    size_t i;
    if (val == 0UL) {
        tmp[idx++] = '0';
    } else {
        while (val > 0UL && idx < sizeof(tmp) - 1U) {
            tmp[idx++] = (char)('0' + (val % 10UL));
            val /= 10UL;
        }
    }
    for (i = 0U; i < idx / 2U; i++) {
        char c = tmp[i];
        tmp[i] = tmp[idx - 1U - i];
        tmp[idx - 1U - i] = c;
    }
    tmp[idx] = '\0';
    return t_append(dst, dst_sz, tmp);
}

static int t_join2(char *out, size_t out_sz, const char *a, const char *b) {
    size_t alen;
    if (!out || !a || !b || out_sz == 0U) {
        return -1;
    }
    if (t_copy(out, out_sz, a) != 0) {
        return -1;
    }
    alen = strlen(out);
    if (alen > 0U && out[alen - 1U] != '/' && b[0] != '/') {
        if (t_append(out, out_sz, "/") != 0) {
            return -1;
        }
    }
    return t_append(out, out_sz, b);
}

static int t_mkdir_p(const char *path) {
    char buf[1024];
    size_t len;
    size_t i;

    if (!path || path[0] == '\0') {
        return -1;
    }
    if (t_copy(buf, sizeof(buf), path) != 0) {
        return -1;
    }
    len = strlen(buf);
    for (i = 1U; i < len; i++) {
        if (buf[i] == '/') {
            buf[i] = '\0';
            if (mkdir(buf, 0755) != 0 && errno != EEXIST) {
                return -1;
            }
            buf[i] = '/';
        }
    }
    if (mkdir(buf, 0755) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

static int t_rm_rf(const char *path) {
    struct stat st;
    DIR *dp;
    struct dirent *de;
    char child[1024];

    if (!path || lstat(path, &st) != 0) {
        return 0;
    }
    if (!S_ISDIR(st.st_mode)) {
        return unlink(path);
    }
    dp = opendir(path);
    if (dp) {
        while ((de = readdir(dp)) != NULL) {
            if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
                continue;
            }
            if (t_join2(child, sizeof(child), path, de->d_name) == 0) {
                t_rm_rf(child);
            }
        }
        closedir(dp);
    }
    return rmdir(path);
}

static int t_write_bytes(const char *path, const unsigned char *data, size_t len, mode_t mode) {
    int fd;
    size_t off = 0U;

    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return -1;
    }
    while (off < len) {
        ssize_t w = write(fd, data + off, len - off);
        if (w <= 0) {
            close(fd);
            return -1;
        }
        off += (size_t)w;
    }
    if (fchmod(fd, mode) != 0) {
        close(fd);
        return -1;
    }
    close(fd);
    return 0;
}

static int t_write_text(const char *path, const char *text, mode_t mode) {
    return t_write_bytes(path, (const unsigned char *)text, strlen(text), mode);
}

static int t_readlink_eq(const char *path, const char *expected) {
    char buf[1024];
    ssize_t n = readlink(path, buf, sizeof(buf) - 1U);
    if (n < 0) {
        return 0;
    }
    buf[(size_t)n] = '\0';
    return strcmp(buf, expected) == 0;
}

/* --- Synthetic Pure-C89 Little-Endian ELF64 & ELF32 Generator --- */

static void wr_le16(unsigned char *p, uint16_t v) {
    p[0] = (unsigned char)(v & 0xFFU);
    p[1] = (unsigned char)((v >> 8) & 0xFFU);
}

static void wr_le32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)(v & 0xFFU);
    p[1] = (unsigned char)((v >> 8) & 0xFFU);
    p[2] = (unsigned char)((v >> 16) & 0xFFU);
    p[3] = (unsigned char)((v >> 24) & 0xFFU);
}

static void wr_le64(unsigned char *p, uint64_t v) {
    wr_le32(p, (uint32_t)(v & 0xFFFFFFFFUL));
    wr_le32(p + 4, (uint32_t)((v >> 32) & 0xFFFFFFFFUL));
}

typedef struct {
    unsigned char ei_class;   /* 1 = ELF32, 2 = ELF64 */
    uint16_t      e_type;     /* 2 = ET_EXEC, 3 = ET_DYN */
    uint16_t      e_machine;  /* 62 = x86_64, 3 = i386, 183 = aarch64 */
    const char   *interp;     /* optional PT_INTERP */
    const char   *soname;     /* optional DT_SONAME */
    const char   *needed[4];  /* optional DT_NEEDED list */
    size_t        needed_cnt;
    const char   *runpath;    /* optional DT_RUNPATH */
} synth_elf_spec_t;

static int t_write_synth_elf(const char *path, const synth_elf_spec_t *spec, mode_t mode) {
    unsigned char buf[4096];
    size_t ehdr_sz;
    size_t phent_sz;
    uint16_t phnum = 1U; /* Always include PT_LOAD covering full file at vaddr 0 */
    size_t phoff;
    size_t cur;
    size_t interp_off = 0U;
    size_t interp_sz = 0U;
    size_t dynstr_off = 0U;
    size_t dynstr_sz = 0U;
    size_t dyn_off = 0U;
    size_t dyn_sz = 0U;
    size_t soname_idx = 0U;
    size_t runpath_idx = 0U;
    size_t needed_idx[4];
    int has_dyn = 0;
    size_t i;
    size_t ph_idx = 0U;

    memset(buf, 0, sizeof(buf));
    memset(needed_idx, 0, sizeof(needed_idx));

    if (spec->soname || spec->needed_cnt > 0U || spec->runpath) {
        has_dyn = 1;
    }
    if (spec->interp) {
        phnum++;
    }
    if (has_dyn) {
        phnum++;
    }

    ehdr_sz  = (spec->ei_class == 2U) ? 64U : 52U;
    phent_sz = (spec->ei_class == 2U) ? 56U : 32U;
    phoff    = ehdr_sz;
    cur      = phoff + ((size_t)phnum * phent_sz);

    /* Place PT_INTERP string */
    if (spec->interp) {
        interp_off = cur;
        interp_sz  = strlen(spec->interp) + 1U;
        if (cur + interp_sz >= sizeof(buf)) {
            return -1;
        }
        memcpy(buf + cur, spec->interp, interp_sz);
        cur += interp_sz;
    }

    /* Align to 8 bytes */
    cur = (cur + 7U) & ~((size_t)7U);

    /* Build .dynstr table */
    if (has_dyn) {
        dynstr_off = cur;
        buf[cur++] = '\0'; /* index 0 = empty string */
        if (spec->soname) {
            size_t sl = strlen(spec->soname) + 1U;
            soname_idx = cur - dynstr_off;
            if (cur + sl >= sizeof(buf)) {
                return -1;
            }
            memcpy(buf + cur, spec->soname, sl);
            cur += sl;
        }
        for (i = 0U; i < spec->needed_cnt && i < 4U; i++) {
            size_t nl = strlen(spec->needed[i]) + 1U;
            needed_idx[i] = cur - dynstr_off;
            if (cur + nl >= sizeof(buf)) {
                return -1;
            }
            memcpy(buf + cur, spec->needed[i], nl);
            cur += nl;
        }
        if (spec->runpath) {
            size_t rl = strlen(spec->runpath) + 1U;
            runpath_idx = cur - dynstr_off;
            if (cur + rl >= sizeof(buf)) {
                return -1;
            }
            memcpy(buf + cur, spec->runpath, rl);
            cur += rl;
        }
        dynstr_sz = cur - dynstr_off;
        cur = (cur + 7U) & ~((size_t)7U);

        /* Emit PT_DYNAMIC entries */
        dyn_off = cur;
        if (spec->ei_class == 2U) {
            /* DT_STRTAB (5) */
            wr_le64(buf + cur, 5U); wr_le64(buf + cur + 8, (uint64_t)dynstr_off); cur += 16U;
            /* DT_STRSZ (10) */
            wr_le64(buf + cur, 10U); wr_le64(buf + cur + 8, (uint64_t)dynstr_sz); cur += 16U;
            if (spec->soname) {
                /* DT_SONAME (14) */
                wr_le64(buf + cur, 14U); wr_le64(buf + cur + 8, (uint64_t)soname_idx); cur += 16U;
            }
            for (i = 0U; i < spec->needed_cnt && i < 4U; i++) {
                /* DT_NEEDED (1) */
                wr_le64(buf + cur, 1U); wr_le64(buf + cur + 8, (uint64_t)needed_idx[i]); cur += 16U;
            }
            if (spec->runpath) {
                /* DT_RUNPATH (29) */
                wr_le64(buf + cur, 29U); wr_le64(buf + cur + 8, (uint64_t)runpath_idx); cur += 16U;
            }
            /* DT_NULL (0) */
            wr_le64(buf + cur, 0U); wr_le64(buf + cur + 8, 0U); cur += 16U;
        } else {
            wr_le32(buf + cur, 5U); wr_le32(buf + cur + 4, (uint32_t)dynstr_off); cur += 8U;
            wr_le32(buf + cur, 10U); wr_le32(buf + cur + 4, (uint32_t)dynstr_sz); cur += 8U;
            if (spec->soname) {
                wr_le32(buf + cur, 14U); wr_le32(buf + cur + 4, (uint32_t)soname_idx); cur += 8U;
            }
            for (i = 0U; i < spec->needed_cnt && i < 4U; i++) {
                wr_le32(buf + cur, 1U); wr_le32(buf + cur + 4, (uint32_t)needed_idx[i]); cur += 8U;
            }
            if (spec->runpath) {
                wr_le32(buf + cur, 29U); wr_le32(buf + cur + 4, (uint32_t)runpath_idx); cur += 8U;
            }
            wr_le32(buf + cur, 0U); wr_le32(buf + cur + 4, 0U); cur += 8U;
        }
        dyn_sz = cur - dyn_off;
    }

    /* ELF Identification Header */
    buf[0] = 0x7FU;
    buf[1] = 'E';
    buf[2] = 'L';
    buf[3] = 'F';
    buf[4] = spec->ei_class;
    buf[5] = 1U; /* ELFDATA2LSB */
    buf[6] = 1U; /* EV_CURRENT */

    wr_le16(buf + 16, spec->e_type);
    wr_le16(buf + 18, spec->e_machine);
    wr_le32(buf + 20, 1U);

    if (spec->ei_class == 2U) {
        wr_le64(buf + 32, (uint64_t)phoff);
        wr_le16(buf + 52, (uint16_t)ehdr_sz);
        wr_le16(buf + 54, (uint16_t)phent_sz);
        wr_le16(buf + 56, phnum);
    } else {
        wr_le32(buf + 28, (uint32_t)phoff);
        wr_le16(buf + 40, (uint16_t)ehdr_sz);
        wr_le16(buf + 42, (uint16_t)phent_sz);
        wr_le16(buf + 44, phnum);
    }

    /* Program Header 0: PT_LOAD (type = 1) covering entire file at vaddr 0 */
    {
        unsigned char *ph = buf + phoff + (ph_idx * phent_sz);
        ph_idx++;
        if (spec->ei_class == 2U) {
            wr_le32(ph + 0, 1U);
            wr_le32(ph + 4, 5U); /* PF_R | PF_X */
            wr_le64(ph + 8, 0U);
            wr_le64(ph + 16, 0U);
            wr_le64(ph + 24, 0U);
            wr_le64(ph + 32, (uint64_t)cur);
            wr_le64(ph + 40, (uint64_t)cur);
            wr_le64(ph + 48, 4096U);
        } else {
            wr_le32(ph + 0, 1U);
            wr_le32(ph + 4, 0U);
            wr_le32(ph + 8, 0U);
            wr_le32(ph + 12, 0U);
            wr_le32(ph + 16, (uint32_t)cur);
            wr_le32(ph + 20, (uint32_t)cur);
            wr_le32(ph + 24, 5U);
            wr_le32(ph + 28, 4096U);
        }
    }

    /* Optional PT_INTERP (type = 3) */
    if (spec->interp) {
        unsigned char *ph = buf + phoff + (ph_idx * phent_sz);
        ph_idx++;
        if (spec->ei_class == 2U) {
            wr_le32(ph + 0, 3U);
            wr_le32(ph + 4, 4U);
            wr_le64(ph + 8, (uint64_t)interp_off);
            wr_le64(ph + 16, (uint64_t)interp_off);
            wr_le64(ph + 24, (uint64_t)interp_off);
            wr_le64(ph + 32, (uint64_t)interp_sz);
            wr_le64(ph + 40, (uint64_t)interp_sz);
            wr_le64(ph + 48, 1U);
        } else {
            wr_le32(ph + 0, 3U);
            wr_le32(ph + 4, (uint32_t)interp_off);
            wr_le32(ph + 8, (uint32_t)interp_off);
            wr_le32(ph + 12, (uint32_t)interp_off);
            wr_le32(ph + 16, (uint32_t)interp_sz);
            wr_le32(ph + 20, (uint32_t)interp_sz);
            wr_le32(ph + 24, 4U);
            wr_le32(ph + 28, 1U);
        }
    }

    /* Optional PT_DYNAMIC (type = 2) */
    if (has_dyn) {
        unsigned char *ph = buf + phoff + (ph_idx * phent_sz);
        ph_idx++;
        if (spec->ei_class == 2U) {
            wr_le32(ph + 0, 2U);
            wr_le32(ph + 4, 6U);
            wr_le64(ph + 8, (uint64_t)dyn_off);
            wr_le64(ph + 16, (uint64_t)dyn_off);
            wr_le64(ph + 24, (uint64_t)dyn_off);
            wr_le64(ph + 32, (uint64_t)dyn_sz);
            wr_le64(ph + 40, (uint64_t)dyn_sz);
            wr_le64(ph + 48, 8U);
        } else {
            wr_le32(ph + 0, 2U);
            wr_le32(ph + 4, (uint32_t)dyn_off);
            wr_le32(ph + 8, (uint32_t)dyn_off);
            wr_le32(ph + 12, (uint32_t)dyn_off);
            wr_le32(ph + 16, (uint32_t)dyn_sz);
            wr_le32(ph + 20, (uint32_t)dyn_sz);
            wr_le32(ph + 24, 6U);
            wr_le32(ph + 28, 4U);
        }
    }

    return t_write_bytes(path, buf, cur, mode);
}

/* ============================================================================
 * Section 1: ABI Defaults & Legacy runepkg Compatibility Tests
 * ========================================================================== */

static void test_abi_and_legacy(void) {
    utility_psychic_opts_t opts;
    char *pkg = NULL;
    char *qual = NULL;
    char vbuf[128];

    utility_psychic_opts_init(&opts);
    check_cond(strcmp(opts.root_dir, "/") == 0, "opts_init default root_dir == /");
    check_cond(opts.distro_id == UTILITY_PSYCHIC_DISTRO_AUTO, "opts_init default AUTO");
    check_cond(opts.flags == 0U, "opts_init default flags == 0 (read-only)");
    check_cond(opts.max_entries == UTILITY_PSYCHIC_DEFAULT_MAX_ENTRIES, "opts_init default max_entries");
    check_cond(opts.reserved == 0U, "opts_init reserved == 0");

    check_cond(strcmp(utility_psychic_distro_name(UTILITY_PSYCHIC_DISTRO_AUTO), "auto") == 0, "distro_name auto");
    check_cond(strcmp(utility_psychic_distro_name(UTILITY_PSYCHIC_DISTRO_DEB), "deb") == 0, "distro_name deb");
    check_cond(strcmp(utility_psychic_distro_name(UTILITY_PSYCHIC_DISTRO_RPM), "rpm") == 0, "distro_name rpm");
    check_cond(strcmp(utility_psychic_distro_name(UTILITY_PSYCHIC_DISTRO_ARCH), "arch") == 0, "distro_name arch");
    check_cond(strcmp(utility_psychic_distro_name(UTILITY_PSYCHIC_DISTRO_MUSL), "musl") == 0, "distro_name musl");

    /* Legacy runepkg multi-arch helpers */
    check_cond(strcmp(utility_psychic_normalize_deb_arch("x86_64"), "amd64") == 0, "legacy normalize x86_64->amd64");
    check_cond(strcmp(utility_psychic_normalize_deb_arch("aarch64"), "arm64") == 0, "legacy normalize aarch64->arm64");
    check_cond(utility_psychic_parse_qualifier("libc6:any", &pkg, &qual) == 0, "legacy parse_qualifier");
    check_cond(pkg && strcmp(pkg, "libc6") == 0 && qual && strcmp(qual, "any") == 0, "legacy qualifier parts");
    free(pkg);
    free(qual);
    check_cond(utility_psychic_parse_multiarch_mode("same") == UTILITY_MA_SAME, "legacy ma same");
    check_cond(utility_psychic_parse_multiarch_mode("foreign") == UTILITY_MA_FOREIGN, "legacy ma foreign");
    check_cond(utility_psychic_resolve_virtual("awk", vbuf, sizeof(vbuf)) == 0 && strcmp(vbuf, "gawk") == 0,
               "legacy resolve_virtual awk->gawk");
}

/* ============================================================================
 * Section 2: Gate 0 Fail-Closed Security & Live-Root Protection
 * ========================================================================== */

static void test_security_and_live_root(void) {
    utility_psychic_opts_t opts;
    utility_psychic_report_t rep;
    int rc;

    /* 1. Relative root rejected */
    utility_psychic_opts_init(&opts);
    opts.root_dir = "relative/root";
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET;
    rc = utility_psychic_scan(&opts, &rep);
    check_cond(rc == 2 && rep.fatal_errors > 0U, "relative root rejected rc=2");

    /* 2. Traversal root rejected */
    utility_psychic_opts_init(&opts);
    opts.root_dir = "/tmp/../etc";
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET;
    rc = utility_psychic_scan(&opts, &rep);
    check_cond(rc == 2 && rep.fatal_errors > 0U, ".. traversal root rejected rc=2");

    /* 3. Protected host directory /etc rejected */
    utility_psychic_opts_init(&opts);
    opts.root_dir = "/etc";
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET;
    rc = utility_psychic_scan(&opts, &rep);
    check_cond(rc == 2 && rep.fatal_errors > 0U, "protected /etc root rejected rc=2");

    /* 4. Live "/" --fix without dual latch refused */
    unsetenv("ARCH_UTILS_ALLOW_LIVE_ROOT");
    utility_psychic_opts_init(&opts);
    opts.root_dir = "/";
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET;
    rc = utility_psychic_repair(&opts, &rep);
    check_cond(rc == 2 && rep.fatal_errors > 0U, "live / repair without latch refused rc=2");

    /* 5. Live "/" --fix with flag only (missing env var) refused */
    utility_psychic_opts_init(&opts);
    opts.root_dir = "/";
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET | UTILITY_PSYCHIC_FLAG_ALLOW_LIVE;
    rc = utility_psychic_repair(&opts, &rep);
    check_cond(rc == 2 && rep.fatal_errors > 0U, "live / repair with half latch refused rc=2");

    /* 6. Live "/" --fix --merge-split UNCONDITIONALLY REFUSED even with FULL dual latch */
    setenv("ARCH_UTILS_ALLOW_LIVE_ROOT", "1", 1);
    utility_psychic_opts_init(&opts);
    opts.root_dir = "/";
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET |
                 UTILITY_PSYCHIC_FLAG_FIX |
                 UTILITY_PSYCHIC_FLAG_ALLOW_LIVE |
                 UTILITY_PSYCHIC_FLAG_MERGE_SPLIT;
    rc = utility_psychic_repair(&opts, &rep);
    check_cond(rc == 2 && rep.fatal_errors > 0U, "live / --merge-split refused even with dual latch rc=2");
    unsetenv("ARCH_UTILS_ALLOW_LIVE_ROOT");

    /* 7. utility_tri_pkg_reconcile_fhs_ld on live "/" without env latch blocked */
    check_cond(utility_tri_pkg_reconcile_fhs_ld("/", "amd64") == UTILITY_ERR_LIVE_ROOT_BLOCKED,
               "tri_pkg_reconcile_fhs_ld live / blocked without latch");
}

/* ============================================================================
 * Section 3: Tri-Distro Synthetic Root Matrix (DEB / ARCH / RPM / MUSL / AUTO)
 * ========================================================================== */

static void test_tri_distro_matrix(const char *base_tmp) {
    char root[1024];
    char p[1024];
    utility_psychic_opts_t opts;
    utility_psychic_report_t rep;
    synth_elf_spec_t loader_spec;
    struct stat st_before;
    struct stat st_after;
    int rc;

    memset(&loader_spec, 0, sizeof(loader_spec));
    loader_spec.ei_class  = 2U;
    loader_spec.e_type    = 3U; /* ET_DYN */
    loader_spec.e_machine = 62U; /* x86_64 */
    loader_spec.soname    = "ld-linux-x86-64.so.2";

    /* --- 3A: Debian Bookworm+ (physical-parent relative depth & absolute link fix) --- */
    t_join2(root, sizeof(root), base_tmp, "deb_root");
    t_join2(p, sizeof(p), root, "etc"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/bin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/sbin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/lib64"); t_mkdir_p(p);

    t_join2(p, sizeof(p), root, "etc/os-release");
    t_write_text(p, "ID=debian\nVERSION_ID=\"12\"\n", 0644);

    /* Deliberately absolute bin -> /usr/bin (should normalize to usr/bin) */
    t_join2(p, sizeof(p), root, "bin");  symlink("/usr/bin", p);
    t_join2(p, sizeof(p), root, "sbin"); symlink("usr/sbin", p);
    t_join2(p, sizeof(p), root, "lib");  symlink("usr/lib", p);
    t_join2(p, sizeof(p), root, "lib64"); symlink("usr/lib64", p);

    /* Real loader binary in usr/lib/x86_64-linux-gnu/ with broken 0644 perms (non-exec) */
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2");
    check_cond(t_write_synth_elf(p, &loader_spec, 0644) == 0, "deb write loader");

    /* Read-only scan detects DEB, absolute link, missing loader symlink, and perm issue */
    utility_psychic_opts_init(&opts);
    opts.root_dir = root;
    opts.distro_id = UTILITY_PSYCHIC_DISTRO_AUTO;
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET;
    rc = utility_psychic_scan(&opts, &rep);
    check_cond(rc == 1, "deb ro scan rc=1");
    check_cond(rep.detected_distro == UTILITY_PSYCHIC_DISTRO_DEB, "deb auto-detected");
    check_cond(rep.abs_links_found >= 1U, "deb detected absolute bin -> /usr/bin");
    check_cond(rep.perm_issues >= 1U, "deb detected non-exec loader");

    /* Repair atomically */
    rc = utility_psychic_repair(&opts, &rep);
    check_cond(rc == 0, "deb repair rc=0");
    check_cond(rep.issues_fixed >= 3U, "deb fixed abs link + loader symlink + perms");

    /* Verify bin normalized to relative usr/bin */
    t_join2(p, sizeof(p), root, "bin");
    check_cond(t_readlink_eq(p, "usr/bin"), "deb bin normalized to relative usr/bin");

    /* CRITICAL CHECK: Debian Bookworm+ physical parent is usr/lib64 -> target MUST be ../lib/x86_64-linux-gnu/ld-linux-x86-64.so.2 */
    t_join2(p, sizeof(p), root, "usr/lib64/ld-linux-x86-64.so.2");
    check_cond(t_readlink_eq(p, "../lib/x86_64-linux-gnu/ld-linux-x86-64.so.2"),
               "deb Bookworm+ relative loader target is ../lib/x86_64-linux-gnu/ld-linux-x86-64.so.2");

    /* Verify loader chmod'd executable */
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2");
    check_cond(stat(p, &st_after) == 0 && (st_after.st_mode & 0111) != 0, "deb loader chmod 0755");

    /* Second scan must be 100% clean */
    rc = utility_psychic_scan(&opts, &rep);
    check_cond(rc == 0 && rep.issues_found == 0U, "deb post-fix rescan rc=0 clean");

    /* Config-free CLI startup check with nonexistent ARCH_UTILS_CONFIG_PATH */
    {
        char *argv_cli[5];
        setenv("ARCH_UTILS_CONFIG_PATH", "/nonexistent/arch-utils-missing-cfg", 1);
        argv_cli[0] = (char *)"doctor";
        argv_cli[1] = (char *)"--root";
        argv_cli[2] = root;
        argv_cli[3] = (char *)"--quiet";
        argv_cli[4] = NULL;
        rc = utility_psychic_cmd_doctor(UTILITY_PSYCHIC_DISTRO_AUTO, NULL, 0, 4, argv_cli);
        check_cond(rc == 0, "config-free CLI doctor runs cleanly without host config");
        unsetenv("ARCH_UTILS_CONFIG_PATH");
    }

    /* --- 3B: Arch Linux (NEVER self-loop real loader via lib64->usr/lib, NEVER mkdir usr/lib64) --- */
    t_join2(root, sizeof(root), base_tmp, "arch_root");
    t_join2(p, sizeof(p), root, "etc"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/bin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/lib"); t_mkdir_p(p);

    t_join2(p, sizeof(p), root, "etc/os-release");
    t_write_text(p, "ID=arch\nNAME=\"Arch Linux\"\n", 0644);

    t_join2(p, sizeof(p), root, "bin");       symlink("usr/bin", p);
    t_join2(p, sizeof(p), root, "sbin");      symlink("usr/bin", p);
    t_join2(p, sizeof(p), root, "lib");       symlink("usr/lib", p);
    t_join2(p, sizeof(p), root, "lib64");     symlink("usr/lib", p);
    t_join2(p, sizeof(p), root, "usr/sbin");  symlink("bin", p);
    t_join2(p, sizeof(p), root, "usr/lib64"); symlink("lib", p);

    t_join2(p, sizeof(p), root, "usr/lib/ld-linux-x86-64.so.2");
    check_cond(t_write_synth_elf(p, &loader_spec, 0755) == 0, "arch write loader");
    check_cond(lstat(p, &st_before) == 0 && S_ISREG(st_before.st_mode), "arch loader is S_ISREG before fix");

    utility_psychic_opts_init(&opts);
    opts.root_dir = root;
    opts.distro_id = UTILITY_PSYCHIC_DISTRO_AUTO;
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET | UTILITY_PSYCHIC_FLAG_CHECK_ELF;
    rc = utility_psychic_repair(&opts, &rep);
    check_cond(rc == 0 && rep.detected_distro == UTILITY_PSYCHIC_DISTRO_ARCH, "arch repair rc=0");

    /* CRITICAL CHECK: real loader MUST still be S_ISREG with identical (st_dev, st_ino) */
    t_join2(p, sizeof(p), root, "usr/lib/ld-linux-x86-64.so.2");
    check_cond(lstat(p, &st_after) == 0 && S_ISREG(st_after.st_mode) &&
               st_after.st_dev == st_before.st_dev && st_after.st_ino == st_before.st_ino,
               "arch real loader preserved (zero self-loop overwrite)");
    t_join2(p, sizeof(p), root, "usr/lib64");
    check_cond(t_readlink_eq(p, "lib"), "arch usr/lib64 remains symlink -> lib");

    /* --- 3C: Fedora / RPM (NEVER self-loop real loader via lib64->usr/lib64) --- */
    t_join2(root, sizeof(root), base_tmp, "rpm_root");
    t_join2(p, sizeof(p), root, "etc"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/bin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/sbin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/lib"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/lib64"); t_mkdir_p(p);

    t_join2(p, sizeof(p), root, "etc/os-release");
    t_write_text(p, "ID=fedora\nVERSION_ID=41\n", 0644);

    t_join2(p, sizeof(p), root, "bin");   symlink("usr/bin", p);
    t_join2(p, sizeof(p), root, "sbin");  symlink("usr/sbin", p);
    t_join2(p, sizeof(p), root, "lib");   symlink("usr/lib", p);
    t_join2(p, sizeof(p), root, "lib64"); symlink("usr/lib64", p);

    t_join2(p, sizeof(p), root, "usr/lib64/ld-linux-x86-64.so.2");
    check_cond(t_write_synth_elf(p, &loader_spec, 0755) == 0, "rpm write loader");
    check_cond(lstat(p, &st_before) == 0 && S_ISREG(st_before.st_mode), "rpm loader is S_ISREG before fix");

    utility_psychic_opts_init(&opts);
    opts.root_dir = root;
    opts.distro_id = UTILITY_PSYCHIC_DISTRO_AUTO;
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET | UTILITY_PSYCHIC_FLAG_CHECK_ELF;
    rc = utility_psychic_repair(&opts, &rep);
    check_cond(rc == 0 && rep.detected_distro == UTILITY_PSYCHIC_DISTRO_RPM, "rpm repair rc=0");

    t_join2(p, sizeof(p), root, "usr/lib64/ld-linux-x86-64.so.2");
    check_cond(lstat(p, &st_after) == 0 && S_ISREG(st_after.st_mode) &&
               st_after.st_dev == st_before.st_dev && st_after.st_ino == st_before.st_ino,
               "rpm real loader preserved (zero self-loop overwrite)");

    /* --- 3D: MUSL / Alpine (ld-musl-x86_64.so.1 -> libc.so, NO lib64 created) --- */
    t_join2(root, sizeof(root), base_tmp, "musl_root");
    t_join2(p, sizeof(p), root, "etc"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/bin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/sbin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/lib"); t_mkdir_p(p);

    t_join2(p, sizeof(p), root, "etc/os-release");
    t_write_text(p, "ID=alpine\n", 0644);

    t_join2(p, sizeof(p), root, "bin");  symlink("usr/bin", p);
    t_join2(p, sizeof(p), root, "sbin"); symlink("usr/sbin", p);
    t_join2(p, sizeof(p), root, "lib");  symlink("usr/lib", p);

    loader_spec.soname = "libc.so";
    t_join2(p, sizeof(p), root, "usr/lib/libc.so");
    check_cond(t_write_synth_elf(p, &loader_spec, 0755) == 0, "musl write libc.so");

    utility_psychic_opts_init(&opts);
    opts.root_dir = root;
    opts.distro_id = UTILITY_PSYCHIC_DISTRO_AUTO;
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET;
    rc = utility_psychic_repair(&opts, &rep);
    check_cond(rc == 0 && rep.detected_distro == UTILITY_PSYCHIC_DISTRO_MUSL, "musl repair rc=0");

    t_join2(p, sizeof(p), root, "usr/lib/ld-musl-x86_64.so.1");
    check_cond(t_readlink_eq(p, "libc.so"), "musl ld-musl-x86_64.so.1 -> libc.so");
    t_join2(p, sizeof(p), root, "lib64");
    check_cond(lstat(p, &st_after) != 0, "musl does NOT create lib64");

    /* --- 3E: Structural AUTO detection without etc/os-release --- */
    t_join2(root, sizeof(root), base_tmp, "struct_deb_root");
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/bin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/sbin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "bin"); symlink("usr/bin", p);
    t_join2(p, sizeof(p), root, "sbin"); symlink("usr/sbin", p);
    t_join2(p, sizeof(p), root, "lib"); symlink("usr/lib", p);
    utility_psychic_opts_init(&opts);
    opts.root_dir = root;
    opts.distro_id = UTILITY_PSYCHIC_DISTRO_AUTO;
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET;
    utility_psychic_scan(&opts, &rep);
    check_cond(rep.detected_distro == UTILITY_PSYCHIC_DISTRO_DEB, "structural AUTO detects DEB without os-release");
}

/* ============================================================================
 * Section 4: Pure-C89 ELF32/ELF64, DT_SONAME, $ORIGIN, GNU ld Script & pkgdeps
 * ========================================================================== */

static void test_elf_and_soname_engine(const char *base_tmp) {
    char root[1024];
    char p[1024];
    synth_elf_spec_t spec;
    utility_psychic_opts_t opts;
    utility_psychic_report_t rep;
    struct stat st_libc_before;
    struct stat st_libc_after;
    utility_tri_cfg_t cfg;
    utility_repo_paths_t paths;
    utility_pkgdep_input_t dep_entry;
    unsigned char bad_elf[64];
    int rc;

    t_join2(root, sizeof(root), base_tmp, "elf_root");
    t_join2(p, sizeof(p), root, "etc"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/bin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/sbin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/lib/custom"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/lib64"); t_mkdir_p(p);

    t_join2(p, sizeof(p), root, "etc/os-release");
    t_write_text(p, "ID=debian\n", 0644);
    t_join2(p, sizeof(p), root, "bin");   symlink("usr/bin", p);
    t_join2(p, sizeof(p), root, "sbin");  symlink("usr/sbin", p);
    t_join2(p, sizeof(p), root, "lib");   symlink("usr/lib", p);
    t_join2(p, sizeof(p), root, "lib64"); symlink("usr/lib64", p);

    /* Real 64-bit dynamic loader + valid symlink */
    memset(&spec, 0, sizeof(spec));
    spec.ei_class  = 2U;
    spec.e_type    = 3U;
    spec.e_machine = 62U;
    spec.soname    = "ld-linux-x86-64.so.2";
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2");
    check_cond(t_write_synth_elf(p, &spec, 0755) == 0, "elf root write loader");
    t_join2(p, sizeof(p), root, "usr/lib64/ld-linux-x86-64.so.2");
    symlink("../lib/x86_64-linux-gnu/ld-linux-x86-64.so.2", p);

    /* 1. Self-named DT_SONAME file: libc.so.6 (MUST stay S_ISREG, zero self-loop) */
    memset(&spec, 0, sizeof(spec));
    spec.ei_class  = 2U;
    spec.e_type    = 3U;
    spec.e_machine = 62U;
    spec.soname    = "libc.so.6";
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/libc.so.6");
    check_cond(t_write_synth_elf(p, &spec, 0755) == 0, "elf write self-named libc.so.6");
    check_cond(lstat(p, &st_libc_before) == 0 && S_ISREG(st_libc_before.st_mode), "libc.so.6 S_ISREG before");

    /* 2. ASCII GNU ld script libc.so (MUST be quietly skipped, 0 warnings) */
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/libc.so");
    t_write_text(p, "/* GNU ld script */\nGROUP ( /lib/x86_64-linux-gnu/libc.so.6 )\n", 0644);

    /* 3. Multi-version DT_SONAME: libfoo.so.1.2.0 AND libfoo.so.1.10.0 -> 1.10.0 MUST win! */
    memset(&spec, 0, sizeof(spec));
    spec.ei_class  = 2U;
    spec.e_type    = 3U;
    spec.e_machine = 62U;
    spec.soname    = "libfoo.so.1";
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/libfoo.so.1.2.0");
    check_cond(t_write_synth_elf(p, &spec, 0755) == 0, "elf write libfoo.so.1.2.0");
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/libfoo.so.1.10.0");
    check_cond(t_write_synth_elf(p, &spec, 0755) == 0, "elf write libfoo.so.1.10.0");

    /* 4. $ORIGIN private shared lib in usr/lib/custom/liblocal.so.1 */
    memset(&spec, 0, sizeof(spec));
    spec.ei_class  = 2U;
    spec.e_type    = 3U;
    spec.e_machine = 62U;
    spec.soname    = "liblocal.so.1";
    t_join2(p, sizeof(p), root, "usr/lib/custom/liblocal.so.1");
    check_cond(t_write_synth_elf(p, &spec, 0755) == 0, "elf write $ORIGIN liblocal.so.1");

    /* 5. Clean ELF64 executable using PT_INTERP, DT_RUNPATH=$ORIGIN, libfoo.so.1, liblocal.so.1, libc.so.6 */
    memset(&spec, 0, sizeof(spec));
    spec.ei_class   = 2U;
    spec.e_type     = 2U;
    spec.e_machine  = 62U;
    spec.interp     = "/lib64/ld-linux-x86-64.so.2";
    spec.needed[0]  = "libc.so.6";
    spec.needed[1]  = "libfoo.so.1";
    spec.needed[2]  = "liblocal.so.1";
    spec.needed_cnt = 3U;
    spec.runpath    = "${ORIGIN}/../lib/custom";
    t_join2(p, sizeof(p), root, "usr/bin/app_ok");
    check_cond(t_write_synth_elf(p, &spec, 0755) == 0, "elf write app_ok");

    /* Run --fix --check-elf: should create libfoo.so.1 -> libfoo.so.1.10.0 and leave 0 errors/warnings */
    utility_psychic_opts_init(&opts);
    opts.root_dir = root;
    opts.distro_id = UTILITY_PSYCHIC_DISTRO_DEB;
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET | UTILITY_PSYCHIC_FLAG_CHECK_ELF;
    rc = utility_psychic_repair(&opts, &rep);
    check_cond(rc == 0, "elf clean repair rc=0");
    check_cond(rep.soname_created >= 1U, "elf soname_created >= 1");
    check_cond(rep.needed_missing == 0U, "elf app_ok zero missing needed ($ORIGIN + soname worked)");
    check_cond(rep.warnings == 0U, "elf ASCII GNU ld script produced zero warnings");

    /* Verify deterministic version winner (1.10.0 > 1.2.0) */
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/libfoo.so.1");
    check_cond(t_readlink_eq(p, "libfoo.so.1.10.0"), "DT_SONAME winner is libfoo.so.1.10.0 (not 1.2.0)");

    /* Verify self-named libc.so.6 untouched S_ISREG */
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/libc.so.6");
    check_cond(lstat(p, &st_libc_after) == 0 && S_ISREG(st_libc_after.st_mode) &&
               st_libc_after.st_dev == st_libc_before.st_dev &&
               st_libc_after.st_ino == st_libc_before.st_ino,
               "self-named libc.so.6 remained S_ISREG (zero self-loop)");

    /* Now inject adversarial ELF cases:
     *   - 32-bit ELF32 lib32only.so.1 (MUST NOT satisfy 64-bit DT_NEEDED!)
     *   - Missing libghost.so.9 with synthetic pkgdeps.bin provider hint
     *   - Bad PT_INTERP binary
     *   - Malformed ELF header with out-of-bounds e_phoff
     */
    memset(&spec, 0, sizeof(spec));
    spec.ei_class  = 1U; /* ELF32 */
    spec.e_type    = 3U;
    spec.e_machine = 3U; /* EM_386 */
    spec.soname    = "lib32only.so.1";
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/lib32only.so.1");
    check_cond(t_write_synth_elf(p, &spec, 0755) == 0, "elf write 32-bit lib32only.so.1");

    memset(&spec, 0, sizeof(spec));
    spec.ei_class   = 2U;
    spec.e_type     = 2U;
    spec.e_machine  = 62U;
    spec.interp     = "/lib64/ld-linux-x86-64.so.2";
    spec.needed[0]  = "lib32only.so.1";
    spec.needed[1]  = "libghost.so.9";
    spec.needed_cnt = 2U;
    t_join2(p, sizeof(p), root, "usr/bin/app_mismatch");
    check_cond(t_write_synth_elf(p, &spec, 0755) == 0, "elf write app_mismatch");

    memset(&spec, 0, sizeof(spec));
    spec.ei_class  = 2U;
    spec.e_type    = 2U;
    spec.e_machine = 62U;
    spec.interp    = "/lib64/ld-missing-999.so.2";
    t_join2(p, sizeof(p), root, "usr/bin/app_bad_interp");
    check_cond(t_write_synth_elf(p, &spec, 0755) == 0, "elf write app_bad_interp");

    memset(bad_elf, 0, sizeof(bad_elf));
    bad_elf[0] = 0x7FU; bad_elf[1] = 'E'; bad_elf[2] = 'L'; bad_elf[3] = 'F';
    bad_elf[4] = 2U; bad_elf[5] = 1U; bad_elf[6] = 1U;
    wr_le16(bad_elf + 16, 2U);
    wr_le16(bad_elf + 18, 62U);
    wr_le64(bad_elf + 32, 0x7FFFFFFFUL); /* wildly out of bounds e_phoff */
    wr_le16(bad_elf + 54, 56U);
    wr_le16(bad_elf + 56, 4U);
    t_join2(p, sizeof(p), root, "usr/bin/corrupt_elf");
    t_write_bytes(p, bad_elf, sizeof(bad_elf), 0755);

    /* Write synthetic pkgdeps.bin with libghost.so.9 -> libghost9 provider */
    utility_tri_cfg_init(&cfg);
    if (utility_tri_cfg_set_cli_root(&cfg, root) == UTILITY_SUCCESS &&
        utility_tri_cfg_resolve_paths(&cfg, UTILITY_DISTRO_DEBIAN, &paths) == UTILITY_SUCCESS) {
        t_mkdir_p(paths.base_dir);
        memset(&dep_entry, 0, sizeof(dep_entry));
        dep_entry.name            = "libghost9";
        dep_entry.deps_packed     = "";
        dep_entry.provides_packed = "libghost.so.9";
        dep_entry.flags           = 0U;
        check_cond(utility_pkgdeps_write_atomic(paths.pkgdeps_bin, (uint32_t)UTILITY_DISTRO_DEBIAN,
                                                1U, &dep_entry, 1U) == UTILITY_SUCCESS,
                   "write synthetic pkgdeps.bin for Provides hint");
    }

    utility_psychic_opts_init(&opts);
    opts.root_dir = root;
    opts.distro_id = UTILITY_PSYCHIC_DISTRO_DEB;
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET | UTILITY_PSYCHIC_FLAG_CHECK_ELF;
    rc = utility_psychic_scan(&opts, &rep);
    check_cond(rc == 1, "elf adversarial scan rc=1");
    check_cond(rep.elf_bad_interp >= 1U, "elf caught bad PT_INTERP");
    check_cond(rep.needed_missing >= 2U, "elf rejected 32-bit lib32only.so.1 AND flagged missing libghost.so.9");
    check_cond(rep.warnings >= 1U, "elf safely caught malformed e_phoff without crash");
}

/* ============================================================================
 * Section 5: Split-Brain --merge-split (Dry-Scan Abort & Recursive EISDIR-Free Merge)
 * ========================================================================== */

static void test_merge_split_safety(const char *base_tmp) {
    char root[1024];
    char p[1024];
    utility_psychic_opts_t opts;
    utility_psychic_report_t rep;
    struct stat st;
    int rc;

    t_join2(root, sizeof(root), base_tmp, "split_root");
    t_join2(p, sizeof(p), root, "etc"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/bin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/sbin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu"); t_mkdir_p(p);
    /* Split-brain legacy real directory lib/ with overlapping subdir x86_64-linux-gnu/ */
    t_join2(p, sizeof(p), root, "lib/x86_64-linux-gnu"); t_mkdir_p(p);

    t_join2(p, sizeof(p), root, "etc/os-release");
    t_write_text(p, "ID=debian\n", 0644);
    t_join2(p, sizeof(p), root, "bin");  symlink("usr/bin", p);
    t_join2(p, sizeof(p), root, "sbin"); symlink("usr/sbin", p);

    /* Overlapping files: dup.txt collides; only_old.txt & only_usr.txt do not */
    t_join2(p, sizeof(p), root, "lib/x86_64-linux-gnu/dup.txt");      t_write_text(p, "old\n", 0644);
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/dup.txt");  t_write_text(p, "new\n", 0644);
    t_join2(p, sizeof(p), root, "lib/x86_64-linux-gnu/only_old.txt"); t_write_text(p, "from_lib\n", 0644);
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/only_usr.txt"); t_write_text(p, "from_usr\n", 0644);

    /* 1. Read-only scan flags split-brain dir */
    utility_psychic_opts_init(&opts);
    opts.root_dir = root;
    opts.distro_id = UTILITY_PSYCHIC_DISTRO_DEB;
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET;
    rc = utility_psychic_scan(&opts, &rep);
    check_cond(rc == 1 && rep.split_brain_dirs >= 1U, "split-brain ro scan rc=1 split_brain_dirs>=1");

    /* 2. --fix WITHOUT --merge-split refuses rc=2 and leaves lib/ untouched */
    rc = utility_psychic_repair(&opts, &rep);
    check_cond(rc == 2, "split-brain --fix without --merge-split refuses rc=2");
    t_join2(p, sizeof(p), root, "lib/x86_64-linux-gnu/only_old.txt");
    check_cond(lstat(p, &st) == 0, "split-brain untouched without --merge-split");

    /* 3. --fix --merge-split WITH collision aborts rc=2 with ZERO partial mutation */
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET | UTILITY_PSYCHIC_FLAG_MERGE_SPLIT;
    rc = utility_psychic_repair(&opts, &rep);
    check_cond(rc == 2, "split-brain --merge-split aborts rc=2 on collision");
    t_join2(p, sizeof(p), root, "lib/x86_64-linux-gnu/only_old.txt");
    check_cond(lstat(p, &st) == 0, "split-brain zero partial mutation (only_old.txt still in lib/)");
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/only_old.txt");
    check_cond(lstat(p, &st) != 0, "split-brain zero partial move into usr/lib/");

    /* 4. Remove colliding dup.txt from lib/, run --fix --merge-split -> clean recursive merge + rmdir + symlink */
    t_join2(p, sizeof(p), root, "lib/x86_64-linux-gnu/dup.txt");
    unlink(p);
    rc = utility_psychic_repair(&opts, &rep);
    check_cond(rc == 0, "split-brain --merge-split clean merge rc=0");

    t_join2(p, sizeof(p), root, "lib");
    check_cond(t_readlink_eq(p, "usr/lib"), "split-brain lib replaced by symlink -> usr/lib (no EISDIR)");
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/only_old.txt");
    check_cond(lstat(p, &st) == 0 && S_ISREG(st.st_mode), "split-brain only_old.txt preserved in usr/lib/");
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/only_usr.txt");
    check_cond(lstat(p, &st) == 0 && S_ISREG(st.st_mode), "split-brain only_usr.txt preserved in usr/lib/");
}

/* ============================================================================
 * Section 6: --check-db AUIP Manifest Audit & utility_tri_pkg_reconcile_fhs_ld
 * ========================================================================== */

static void test_check_db_and_delegation(const char *base_tmp) {
    char root[1024];
    char p[1024];
    char manifest_path[1024];
    utility_tri_cfg_t cfg;
    utility_repo_paths_t paths;
    utility_installed_record_t irec;
    utility_psychic_opts_t opts;
    utility_psychic_report_t rep;
    synth_elf_spec_t loader_spec;
    int rc;

    t_join2(root, sizeof(root), base_tmp, "db_root");
    t_join2(p, sizeof(p), root, "etc"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/bin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/sbin"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/lib64"); t_mkdir_p(p);
    t_join2(p, sizeof(p), root, "usr/share/demo"); t_mkdir_p(p);

    t_join2(p, sizeof(p), root, "etc/os-release");
    t_write_text(p, "ID=debian\n", 0644);
    t_join2(p, sizeof(p), root, "bin");   symlink("usr/bin", p);
    t_join2(p, sizeof(p), root, "sbin");  symlink("usr/sbin", p);
    t_join2(p, sizeof(p), root, "lib");   symlink("usr/lib", p);
    t_join2(p, sizeof(p), root, "lib64"); symlink("usr/lib64", p);

    /* Real loader (without usr/lib64 symlink yet -> test delegation repair first!) */
    memset(&loader_spec, 0, sizeof(loader_spec));
    loader_spec.ei_class  = 2U;
    loader_spec.e_type    = 3U;
    loader_spec.e_machine = 62U;
    loader_spec.soname    = "ld-linux-x86-64.so.2";
    t_join2(p, sizeof(p), root, "usr/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2");
    t_write_synth_elf(p, &loader_spec, 0755);

    /* Verify utility_tri_pkg_reconcile_fhs_ld delegates safely to utility_psychic_repair */
    check_cond(utility_tri_pkg_reconcile_fhs_ld(root, "amd64") == UTILITY_SUCCESS,
               "tri_pkg_reconcile_fhs_ld repairs alt deb root");
    t_join2(p, sizeof(p), root, "usr/lib64/ld-linux-x86-64.so.2");
    check_cond(t_readlink_eq(p, "../lib/x86_64-linux-gnu/ld-linux-x86-64.so.2"),
               "tri_pkg_reconcile_fhs_ld created exact physical-parent relative loader symlink");

    /* Create installed files matching manifest */
    t_join2(p, sizeof(p), root, "usr/bin/demo");
    t_write_text(p, "#!/bin/sh\nexit 0\n", 0755);
    t_join2(p, sizeof(p), root, "usr/share/demo/data.txt");
    t_write_text(p, "payload\n", 0644);
    t_join2(p, sizeof(p), root, "usr/bin/demo-link");
    symlink("demo", p);

    /* Register in installed_pkg.bin */
    utility_tri_cfg_init(&cfg);
    check_cond(utility_tri_cfg_set_cli_root(&cfg, root) == UTILITY_SUCCESS, "db cfg set_cli_root");
    check_cond(utility_tri_cfg_resolve_paths(&cfg, UTILITY_DISTRO_DEBIAN, &paths) == UTILITY_SUCCESS,
               "db cfg resolve_paths");
    t_mkdir_p(paths.base_dir);
    t_join2(manifest_path, sizeof(manifest_path), paths.base_dir, "demo.files.list");
    t_write_text(manifest_path,
                 "D usr/share/demo\n"
                 "F usr/bin/demo\n"
                 "F usr/share/demo/data.txt\n"
                 "L usr/bin/demo-link\n",
                 0644);

    memset(&irec, 0, sizeof(irec));
    t_copy(irec.name, sizeof(irec.name), "demo");
    t_copy(irec.version, sizeof(irec.version), "1.0-1");
    t_copy(irec.arch, sizeof(irec.arch), "amd64");
    t_copy(irec.manifest, sizeof(irec.manifest), manifest_path);
    irec.file_count = 4U;
    check_cond(utility_tri_pkg_record_installed(&paths, &irec) == UTILITY_SUCCESS,
               "db record_installed demo");

    /* Clean --check-db scan must pass with 0 drift */
    utility_psychic_opts_init(&opts);
    opts.root_dir = root;
    opts.distro_id = UTILITY_PSYCHIC_DISTRO_DEB;
    opts.flags = UTILITY_PSYCHIC_FLAG_QUIET | UTILITY_PSYCHIC_FLAG_CHECK_DB;
    rc = utility_psychic_scan(&opts, &rep);
    check_cond(rc == 0 && rep.db_drift_count == 0U, "check-db clean scan rc=0 drift=0");

    /* Introduce 3 distinct drift faults: missing file, lost exec bit, dangling symlink */
    t_join2(p, sizeof(p), root, "usr/share/demo/data.txt");
    unlink(p);
    t_join2(p, sizeof(p), root, "usr/bin/demo");
    chmod(p, 0644);
    t_join2(p, sizeof(p), root, "usr/bin/demo-link");
    unlink(p);
    symlink("no-such-binary", p);

    rc = utility_psychic_scan(&opts, &rep);
    check_cond(rc == 1 && rep.db_drift_count >= 3U, "check-db caught missing file + perm drift + dangling symlink");
}

int main(void) {
    char base_tmp[512];

    t_copy(base_tmp, sizeof(base_tmp), "/tmp/psychic_test_");
    t_append_ulong(base_tmp, sizeof(base_tmp), (unsigned long)getpid());
    t_rm_rf(base_tmp);
    if (t_mkdir_p(base_tmp) != 0) {
        fprintf(stderr, "FATAL: cannot create temp dir %s\n", base_tmp);
        return 2;
    }

    test_abi_and_legacy();
    test_security_and_live_root();
    test_tri_distro_matrix(base_tmp);
    test_elf_and_soname_engine(base_tmp);
    test_merge_split_safety(base_tmp);
    test_check_db_and_delegation(base_tmp);

    t_rm_rf(base_tmp);

    printf("test_utility_psychic: %lu passed, %lu failed\n", g_pass, g_fail);
    return (g_fail == 0UL) ? 0 : 1;
}
