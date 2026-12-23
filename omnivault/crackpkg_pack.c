/******************************************************************************
 * Filename:    crackpkg_pack.c
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Native upstream-pacman-compatible .pkg.tar.{zst,gz,tar} packer
 *              built 100% on Layer 0 clean-room codecs (utility_zstd,
 *              utility_deflate, utility_digestion, utility_tri_pkg_check_elf_arch).
 *              Zero bsdtar, zero libzstd, zero fakeroot.
 *
 *              Upstream pacman Compatibility Guardrails:
 *              1. Dot-metadata entries (.PKGINFO, .BUILDINFO, .MTREE, optional
 *                 .INSTALL) are ALWAYS written FIRST at the front of the USTAR
 *                 stream before any payload files.
 *              2. .MTREE is generated as authentic mtree v2 and GZIP-compressed
 *                 via Layer 0 utility_deflate before being packed into the TAR.
 *              3. Every regular payload file >= 20 bytes is audited via Layer 0
 *                 ELF ArchGate (including blocking native ELFs in arch=any).
 * LICENSE:     GPL v3
 ******************************************************************************/

#include "crackpkg.h"
#include "utility_digestion.h"
#include "utility_deflate.h"
#include "utility_zstd.h"
#include "utility_tri_pkg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>

typedef struct {
    char     rel_path[512];   /* Relative to pkgdir, no leading ./ */
    char     full_path[1024];
    char     link_target[256];
    char     sha256[65];
    mode_t   mode;
    uint64_t size;
    uint64_t mtime;
    int      kind;            /* 0=file, 1=dir, 2=symlink */
} cp_entry_t;

typedef struct {
    cp_entry_t *items;
    size_t      count;
    size_t      cap;
    uint64_t    total_bytes;
} cp_entry_list_t;

typedef struct {
    unsigned char *data;
    size_t         len;
    size_t         cap;
} cp_buf_t;

static int cp_buf_reserve(cp_buf_t *b, size_t need) {
    size_t ncap;
    unsigned char *nb;
    if (b->len + need <= b->cap) return 0;
    ncap = b->cap ? b->cap * 2U : 4096U;
    while (ncap < b->len + need) ncap *= 2U;
    nb = (unsigned char *)realloc(b->data, ncap);
    if (!nb) return -1;
    b->data = nb;
    b->cap  = ncap;
    return 0;
}

static int cp_buf_append(cp_buf_t *b, const void *src, size_t n) {
    if (n == 0) return 0;
    if (cp_buf_reserve(b, n) != 0) return -1;
    memcpy(b->data + b->len, src, n);
    b->len += n;
    return 0;
}

static int cp_buf_append_str(cp_buf_t *b, const char *s) {
    return cp_buf_append(b, s, strlen(s));
}

static int cp_buf_append_zeros(cp_buf_t *b, size_t n) {
    if (n == 0) return 0;
    if (cp_buf_reserve(b, n) != 0) return -1;
    memset(b->data + b->len, 0, n);
    b->len += n;
    return 0;
}

static void cp_buf_free(cp_buf_t *b) {
    free(b->data);
    b->data = NULL;
    b->len  = 0;
    b->cap  = 0;
}

/* Map Arch CARCH string -> Layer 0 ArchGate deb-arch token */
static const char *cp_arch_to_gate_token(const char *arch) {
    if (!arch || arch[0] == '\0') return "amd64";
    if (strcmp(arch, "x86_64") == 0 || strcmp(arch, "amd64") == 0) return "amd64";
    if (strcmp(arch, "aarch64") == 0 || strcmp(arch, "arm64") == 0) return "arm64";
    if (strcmp(arch, "i686") == 0 || strcmp(arch, "i386") == 0) return "i386";
    if (strcmp(arch, "armv7h") == 0 || strcmp(arch, "armhf") == 0) return "armhf";
    if (strcmp(arch, "riscv64") == 0) return "riscv64";
    if (strcmp(arch, "any") == 0 || strcmp(arch, "all") == 0) return "all";
    return arch;
}

/* Map canonical arch token -> upstream Arch package arch string */
static const char *cp_gate_to_arch_name(const char *arch) {
    if (!arch || arch[0] == '\0') return "x86_64";
    if (strcmp(arch, "amd64") == 0) return "x86_64";
    if (strcmp(arch, "arm64") == 0) return "aarch64";
    if (strcmp(arch, "all") == 0)   return "any";
    return arch;
}

static int cp_is_dot_metadata(const char *rel) {
    return (strcmp(rel, ".PKGINFO") == 0 ||
            strcmp(rel, ".BUILDINFO") == 0 ||
            strcmp(rel, ".MTREE") == 0 ||
            strcmp(rel, ".INSTALL") == 0 ||
            strcmp(rel, ".CHANGELOG") == 0);
}

static int cp_list_push(cp_entry_list_t *list, const cp_entry_t *e) {
    if (list->count >= list->cap) {
        size_t ncap = list->cap ? list->cap * 2U : 64U;
        cp_entry_t *ni = (cp_entry_t *)realloc(list->items, ncap * sizeof(cp_entry_t));
        if (!ni) return -1;
        list->items = ni;
        list->cap   = ncap;
    }
    list->items[list->count++] = *e;
    return 0;
}

static int cp_walk_dir(
    const char *root_dir,
    const char *rel_prefix,
    const char *gate_arch,
    cp_entry_list_t *list
) {
    char cur_dir[1024];
    DIR *dp;
    struct dirent *ent;

    if (rel_prefix && rel_prefix[0] != '\0') {
        if (snprintf(cur_dir, sizeof(cur_dir), "%s/%s", root_dir, rel_prefix) >= (int)sizeof(cur_dir)) {
            return -1;
        }
    } else {
        strncpy(cur_dir, root_dir, sizeof(cur_dir) - 1U);
        cur_dir[sizeof(cur_dir) - 1U] = '\0';
    }

    dp = opendir(cur_dir);
    if (!dp) return -1;

    while ((ent = readdir(dp)) != NULL) {
        cp_entry_t item;
        struct stat st;

        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }

        memset(&item, 0, sizeof(item));
        if (rel_prefix && rel_prefix[0] != '\0') {
            if (snprintf(item.rel_path, sizeof(item.rel_path), "%s/%s", rel_prefix, ent->d_name) >= (int)sizeof(item.rel_path)) {
                closedir(dp);
                return -1;
            }
        } else {
            strncpy(item.rel_path, ent->d_name, sizeof(item.rel_path) - 1U);
        }

        if (cp_is_dot_metadata(item.rel_path)) {
            continue;
        }

        if (snprintf(item.full_path, sizeof(item.full_path), "%s/%s", root_dir, item.rel_path) >= (int)sizeof(item.full_path)) {
            closedir(dp);
            return -1;
        }

        if (lstat(item.full_path, &st) != 0) {
            closedir(dp);
            return -1;
        }

        item.mode  = st.st_mode & 07777;
        item.mtime = (uint64_t)st.st_mtime;

        if (S_ISDIR(st.st_mode)) {
            item.kind = 1;
            item.size = 0;
            if (cp_list_push(list, &item) != 0) {
                closedir(dp);
                return -1;
            }
            if (cp_walk_dir(root_dir, item.rel_path, gate_arch, list) != 0) {
                closedir(dp);
                return -1;
            }
        } else if (S_ISLNK(st.st_mode)) {
            ssize_t llen = readlink(item.full_path, item.link_target, sizeof(item.link_target) - 1U);
            if (llen < 0) {
                closedir(dp);
                return -1;
            }
            item.link_target[llen] = '\0';
            item.kind = 2;
            item.size = 0;
            if (cp_list_push(list, &item) != 0) {
                closedir(dp);
                return -1;
            }
        } else if (S_ISREG(st.st_mode)) {
            unsigned char hdr[64];
            int fd;
            ssize_t rlen;

            item.kind = 0;
            item.size = (uint64_t)st.st_size;
            list->total_bytes += item.size;

            /* ArchGate ELF verification at build time (catches wrong-arch & arch=any ELF smuggling!) */
            fd = open(item.full_path, O_RDONLY);
            if (fd < 0) {
                closedir(dp);
                return -1;
            }
            rlen = read(fd, hdr, sizeof(hdr));
            close(fd);
            if (rlen >= 20 && hdr[0] == 0x7FU && hdr[1] == 'E' && hdr[2] == 'L' && hdr[3] == 'F') {
                if (strcmp(gate_arch, "all") == 0) {
                    fprintf(stderr, "[crackpkg][ArchGate] REJECTED: arch=any package contains native ELF '%s'\n",
                            item.rel_path);
                    closedir(dp);
                    return -1;
                }
                if (utility_tri_pkg_check_elf_arch(hdr, (size_t)rlen, gate_arch) != UTILITY_SUCCESS) {
                    fprintf(stderr, "[crackpkg][ArchGate] REJECTED: ELF '%s' does not match target arch '%s'\n",
                            item.rel_path, gate_arch);
                    closedir(dp);
                    return -1;
                }
            }

            if (utility_digest_file_sha256(item.full_path, item.sha256) != UTILITY_MATTER_OK) {
                closedir(dp);
                return -1;
            }
            if (cp_list_push(list, &item) != 0) {
                closedir(dp);
                return -1;
            }
        }
    }

    closedir(dp);
    return 0;
}

static int cp_entry_cmp(const void *a, const void *b) {
    const cp_entry_t *ea = (const cp_entry_t *)a;
    const cp_entry_t *eb = (const cp_entry_t *)b;
    return strcmp(ea->rel_path, eb->rel_path);
}

static void cp_sha256_mem_hex(const unsigned char *data, size_t len, char out_hex[65]) {
    utility_sha256_ctx_t ctx;
    unsigned char digest[32];
    utility_sha256_init(&ctx);
    if (len > 0) utility_sha256_update(&ctx, data, len);
    utility_sha256_final(&ctx, digest);
    utility_digest_to_hex(digest, 32U, out_hex);
}

/* Gzip-compress a memory buffer using Layer 0 clean-room utility_deflate */
static int cp_gzip_mem(const unsigned char *src, size_t src_len, cp_buf_t *dst) {
    utility_deflate_t *def = (utility_deflate_t *)malloc(sizeof(utility_deflate_t));
    size_t in_off = 0;
    unsigned char out_chunk[8192];

    if (!def) return -1;
    utility_deflate_init(def, UTILITY_DEFLATE_MODE_GZIP);

    for (;;) {
        size_t consumed = 0;
        size_t produced = 0;
        int finish = (in_off >= src_len) ? 1 : 0;
        utility_deflate_status_t st = utility_deflate_step(
            def,
            src + in_off,
            src_len - in_off,
            &consumed,
            out_chunk,
            sizeof(out_chunk),
            &produced,
            finish
        );
        in_off += consumed;
        if (produced > 0) {
            if (cp_buf_append(dst, out_chunk, produced) != 0) {
                free(def);
                return -1;
            }
        }
        if (st == UTILITY_DEFLATE_STREAM_END) {
            break;
        }
        if (st < 0) {
            free(def);
            return -1;
        }
        if (consumed == 0 && produced == 0 && finish) {
            break;
        }
    }

    free(def);
    return 0;
}

/* Append one POSIX USTAR header + data + 512-byte padding (uid=0, gid=0, root/root) */
static int cp_tar_append_entry(
    cp_buf_t *tar,
    const char *name,
    char typeflag,
    mode_t mode,
    uint64_t size,
    uint64_t mtime,
    const char *linkname,
    const unsigned char *body
) {
    unsigned char hdr[512];
    unsigned int sum = 0;
    size_t i;
    size_t nlen = strlen(name);
    char prefix[156];
    char base[101];

    memset(hdr, 0, sizeof(hdr));
    prefix[0] = '\0';
    base[0]   = '\0';

    if (nlen <= 100U) {
        memcpy(hdr, name, nlen);
    } else {
        /* Split into USTAR prefix (<=155) + name (<=100) at '/' */
        const char *split = NULL;
        const char *p;
        for (p = name; *p != '\0'; p++) {
            if (*p == '/' && (size_t)(p - name) <= 155U && strlen(p + 1) <= 100U) {
                split = p;
            }
        }
        if (!split) {
            fprintf(stderr, "[crackpkg] Path exceeds USTAR limit: %s\n", name);
            return -1;
        }
        memcpy(prefix, name, (size_t)(split - name));
        prefix[split - name] = '\0';
        strncpy(base, split + 1, 100U);
        base[100] = '\0';
        memcpy(hdr, base, strlen(base));
        memcpy(hdr + 345, prefix, strlen(prefix));
    }

    snprintf((char *)hdr + 100, 8, "%07o", (unsigned)(mode & 07777));
    snprintf((char *)hdr + 108, 8, "%07o", 0U); /* uid=0 (root-capable, zero fakeroot) */
    snprintf((char *)hdr + 116, 8, "%07o", 0U); /* gid=0 */
    snprintf((char *)hdr + 124, 12, "%011lo", (unsigned long)size);
    snprintf((char *)hdr + 136, 12, "%011lo", (unsigned long)mtime);
    memset(hdr + 148, ' ', 8);
    hdr[156] = (unsigned char)typeflag;
    if (linkname && linkname[0] != '\0') {
        size_t llen = strlen(linkname);
        if (llen > 100U) llen = 100U;
        memcpy(hdr + 157, linkname, llen);
    }
    memcpy(hdr + 257, "ustar", 6);
    hdr[263] = '0';
    hdr[264] = '0';
    memcpy(hdr + 265, "root", 5);
    memcpy(hdr + 297, "root", 5);

    for (i = 0; i < 512U; i++) {
        sum += hdr[i];
    }
    snprintf((char *)hdr + 148, 7, "%06o", sum);
    hdr[154] = '\0';
    hdr[155] = ' ';

    if (cp_buf_append(tar, hdr, 512U) != 0) return -1;
    if (size > 0 && body) {
        size_t pad = (512U - (size % 512U)) % 512U;
        if (cp_buf_append(tar, body, (size_t)size) != 0) return -1;
        if (pad > 0 && cp_buf_append_zeros(tar, pad) != 0) return -1;
    }
    return 0;
}

static int cp_tar_append_file_from_disk(cp_buf_t *tar, const cp_entry_t *e) {
    unsigned char *buf = NULL;
    int fd;
    size_t got = 0;

    if (e->size > 0) {
        buf = (unsigned char *)malloc((size_t)e->size);
        if (!buf) return -1;
        fd = open(e->full_path, O_RDONLY);
        if (fd < 0) {
            free(buf);
            return -1;
        }
        while (got < (size_t)e->size) {
            ssize_t r = read(fd, buf + got, (size_t)e->size - got);
            if (r <= 0) {
                close(fd);
                free(buf);
                return -1;
            }
            got += (size_t)r;
        }
        close(fd);
    }

    if (cp_tar_append_entry(tar, e->rel_path, '0', e->mode, e->size, e->mtime, NULL, buf) != 0) {
        free(buf);
        return -1;
    }
    free(buf);
    return 0;
}

/* Compress tar_buf into output file using Layer 0 ZSTD, GZIP, or raw TAR */
static int cp_write_compressed_archive(
    const unsigned char *tar_data,
    size_t tar_len,
    const char *format,
    const char *out_path
) {
    FILE *fp = fopen(out_path, "wb");
    if (!fp) return -1;

    if (strcmp(format, "tar") == 0) {
        if (tar_len > 0 && fwrite(tar_data, 1U, tar_len, fp) != tar_len) {
            fclose(fp);
            return -1;
        }
    } else if (strcmp(format, "gz") == 0) {
        cp_buf_t gz;
        memset(&gz, 0, sizeof(gz));
        if (cp_gzip_mem(tar_data, tar_len, &gz) != 0) {
            cp_buf_free(&gz);
            fclose(fp);
            return -1;
        }
        if (gz.len > 0 && fwrite(gz.data, 1U, gz.len, fp) != gz.len) {
            cp_buf_free(&gz);
            fclose(fp);
            return -1;
        }
        cp_buf_free(&gz);
    } else {
        /* Default: Layer 0 clean-room RFC 8878 ZSTD (.pkg.tar.zst) */
        utility_zstd_enc_t *enc = (utility_zstd_enc_t *)malloc(sizeof(utility_zstd_enc_t));
        size_t in_off = 0;
        unsigned char out_chunk[65536];

        if (!enc) {
            fclose(fp);
            return -1;
        }
        utility_zstd_enc_init(enc);

        for (;;) {
            size_t consumed = 0;
            size_t produced = 0;
            int finish = (in_off >= tar_len) ? 1 : 0;
            utility_zstd_status_t st = utility_zstd_enc_step(
                enc,
                tar_data + in_off,
                tar_len - in_off,
                &consumed,
                out_chunk,
                sizeof(out_chunk),
                &produced,
                finish
            );
            in_off += consumed;
            if (produced > 0) {
                if (fwrite(out_chunk, 1U, produced, fp) != produced) {
                    free(enc);
                    fclose(fp);
                    return -1;
                }
            }
            if (st == UTILITY_ZSTD_STREAM_END) {
                break;
            }
            if (st < 0) {
                free(enc);
                fclose(fp);
                return -1;
            }
            if (consumed == 0 && produced == 0 && finish) {
                break;
            }
        }
        free(enc);
    }

    if (fclose(fp) != 0) return -1;
    return 0;
}

int crackpkg_pack_dir(
    const crackpkg_recipe_t *r,
    const char *pkgdir,
    const char *install_script_path,
    const char *out_dir,
    const char *format,
    const char *target_arch_override,
    int verbose,
    char *out_pkg_path,
    size_t out_pkg_path_sz
) {
    cp_entry_list_t entries;
    cp_buf_t pkginfo_buf, buildinfo_buf, mtree_raw, mtree_gz, install_buf, tar_buf;
    char full_ver[128];
    const char *raw_arch;
    const char *pkg_arch;
    const char *gate_arch;
    const char *eff_fmt;
    const char *ext;
    char pkginfo_sha[65], buildinfo_sha[65], install_sha[65];
    char line[1024];
    char final_path[1024];
    uint64_t now_ts = (uint64_t)time(NULL);
    size_t i;
    int has_install_buf = 0;

    if (!r || !pkgdir || !out_dir) return -1;

    memset(&entries, 0, sizeof(entries));
    memset(&pkginfo_buf, 0, sizeof(pkginfo_buf));
    memset(&buildinfo_buf, 0, sizeof(buildinfo_buf));
    memset(&mtree_raw, 0, sizeof(mtree_raw));
    memset(&mtree_gz, 0, sizeof(mtree_gz));
    memset(&install_buf, 0, sizeof(install_buf));
    memset(&tar_buf, 0, sizeof(tar_buf));

    raw_arch = (target_arch_override && target_arch_override[0] != '\0')
             ? target_arch_override
             : (r->arch_count > 0 ? r->arch[0] : "x86_64");
    pkg_arch  = cp_gate_to_arch_name(raw_arch);
    gate_arch = cp_arch_to_gate_token(pkg_arch);

    if (r->epoch[0] != '\0' && strcmp(r->epoch, "0") != 0) {
        snprintf(full_ver, sizeof(full_ver), "%s:%s-%s", r->epoch, r->pkgver, r->pkgrel);
    } else {
        snprintf(full_ver, sizeof(full_ver), "%s-%s", r->pkgver, r->pkgrel);
    }

    if (cp_walk_dir(pkgdir, "", gate_arch, &entries) != 0) {
        free(entries.items);
        return -1;
    }

    if (entries.count > 1U) {
        qsort(entries.items, entries.count, sizeof(cp_entry_t), cp_entry_cmp);
    }

    /* Optional .INSTALL script */
    if (install_script_path && install_script_path[0] != '\0' && access(install_script_path, R_OK) == 0) {
        FILE *ifp = fopen(install_script_path, "rb");
        if (ifp) {
            unsigned char tmp[4096];
            size_t n;
            while ((n = fread(tmp, 1U, sizeof(tmp), ifp)) > 0) {
                if (cp_buf_append(&install_buf, tmp, n) != 0) {
                    fclose(ifp);
                    goto fail;
                }
            }
            fclose(ifp);
            cp_sha256_mem_hex(install_buf.data, install_buf.len, install_sha);
            has_install_buf = 1;
        }
    }

    /* 1. Build .PKGINFO */
    snprintf(line, sizeof(line), "# Generated by crackpkg (Layer 0 arch-utils)\n");
    if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    snprintf(line, sizeof(line), "pkgname = %s\n", r->pkgname);
    if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    snprintf(line, sizeof(line), "pkgbase = %s\n", r->pkgname);
    if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    snprintf(line, sizeof(line), "pkgver = %s\n", full_ver);
    if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    if (r->pkgdesc[0] != '\0') {
        snprintf(line, sizeof(line), "pkgdesc = %s\n", r->pkgdesc);
        if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    }
    if (r->url[0] != '\0') {
        snprintf(line, sizeof(line), "url = %s\n", r->url);
        if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    }
    snprintf(line, sizeof(line), "builddate = %lu\n", (unsigned long)now_ts);
    if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    snprintf(line, sizeof(line), "packager = crackpkg <root@localhost>\n");
    if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    snprintf(line, sizeof(line), "size = %lu\n", (unsigned long)entries.total_bytes);
    if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    snprintf(line, sizeof(line), "arch = %s\n", pkg_arch);
    if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    for (i = 0; i < r->license_count; i++) {
        snprintf(line, sizeof(line), "license = %s\n", r->license[i]);
        if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    }
    for (i = 0; i < r->depends_count; i++) {
        snprintf(line, sizeof(line), "depend = %s\n", r->depends[i]);
        if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    }
    for (i = 0; i < r->backup_count; i++) {
        snprintf(line, sizeof(line), "backup = %s\n", r->backup[i]);
        if (cp_buf_append_str(&pkginfo_buf, line) != 0) goto fail;
    }
    cp_sha256_mem_hex(pkginfo_buf.data, pkginfo_buf.len, pkginfo_sha);

    /* 2. Build .BUILDINFO (format = 2) */
    snprintf(line, sizeof(line),
             "format = 2\n"
             "pkgname = %s\n"
             "pkgbase = %s\n"
             "pkgver = %s\n"
             "pkgarch = %s\n"
             "builddate = %lu\n"
             "builddir = %s\n"
             "buildtool = crackpkg\n",
             r->pkgname, r->pkgname, full_ver, pkg_arch, (unsigned long)now_ts, pkgdir);
    if (cp_buf_append_str(&buildinfo_buf, line) != 0) goto fail;
    cp_sha256_mem_hex(buildinfo_buf.data, buildinfo_buf.len, buildinfo_sha);

    /* 3. Build mtree v2 text and GZIP-compress it via Layer 0 utility_deflate */
    if (cp_buf_append_str(&mtree_raw, "#mtree\n/set type=file uid=0 gid=0 mode=644\n") != 0) goto fail;
    snprintf(line, sizeof(line), "./.PKGINFO time=%lu.0 mode=644 size=%lu sha256digest=%s\n",
             (unsigned long)now_ts, (unsigned long)pkginfo_buf.len, pkginfo_sha);
    if (cp_buf_append_str(&mtree_raw, line) != 0) goto fail;
    snprintf(line, sizeof(line), "./.BUILDINFO time=%lu.0 mode=644 size=%lu sha256digest=%s\n",
             (unsigned long)now_ts, (unsigned long)buildinfo_buf.len, buildinfo_sha);
    if (cp_buf_append_str(&mtree_raw, line) != 0) goto fail;
    if (has_install_buf) {
        snprintf(line, sizeof(line), "./.INSTALL time=%lu.0 mode=644 size=%lu sha256digest=%s\n",
                 (unsigned long)now_ts, (unsigned long)install_buf.len, install_sha);
        if (cp_buf_append_str(&mtree_raw, line) != 0) goto fail;
    }
    for (i = 0; i < entries.count; i++) {
        const cp_entry_t *e = &entries.items[i];
        if (e->kind == 1) {
            snprintf(line, sizeof(line), "./%s time=%lu.0 mode=%o type=dir\n",
                     e->rel_path, (unsigned long)e->mtime, (unsigned)e->mode);
        } else if (e->kind == 2) {
            snprintf(line, sizeof(line), "./%s time=%lu.0 mode=%o type=link link=%s\n",
                     e->rel_path, (unsigned long)e->mtime, (unsigned)e->mode, e->link_target);
        } else {
            snprintf(line, sizeof(line), "./%s time=%lu.0 mode=%o size=%lu sha256digest=%s\n",
                     e->rel_path, (unsigned long)e->mtime, (unsigned)e->mode,
                     (unsigned long)e->size, e->sha256);
        }
        if (cp_buf_append_str(&mtree_raw, line) != 0) goto fail;
    }

    /* Upstream pacman guardrail #2: gzip-compress .MTREE via Layer 0 utility_deflate */
    if (cp_gzip_mem(mtree_raw.data, mtree_raw.len, &mtree_gz) != 0) {
        fprintf(stderr, "[crackpkg] Failed to gzip-compress .MTREE\n");
        goto fail;
    }

    /*
     * Upstream pacman guardrail #1:
     * Write dot-metadata entries (.PKGINFO, .BUILDINFO, .MTREE, optional .INSTALL)
     * AT THE VERY FRONT of the USTAR archive BEFORE any payload entries!
     */
    if (cp_tar_append_entry(&tar_buf, ".PKGINFO", '0', 0644, (uint64_t)pkginfo_buf.len,
                            now_ts, NULL, pkginfo_buf.data) != 0) goto fail;
    if (cp_tar_append_entry(&tar_buf, ".BUILDINFO", '0', 0644, (uint64_t)buildinfo_buf.len,
                            now_ts, NULL, buildinfo_buf.data) != 0) goto fail;
    if (cp_tar_append_entry(&tar_buf, ".MTREE", '0', 0644, (uint64_t)mtree_gz.len,
                            now_ts, NULL, mtree_gz.data) != 0) goto fail;
    if (has_install_buf) {
        if (cp_tar_append_entry(&tar_buf, ".INSTALL", '0', 0644, (uint64_t)install_buf.len,
                                now_ts, NULL, install_buf.data) != 0) goto fail;
    }

    /* Emit sorted payload entries */
    for (i = 0; i < entries.count; i++) {
        const cp_entry_t *e = &entries.items[i];
        if (e->kind == 1) {
            char dir_name[516];
            snprintf(dir_name, sizeof(dir_name), "%s/", e->rel_path);
            if (cp_tar_append_entry(&tar_buf, dir_name, '5', e->mode, 0, e->mtime, NULL, NULL) != 0) goto fail;
        } else if (e->kind == 2) {
            if (cp_tar_append_entry(&tar_buf, e->rel_path, '2', e->mode, 0, e->mtime, e->link_target, NULL) != 0) goto fail;
        } else {
            if (cp_tar_append_file_from_disk(&tar_buf, e) != 0) goto fail;
        }
    }

    /* Two 512-byte zero EOF blocks */
    if (cp_buf_append_zeros(&tar_buf, 1024U) != 0) goto fail;

    eff_fmt = (format && format[0] != '\0') ? format : "zst";
    if (strcmp(eff_fmt, "gz") == 0)       ext = ".pkg.tar.gz";
    else if (strcmp(eff_fmt, "tar") == 0) ext = ".pkg.tar";
    else                                  ext = ".pkg.tar.zst";

    if (snprintf(final_path, sizeof(final_path), "%s/%s-%s-%s%s",
                 out_dir, r->pkgname, full_ver, pkg_arch, ext) >= (int)sizeof(final_path)) {
        goto fail;
    }

    if (cp_write_compressed_archive(tar_buf.data, tar_buf.len, eff_fmt, final_path) != 0) {
        fprintf(stderr, "[crackpkg] Failed to write archive '%s'\n", final_path);
        goto fail;
    }

    if (out_pkg_path && out_pkg_path_sz > 0) {
        strncpy(out_pkg_path, final_path, out_pkg_path_sz - 1U);
        out_pkg_path[out_pkg_path_sz - 1U] = '\0';
    }

    if (verbose) {
        printf("[crackpkg] Packed %lu payload entries -> %s (mtree_gz=%lu bytes)\n",
               (unsigned long)entries.count, final_path, (unsigned long)mtree_gz.len);
    }

    free(entries.items);
    cp_buf_free(&pkginfo_buf);
    cp_buf_free(&buildinfo_buf);
    cp_buf_free(&mtree_raw);
    cp_buf_free(&mtree_gz);
    cp_buf_free(&install_buf);
    cp_buf_free(&tar_buf);
    return 0;

fail:
    free(entries.items);
    cp_buf_free(&pkginfo_buf);
    cp_buf_free(&buildinfo_buf);
    cp_buf_free(&mtree_raw);
    cp_buf_free(&mtree_gz);
    cp_buf_free(&install_buf);
    cp_buf_free(&tar_buf);
    return -1;
}
