/******************************************************************************
- Filename:    utility_resolver.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Layer 0 pure ANSI C89 Minimal-Rescue Dependency Resolver and
               Binary-Neutral Little-Endian pkgdeps.bin Companion Store.
               - Zero <ctype.h>, zero // comments, strict -std=c89 -Wpedantic
               - Heap-allocated iterative DFS (musl 128 KB stack safe)
               - Full [lower, upper) multi-provider Provides range scan
               - Pinned Stage 0 core ordering (libgcc-s1 before libc6)
               - White-hat Blue/Cyan/White/Gold/Silver thin "->" rendering
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_resolver.h"
#include "utility_tri_pkg_internal.h"
#include <sys/mman.h>

/* ============================================================================
 * Pure ASCII Character & Unsigned-Byte String Helpers (Zero <ctype.h>)
 * ========================================================================== */

static int res_is_space(unsigned char c) {
    return (c == (unsigned char)' '  || c == (unsigned char)'\t' ||
            c == (unsigned char)'\n' || c == (unsigned char)'\r' ||
            c == (unsigned char)'\v' || c == (unsigned char)'\f') ? 1 : 0;
}

static int res_ucmp(const char *a, const char *b) {
    const unsigned char *pa = (const unsigned char *)a;
    const unsigned char *pb = (const unsigned char *)b;
    if (pa == pb) return 0;
    if (!pa) return -1;
    if (!pb) return 1;
    while (*pa != 0U && *pa == *pb) {
        pa++;
        pb++;
    }
    if (*pa < *pb) return -1;
    if (*pa > *pb) return 1;
    return 0;
}

static int res_ucmp_slice(const char *a, size_t alen, const char *b, size_t blen) {
    size_t n = (alen < blen) ? alen : blen;
    size_t i;
    for (i = 0U; i < n; i++) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (ca != cb) {
            return (ca < cb) ? -1 : 1;
        }
    }
    if (alen < blen) return -1;
    if (alen > blen) return 1;
    return 0;
}

static int res_starts_with(const char *s, const char *prefix) {
    size_t plen;
    if (!s || !prefix) return 0;
    plen = strlen(prefix);
    return (strncmp(s, prefix, plen) == 0) ? 1 : 0;
}

static int res_ends_with(const char *s, const char *suffix) {
    size_t slen;
    size_t suflen;
    if (!s || !suffix) return 0;
    slen = strlen(s);
    suflen = strlen(suffix);
    if (slen < suflen) return 0;
    return (memcmp(s + (slen - suflen), suffix, suflen) == 0) ? 1 : 0;
}

static void res_copy_str(char *dst, size_t dst_sz, const char *src) {
    size_t len;
    if (!dst || dst_sz == 0U) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= dst_sz) {
        len = dst_sz - 1U;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static void res_copy_slice(char *dst, size_t dst_sz, const char *src, size_t len) {
    if (!dst || dst_sz == 0U) return;
    if (!src || len == 0U) {
        dst[0] = '\0';
        return;
    }
    if (len >= dst_sz) {
        len = dst_sz - 1U;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static void res_put_le32(unsigned char *dst, uint32_t v) {
    dst[0] = (unsigned char)(v & 0xFFU);
    dst[1] = (unsigned char)((v >> 8) & 0xFFU);
    dst[2] = (unsigned char)((v >> 16) & 0xFFU);
    dst[3] = (unsigned char)((v >> 24) & 0xFFU);
}

static uint32_t res_get_le32(const unsigned char *src) {
    return (uint32_t)src[0] |
           ((uint32_t)src[1] << 8) |
           ((uint32_t)src[2] << 16) |
           ((uint32_t)src[3] << 24);
}

/* ============================================================================
 * 1. Binary-Neutral LE pkgdeps.bin Companion Store Writer & mmap Reader
 * ========================================================================== */

typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} res_pool_t;

static int res_pool_init(res_pool_t *p) {
    p->data = (char *)malloc(256U);
    if (!p->data) {
        p->len = 0U;
        p->cap = 0U;
        return -1;
    }
    /* Reserve offset 0 as the canonical empty NUL-terminated string "" */
    p->data[0] = '\0';
    p->len = 1U;
    p->cap = 256U;
    return 0;
}

static int res_pool_add(res_pool_t *p, const char *s, size_t len, uint32_t *out_off) {
    size_t need;
    if (!s || len == 0U) {
        *out_off = 0U;
        return 0;
    }
    if (len > (size_t)(64UL * 1024UL * 1024UL) ||
        p->len > (size_t)(128UL * 1024UL * 1024UL)) {
        return -1;
    }
    need = p->len + len + 1U;
    if (need > p->cap) {
        size_t ncap = p->cap;
        char *nb;
        while (ncap < need) {
            if (ncap > (size_t)(128UL * 1024UL * 1024UL)) {
                return -1;
            }
            ncap *= 2U;
        }
        nb = (char *)realloc(p->data, ncap);
        if (!nb) {
            return -1;
        }
        p->data = nb;
        p->cap = ncap;
    }
    *out_off = (uint32_t)p->len;
    memcpy(p->data + p->len, s, len);
    p->len += len;
    p->data[p->len++] = '\0';
    return 0;
}

typedef struct {
    const char *name;
    const char *deps;
    uint32_t    flags;
} res_dep_row_t;

typedef struct {
    char *vname;
    char *prov;
    char *ver;
} res_prov_row_t;

static int res_dep_row_cmp(const void *a, const void *b) {
    const res_dep_row_t *ra = (const res_dep_row_t *)a;
    const res_dep_row_t *rb = (const res_dep_row_t *)b;
    return res_ucmp(ra->name, rb->name);
}

static int res_prov_row_cmp(const void *a, const void *b) {
    const res_prov_row_t *ra = (const res_prov_row_t *)a;
    const res_prov_row_t *rb = (const res_prov_row_t *)b;
    int c = res_ucmp(ra->vname, rb->vname);
    if (c != 0) return c;
    c = res_ucmp(ra->prov, rb->prov);
    if (c != 0) return c;
    return res_ucmp(ra->ver, rb->ver);
}

static char *res_strdup_slice(const char *s, size_t len) {
    char *out = (char *)malloc(len + 1U);
    if (!out) return NULL;
    if (len > 0U) {
        memcpy(out, s, len);
    }
    out[len] = '\0';
    return out;
}

/*
 * Parse a single Provides token into (virtual_name, optional_version):
 *   - Debian: "foo (= 2.0)" or "foo:any (= 2.0-1)" -> ("foo", "2.0")
 *   - RPM/Arch: "foo=2.0" or "foo = 2.0" -> ("foo", "2.0")
 *   - Unversioned / soname: "libz.so.1()(64bit)" -> ("libz.so.1()(64bit)", "")
 */
static void res_parse_provide_token(
    const char *tok,
    size_t tok_len,
    char *out_vname,
    size_t vname_sz,
    char *out_ver,
    size_t ver_sz
) {
    const char *start = tok;
    const char *end = tok + tok_len;
    const char *p;
    const char *name_end;

    out_vname[0] = '\0';
    out_ver[0] = '\0';

    while (start < end && res_is_space((unsigned char)*start)) {
        start++;
    }
    while (end > start && res_is_space((unsigned char)end[-1])) {
        end--;
    }
    if (start >= end) {
        return;
    }

    /* Check for Debian style "name (= ver)" where '(' is preceded by space */
    p = start;
    while (p < end) {
        if (*p == '(' && p > start && res_is_space((unsigned char)p[-1])) {
            const char *close_p = p + 1;
            const char *vs;
            const char *ve;
            name_end = p;
            while (name_end > start && res_is_space((unsigned char)name_end[-1])) {
                name_end--;
            }
            /* Strip Debian :arch qualifier if present */
            {
                const char *colon = start;
                while (colon < name_end && *colon != ':') {
                    colon++;
                }
                if (colon < name_end) {
                    name_end = colon;
                }
            }
            res_copy_slice(out_vname, vname_sz, start, (size_t)(name_end - start));

            while (close_p < end && *close_p != ')') {
                close_p++;
            }
            vs = p + 1;
            while (vs < close_p && (res_is_space((unsigned char)*vs) || *vs == '=')) {
                vs++;
            }
            ve = close_p;
            while (ve > vs && res_is_space((unsigned char)ve[-1])) {
                ve--;
            }
            res_copy_slice(out_ver, ver_sz, vs, (size_t)(ve - vs));
            return;
        }
        p++;
    }

    /* Check for RPM/Arch style "name=ver" or "name = ver" */
    p = start;
    while (p < end && *p != '=') {
        p++;
    }
    if (p < end && *p == '=') {
        const char *vs = p + 1;
        name_end = p;
        while (name_end > start && res_is_space((unsigned char)name_end[-1])) {
            name_end--;
        }
        while (vs < end && res_is_space((unsigned char)*vs)) {
            vs++;
        }
        res_copy_slice(out_vname, vname_sz, start, (size_t)(name_end - start));
        res_copy_slice(out_ver, ver_sz, vs, (size_t)(end - vs));
        return;
    }

    /* Unversioned virtual name or RPM soname (strip trailing Debian :arch only if no '(') */
    name_end = end;
    {
        const char *has_paren = start;
        while (has_paren < end && *has_paren != '(') {
            has_paren++;
        }
        if (has_paren == end) {
            const char *colon = start;
            while (colon < name_end && *colon != ':') {
                colon++;
            }
            if (colon < name_end) {
                name_end = colon;
            }
        }
    }
    res_copy_slice(out_vname, vname_sz, start, (size_t)(name_end - start));
}

static void res_free_prov_rows(res_prov_row_t *rows, size_t count) {
    size_t i;
    if (!rows) return;
    for (i = 0U; i < count; i++) {
        free(rows[i].vname);
        free(rows[i].prov);
        free(rows[i].ver);
    }
    free(rows);
}

utility_error_t utility_pkgdeps_write_atomic(
    const char *path,
    uint32_t distro_id,
    uint32_t pkginfo_count,
    const utility_pkgdep_input_t *entries,
    size_t count
) {
    char tmp_path[UTILITY_CFG_PATH_MAX + 8];
    unsigned char hdr[UTILITY_PKGDEPS_HDR_SIZE];
    unsigned char rec_buf[UTILITY_PKGDEPS_DEP_REC_SIZE];
    res_dep_row_t *dep_rows = NULL;
    size_t dep_count = 0U;
    res_prov_row_t *prov_rows = NULL;
    size_t prov_count = 0U;
    size_t prov_cap = 0U;
    size_t uniq_prov = 0U;
    res_pool_t pool;
    unsigned char *dep_table = NULL;
    unsigned char *prov_table = NULL;
    FILE *fp = NULL;
    size_t i;

    if (!path || path[0] == '\0') {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (count > 0U && !entries) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (count > UTILITY_PKGDEPS_MAX_RECORDS) {
        return UTILITY_ERROR_SIZE_LIMIT;
    }
    if (strlen(path) + 5U >= sizeof(tmp_path)) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }

    if (res_pool_init(&pool) != 0) {
        return UTILITY_ERROR_MEMORY_ALLOCATION;
    }

    if (count > 0U) {
        dep_rows = (res_dep_row_t *)malloc(count * sizeof(res_dep_row_t));
        if (!dep_rows) {
            free(pool.data);
            return UTILITY_ERROR_MEMORY_ALLOCATION;
        }
        for (i = 0U; i < count; i++) {
            const char *pname = entries[i].name;
            const char *pstr = entries[i].provides_packed;
            if (!pname || pname[0] == '\0') {
                continue;
            }
            dep_rows[dep_count].name = pname;
            dep_rows[dep_count].deps = entries[i].deps_packed ? entries[i].deps_packed : "";
            dep_rows[dep_count].flags = entries[i].flags;
            dep_count++;

            if (pstr && pstr[0] != '\0') {
                const char *cur = pstr;
                while (*cur != '\0') {
                    const char *sep = cur;
                    char vname[UTILITY_PKG_NAME_MAX];
                    char vver[UTILITY_PKG_VER_MAX];
                    while (*sep != '\0' && *sep != UTILITY_PKGDEPS_DELIM) {
                        sep++;
                    }
                    res_parse_provide_token(
                        cur, (size_t)(sep - cur),
                        vname, sizeof(vname),
                        vver, sizeof(vver)
                    );
                    if (vname[0] != '\0') {
                        char *vc;
                        char *pc;
                        char *ec;
                        if (prov_count == prov_cap) {
                            size_t ncap = (prov_cap == 0U) ? 64U : (prov_cap * 2U);
                            res_prov_row_t *nr;
                            if (ncap > UTILITY_PKGDEPS_MAX_PROVIDES) {
                                res_free_prov_rows(prov_rows, prov_count);
                                free(dep_rows);
                                free(pool.data);
                                return UTILITY_ERROR_SIZE_LIMIT;
                            }
                            nr = (res_prov_row_t *)realloc(prov_rows, ncap * sizeof(res_prov_row_t));
                            if (!nr) {
                                res_free_prov_rows(prov_rows, prov_count);
                                free(dep_rows);
                                free(pool.data);
                                return UTILITY_ERROR_MEMORY_ALLOCATION;
                            }
                            prov_rows = nr;
                            prov_cap = ncap;
                        }
                        vc = res_strdup_slice(vname, strlen(vname));
                        pc = res_strdup_slice(pname, strlen(pname));
                        ec = res_strdup_slice(vver, strlen(vver));
                        if (!vc || !pc || !ec) {
                            free(vc);
                            free(pc);
                            free(ec);
                            res_free_prov_rows(prov_rows, prov_count);
                            free(dep_rows);
                            free(pool.data);
                            return UTILITY_ERROR_MEMORY_ALLOCATION;
                        }
                        prov_rows[prov_count].vname = vc;
                        prov_rows[prov_count].prov = pc;
                        prov_rows[prov_count].ver = ec;
                        prov_count++;
                    }
                    if (*sep == UTILITY_PKGDEPS_DELIM) {
                        cur = sep + 1;
                    } else {
                        break;
                    }
                }
            }
        }
    }

    if (dep_count > 1U) {
        qsort(dep_rows, dep_count, sizeof(res_dep_row_t), res_dep_row_cmp);
    }
    if (prov_count > 1U) {
        qsort(prov_rows, prov_count, sizeof(res_prov_row_t), res_prov_row_cmp);
    }

    /* Deduplicate identical (vname, provider, ver) tuples */
    uniq_prov = 0U;
    for (i = 0U; i < prov_count; i++) {
        if (uniq_prov > 0U &&
            res_ucmp(prov_rows[uniq_prov - 1U].vname, prov_rows[i].vname) == 0 &&
            res_ucmp(prov_rows[uniq_prov - 1U].prov, prov_rows[i].prov) == 0 &&
            res_ucmp(prov_rows[uniq_prov - 1U].ver, prov_rows[i].ver) == 0) {
            free(prov_rows[i].vname);
            free(prov_rows[i].prov);
            free(prov_rows[i].ver);
        } else {
            if (uniq_prov != i) {
                prov_rows[uniq_prov] = prov_rows[i];
            }
            uniq_prov++;
        }
    }
    prov_count = uniq_prov;

    if (dep_count > 0U) {
        dep_table = (unsigned char *)malloc(dep_count * UTILITY_PKGDEPS_DEP_REC_SIZE);
        if (!dep_table) {
            res_free_prov_rows(prov_rows, prov_count);
            free(dep_rows);
            free(pool.data);
            return UTILITY_ERROR_MEMORY_ALLOCATION;
        }
        for (i = 0U; i < dep_count; i++) {
            uint32_t name_off = 0U;
            uint32_t deps_off = 0U;
            size_t nlen = strlen(dep_rows[i].name);
            size_t dlen = strlen(dep_rows[i].deps);
            if (res_pool_add(&pool, dep_rows[i].name, nlen, &name_off) != 0 ||
                res_pool_add(&pool, dep_rows[i].deps, dlen, &deps_off) != 0) {
                free(dep_table);
                res_free_prov_rows(prov_rows, prov_count);
                free(dep_rows);
                free(pool.data);
                return UTILITY_ERROR_MEMORY_ALLOCATION;
            }
            res_put_le32(rec_buf + 0,  name_off);
            res_put_le32(rec_buf + 4,  (uint32_t)nlen);
            res_put_le32(rec_buf + 8,  deps_off);
            res_put_le32(rec_buf + 12, (uint32_t)dlen);
            res_put_le32(rec_buf + 16, dep_rows[i].flags);
            res_put_le32(rec_buf + 20, 0U);
            memcpy(dep_table + i * UTILITY_PKGDEPS_DEP_REC_SIZE, rec_buf, UTILITY_PKGDEPS_DEP_REC_SIZE);
        }
    }

    if (prov_count > 0U) {
        prov_table = (unsigned char *)malloc(prov_count * UTILITY_PKGDEPS_PROV_REC_SIZE);
        if (!prov_table) {
            free(dep_table);
            res_free_prov_rows(prov_rows, prov_count);
            free(dep_rows);
            free(pool.data);
            return UTILITY_ERROR_MEMORY_ALLOCATION;
        }
        for (i = 0U; i < prov_count; i++) {
            uint32_t v_off = 0U;
            uint32_t p_off = 0U;
            uint32_t e_off = 0U;
            size_t vlen = strlen(prov_rows[i].vname);
            size_t plen = strlen(prov_rows[i].prov);
            size_t elen = strlen(prov_rows[i].ver);
            if (res_pool_add(&pool, prov_rows[i].vname, vlen, &v_off) != 0 ||
                res_pool_add(&pool, prov_rows[i].prov, plen, &p_off) != 0 ||
                res_pool_add(&pool, prov_rows[i].ver, elen, &e_off) != 0) {
                free(prov_table);
                free(dep_table);
                res_free_prov_rows(prov_rows, prov_count);
                free(dep_rows);
                free(pool.data);
                return UTILITY_ERROR_MEMORY_ALLOCATION;
            }
            res_put_le32(rec_buf + 0,  v_off);
            res_put_le32(rec_buf + 4,  (uint32_t)vlen);
            res_put_le32(rec_buf + 8,  p_off);
            res_put_le32(rec_buf + 12, (uint32_t)plen);
            res_put_le32(rec_buf + 16, e_off);
            res_put_le32(rec_buf + 20, (uint32_t)elen);
            memcpy(prov_table + i * UTILITY_PKGDEPS_PROV_REC_SIZE, rec_buf, UTILITY_PKGDEPS_PROV_REC_SIZE);
        }
    }

    sprintf(tmp_path, "%s.tmp", path);
    fp = fopen(tmp_path, "wb");
    if (!fp) {
        free(prov_table);
        free(dep_table);
        res_free_prov_rows(prov_rows, prov_count);
        free(dep_rows);
        free(pool.data);
        return UTILITY_ERROR;
    }

    memcpy(hdr + 0, UTILITY_PKGDEPS_MAGIC, 4U);
    res_put_le32(hdr + 4,  UTILITY_PKGDEPS_VERSION);
    res_put_le32(hdr + 8,  distro_id);
    res_put_le32(hdr + 12, pkginfo_count);
    res_put_le32(hdr + 16, (uint32_t)dep_count);
    res_put_le32(hdr + 20, (uint32_t)prov_count);
    res_put_le32(hdr + 24, (uint32_t)pool.len);
    res_put_le32(hdr + 28, 0U);

    if (fwrite(hdr, 1U, UTILITY_PKGDEPS_HDR_SIZE, fp) != UTILITY_PKGDEPS_HDR_SIZE ||
        (dep_count > 0U && fwrite(dep_table, 1U, dep_count * UTILITY_PKGDEPS_DEP_REC_SIZE, fp) !=
                               dep_count * UTILITY_PKGDEPS_DEP_REC_SIZE) ||
        (prov_count > 0U && fwrite(prov_table, 1U, prov_count * UTILITY_PKGDEPS_PROV_REC_SIZE, fp) !=
                                prov_count * UTILITY_PKGDEPS_PROV_REC_SIZE) ||
        fwrite(pool.data, 1U, pool.len, fp) != pool.len) {
        fclose(fp);
        unlink(tmp_path);
        free(prov_table);
        free(dep_table);
        res_free_prov_rows(prov_rows, prov_count);
        free(dep_rows);
        free(pool.data);
        return UTILITY_ERROR;
    }

    free(prov_table);
    free(dep_table);
    res_free_prov_rows(prov_rows, prov_count);
    free(dep_rows);
    free(pool.data);

    if (fclose(fp) != 0) {
        unlink(tmp_path);
        return UTILITY_ERROR;
    }
    if (rename(tmp_path, path) != 0) {
        unlink(tmp_path);
        return UTILITY_ERROR;
    }
    return UTILITY_SUCCESS;
}

static utility_error_t res_pool_read_checked(
    const utility_pkgdeps_store_t *store,
    uint32_t off,
    uint32_t len,
    const char **out_ptr
) {
    const char *pool;
    if (!store || !store->mapped || !out_ptr) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (store->str_pool_bytes == 0U || off >= store->str_pool_bytes) {
        return UTILITY_ERR_TRUNCATED;
    }
    if (len > (store->str_pool_bytes - 1U - off)) {
        return UTILITY_ERR_TRUNCATED;
    }
    pool = (const char *)((const unsigned char *)store->mapped + store->pool_offset);
    if (pool[off + len] != '\0') {
        return UTILITY_ERR_PROTOCOL;
    }
    *out_ptr = pool + off;
    return UTILITY_SUCCESS;
}

utility_error_t utility_pkgdeps_open(
    utility_pkgdeps_store_t *store,
    const char *path,
    uint32_t expected_distro_id,
    uint32_t expected_pkginfo_count
) {
    int fd;
    struct stat st;
    void *mapped;
    const unsigned char *base;
    uint32_t ver;
    uint32_t did;
    uint32_t pi_cnt;
    uint32_t dep_cnt;
    uint32_t prov_cnt;
    uint32_t pool_sz;
    uint64_t deps_bytes;
    uint64_t provs_bytes;
    uint64_t total_expected;

    if (!store || !path) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    memset(store, 0, sizeof(*store));

    fd = open(path, O_RDONLY);
    if (fd < 0) {
        return (errno == ENOENT) ? UTILITY_ERR_NOT_FOUND : UTILITY_ERROR;
    }
    if (fstat(fd, &st) != 0 || st.st_size < (off_t)UTILITY_PKGDEPS_HDR_SIZE) {
        close(fd);
        return UTILITY_ERR_TRUNCATED;
    }
    mapped = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (mapped == MAP_FAILED) {
        return UTILITY_ERROR;
    }

    base = (const unsigned char *)mapped;
    if (memcmp(base, UTILITY_PKGDEPS_MAGIC, 4U) != 0) {
        munmap(mapped, (size_t)st.st_size);
        return UTILITY_ERR_PROTOCOL;
    }
    ver      = res_get_le32(base + 4);
    did      = res_get_le32(base + 8);
    pi_cnt   = res_get_le32(base + 12);
    dep_cnt  = res_get_le32(base + 16);
    prov_cnt = res_get_le32(base + 20);
    pool_sz  = res_get_le32(base + 24);

    if (ver != UTILITY_PKGDEPS_VERSION ||
        did != expected_distro_id ||
        dep_cnt > UTILITY_PKGDEPS_MAX_RECORDS ||
        prov_cnt > UTILITY_PKGDEPS_MAX_PROVIDES ||
        pool_sz == 0U ||
        pool_sz > (uint32_t)(128UL * 1024UL * 1024UL)) {
        munmap(mapped, (size_t)st.st_size);
        return UTILITY_ERR_PROTOCOL;
    }
    if (expected_pkginfo_count != 0xFFFFFFFFU && pi_cnt != expected_pkginfo_count) {
        munmap(mapped, (size_t)st.st_size);
        return UTILITY_ERR_PROTOCOL;
    }

    deps_bytes = (uint64_t)dep_cnt * (uint64_t)UTILITY_PKGDEPS_DEP_REC_SIZE;
    provs_bytes = (uint64_t)prov_cnt * (uint64_t)UTILITY_PKGDEPS_PROV_REC_SIZE;
    total_expected = (uint64_t)UTILITY_PKGDEPS_HDR_SIZE + deps_bytes + provs_bytes + (uint64_t)pool_sz;
    if (total_expected > (uint64_t)st.st_size) {
        munmap(mapped, (size_t)st.st_size);
        return UTILITY_ERR_TRUNCATED;
    }
    if (base[(size_t)(total_expected - 1U)] != 0U) {
        munmap(mapped, (size_t)st.st_size);
        return UTILITY_ERR_PROTOCOL;
    }

    store->mapped         = mapped;
    store->mapped_size    = (size_t)st.st_size;
    store->version        = ver;
    store->distro_id      = did;
    store->pkginfo_count  = pi_cnt;
    store->dep_count      = dep_cnt;
    store->prov_count     = prov_cnt;
    store->str_pool_bytes = pool_sz;
    store->deps_offset    = UTILITY_PKGDEPS_HDR_SIZE;
    store->provs_offset   = (uint32_t)((uint64_t)UTILITY_PKGDEPS_HDR_SIZE + deps_bytes);
    store->pool_offset    = (uint32_t)((uint64_t)UTILITY_PKGDEPS_HDR_SIZE + deps_bytes + provs_bytes);
    return UTILITY_SUCCESS;
}

void utility_pkgdeps_close(utility_pkgdeps_store_t *store) {
    if (!store) return;
    if (store->mapped && store->mapped_size > 0U) {
        munmap(store->mapped, store->mapped_size);
    }
    memset(store, 0, sizeof(*store));
}

utility_error_t utility_pkgdeps_find_deps(
    const utility_pkgdeps_store_t *store,
    const char *pkg_name,
    const char **out_deps,
    size_t *out_deps_len,
    uint32_t *out_flags
) {
    const unsigned char *base;
    uint32_t lo;
    uint32_t hi;
    size_t target_len;

    if (out_deps) *out_deps = NULL;
    if (out_deps_len) *out_deps_len = 0U;
    if (out_flags) *out_flags = 0U;
    if (!store || !store->mapped || !pkg_name) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (store->dep_count == 0U) {
        return UTILITY_ERR_NOT_FOUND;
    }

    base = (const unsigned char *)store->mapped + store->deps_offset;
    target_len = strlen(pkg_name);
    lo = 0U;
    hi = store->dep_count;

    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2U;
        const unsigned char *rec = base + (size_t)mid * UTILITY_PKGDEPS_DEP_REC_SIZE;
        uint32_t noff = res_get_le32(rec + 0);
        uint32_t nlen = res_get_le32(rec + 4);
        const char *name_ptr = NULL;
        int cmp;
        utility_error_t rc = res_pool_read_checked(store, noff, nlen, &name_ptr);
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
        cmp = res_ucmp_slice(name_ptr, (size_t)nlen, pkg_name, target_len);
        if (cmp == 0) {
            uint32_t doff = res_get_le32(rec + 8);
            uint32_t dlen = res_get_le32(rec + 12);
            const char *deps_ptr = NULL;
            rc = res_pool_read_checked(store, doff, dlen, &deps_ptr);
            if (rc != UTILITY_SUCCESS) {
                return rc;
            }
            if (out_deps) *out_deps = deps_ptr;
            if (out_deps_len) *out_deps_len = (size_t)dlen;
            if (out_flags) *out_flags = res_get_le32(rec + 16);
            return UTILITY_SUCCESS;
        }
        if (cmp < 0) {
            lo = mid + 1U;
        } else {
            hi = mid;
        }
    }
    return UTILITY_ERR_NOT_FOUND;
}

utility_error_t utility_pkgdeps_find_provides_range(
    const utility_pkgdeps_store_t *store,
    const char *virtual_name,
    size_t *out_lower,
    size_t *out_upper
) {
    const unsigned char *base;
    uint32_t lo;
    uint32_t hi;
    uint32_t lower_idx;
    uint32_t upper_idx;
    size_t target_len;

    if (out_lower) *out_lower = 0U;
    if (out_upper) *out_upper = 0U;
    if (!store || !store->mapped || !virtual_name || !out_lower || !out_upper) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (store->prov_count == 0U) {
        return UTILITY_ERR_NOT_FOUND;
    }

    base = (const unsigned char *)store->mapped + store->provs_offset;
    target_len = strlen(virtual_name);

    /* 1. Binary search for exact lower_bound (first key >= virtual_name) */
    lo = 0U;
    hi = store->prov_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2U;
        const unsigned char *rec = base + (size_t)mid * UTILITY_PKGDEPS_PROV_REC_SIZE;
        uint32_t voff = res_get_le32(rec + 0);
        uint32_t vlen = res_get_le32(rec + 4);
        const char *vptr = NULL;
        utility_error_t rc = res_pool_read_checked(store, voff, vlen, &vptr);
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
        if (res_ucmp_slice(vptr, (size_t)vlen, virtual_name, target_len) < 0) {
            lo = mid + 1U;
        } else {
            hi = mid;
        }
    }
    lower_idx = lo;

    /* 2. Scan full contiguous equal-key range [lower, upper) */
    upper_idx = lower_idx;
    while (upper_idx < store->prov_count) {
        const unsigned char *rec = base + (size_t)upper_idx * UTILITY_PKGDEPS_PROV_REC_SIZE;
        uint32_t voff = res_get_le32(rec + 0);
        uint32_t vlen = res_get_le32(rec + 4);
        const char *vptr = NULL;
        utility_error_t rc = res_pool_read_checked(store, voff, vlen, &vptr);
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
        if (res_ucmp_slice(vptr, (size_t)vlen, virtual_name, target_len) != 0) {
            break;
        }
        upper_idx++;
    }

    if (lower_idx == upper_idx) {
        return UTILITY_ERR_NOT_FOUND;
    }
    *out_lower = (size_t)lower_idx;
    *out_upper = (size_t)upper_idx;
    return UTILITY_SUCCESS;
}

utility_error_t utility_pkgdeps_get_provide(
    const utility_pkgdeps_store_t *store,
    size_t idx,
    const char **out_provider,
    size_t *out_provider_len,
    const char **out_ver,
    size_t *out_ver_len
) {
    const unsigned char *rec;
    uint32_t poff;
    uint32_t plen;
    uint32_t eoff;
    uint32_t elen;
    const char *pptr = NULL;
    const char *eptr = NULL;
    utility_error_t rc;

    if (out_provider) *out_provider = NULL;
    if (out_provider_len) *out_provider_len = 0U;
    if (out_ver) *out_ver = NULL;
    if (out_ver_len) *out_ver_len = 0U;
    if (!store || !store->mapped) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (idx >= (size_t)store->prov_count) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    rec = (const unsigned char *)store->mapped + store->provs_offset +
          idx * UTILITY_PKGDEPS_PROV_REC_SIZE;
    poff = res_get_le32(rec + 8);
    plen = res_get_le32(rec + 12);
    eoff = res_get_le32(rec + 16);
    elen = res_get_le32(rec + 20);

    rc = res_pool_read_checked(store, poff, plen, &pptr);
    if (rc != UTILITY_SUCCESS) return rc;
    rc = res_pool_read_checked(store, eoff, elen, &eptr);
    if (rc != UTILITY_SUCCESS) return rc;

    if (out_provider) *out_provider = pptr;
    if (out_provider_len) *out_provider_len = (size_t)plen;
    if (out_ver) *out_ver = eptr;
    if (out_ver_len) *out_ver_len = (size_t)elen;
    return UTILITY_SUCCESS;
}

/* Read pkginfo.bin header record count without decoding records (for fail-closed sync check) */
static utility_error_t res_read_pkginfo_count(const char *pkginfo_path, uint32_t *out_count) {
    int fd;
    unsigned char hdr[16];
    ssize_t n;

    *out_count = 0xFFFFFFFFU;
    if (!pkginfo_path || pkginfo_path[0] == '\0') {
        return UTILITY_ERROR_NULL_POINTER;
    }
    fd = open(pkginfo_path, O_RDONLY);
    if (fd < 0) {
        return (errno == ENOENT) ? UTILITY_ERR_NOT_FOUND : UTILITY_ERROR;
    }
    n = read(fd, hdr, sizeof(hdr));
    close(fd);
    if (n != (ssize_t)sizeof(hdr)) {
        return UTILITY_ERR_TRUNCATED;
    }
    if (memcmp(hdr, "AUPI", 4U) != 0 || res_get_le32(hdr + 4) != 1U) {
        return UTILITY_ERR_PROTOCOL;
    }
    *out_count = res_get_le32(hdr + 8);
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * 2. Minimal-Rescue Policy & Pinned Stage 0 Sub-Priority Rules
 * ========================================================================== */

/*
 * Pinned Stage 0 internal sub-priority so libc6 <-> libgcc-s1 cycles ALWAYS
 * install in identical rescue order regardless of traversal entry point:
 *   0: filesystem / base-files / setup
 *   1: libgcc-s1 / libgcc1 / libgcc / gcc-libs
 *   2: libc6 / libc-bin / glibc / musl
 *   3: libstdc++*
 *   4: zlib* / libz1
 *   5: other essential/core runtime
 * Returns 0xFFFFFFFFU if not a Stage 0 core runtime package.
 */
static uint32_t res_stage0_rank(const char *name) {
    if (!name || name[0] == '\0') return 0xFFFFFFFFU;

    if (strcmp(name, "filesystem") == 0 ||
        strcmp(name, "base-files") == 0 ||
        strcmp(name, "setup") == 0) {
        return 0U;
    }
    if (strcmp(name, "libgcc-s1") == 0 ||
        strcmp(name, "libgcc1") == 0 ||
        strcmp(name, "libgcc") == 0 ||
        strcmp(name, "gcc-libs") == 0 ||
        res_starts_with(name, "libgcc-s")) {
        return 1U;
    }
    if (strcmp(name, "libc6") == 0 ||
        strcmp(name, "libc-bin") == 0 ||
        strcmp(name, "glibc") == 0 ||
        strcmp(name, "musl") == 0) {
        return 2U;
    }
    if (strcmp(name, "libstdc++6") == 0 ||
        strcmp(name, "libstdc++") == 0 ||
        res_starts_with(name, "libstdc++")) {
        return 3U;
    }
    if (strcmp(name, "zlib1g") == 0 ||
        strcmp(name, "zlib") == 0 ||
        strcmp(name, "zlib-ng-compat") == 0 ||
        strcmp(name, "libz1") == 0) {
        return 4U;
    }
    return 0xFFFFFFFFU;
}

static int res_is_script_interpreter_path(const char *name) {
    if (!name || name[0] != '/') return 0;
    if (strcmp(name, "/bin/sh") == 0 ||
        strcmp(name, "/usr/bin/sh") == 0 ||
        strcmp(name, "/bin/bash") == 0 ||
        strcmp(name, "/usr/bin/bash") == 0 ||
        strcmp(name, "/bin/dash") == 0 ||
        strcmp(name, "/usr/bin/env") == 0 ||
        strcmp(name, "/usr/bin/perl") == 0 ||
        strcmp(name, "/usr/bin/python") == 0 ||
        strcmp(name, "/usr/bin/python3") == 0 ||
        res_starts_with(name, "/usr/bin/python3.")) {
        return 1;
    }
    return 0;
}

static int res_is_minimal_pruned(const char *name, uint32_t *out_reason) {
    static const char *const k_exact_bloat[] = {
        "debconf", "debconf-2.0", "cdebconf", "ucf", "dpkg", "apt", "apt-utils",
        "perl", "perl-base", "systemd", "systemd-sysv", "init-system-helpers",
        "sysvinit-utils", "udev", "dbus", "dbus-daemon", "dbus-broker",
        "polkitd", "policykit-1", "man-db", "info", "texinfo", "groff",
        "groff-base", "locales", "locales-all", "gcc", "g++", "make", "cmake",
        "autoconf", "automake", "binutils", "pkg-config", "pkgconf",
        "adduser", "passwd", "login", "shadow", "shadow-utils",
        "sensible-utils", "mime-support", "media-types", "desktop-file-utils",
        "shared-mime-info", "wpasupplicant", "snapd", "flatpak", "cron",
        "logrotate", "rsyslog", "gnupg", "gpgv", "dirmngr", "bash-completion",
        "zsh", "fish", "nano", "less", "procps", "psmisc", "lsof", "strace",
        "gdb", "whiptail", "dialog", "install-info", "update-alternatives",
        "chkconfig", "alternatives", "coreutils-single"
    };
    static const char *const k_prefix_bloat[] = {
        "perl-modules", "python3", "python2", "ruby", "nodejs", "php",
        "openjdk-", "default-jre", "ca-certificates-java", "systemd-",
        "sysvinit-", "openrc", "dbus-", "polkit-", "manpages", "doc-",
        "clang-", "llvm-", "xdg-", "fontconfig", "fonts-", "x11-", "libx11",
        "gtk", "qt5-", "qt6-", "wayland", "pulseaudio", "pipewire", "alsa-",
        "cups", "avahi", "network-manager", "vim", "emacs", "gnupg", "gpgv",
        "groff-", "newt", "cron-"
    };
    static const char *const k_suffix_bloat[] = {
        "-doc", "-docs", "-man", "-dev", "-devel", "-dbg", "-debuginfo",
        "-headers", "-locale", "-locales", "-l10n", "-i18n"
    };
    size_t i;

    if (out_reason) *out_reason = UTILITY_RREASON_NONE;
    if (!name || name[0] == '\0') return 0;

    if (res_is_script_interpreter_path(name)) {
        if (out_reason) *out_reason = UTILITY_RREASON_POLICY_SCRIPT;
        return 1;
    }

    /* Core runtime floor is NEVER pruned */
    if (res_stage0_rank(name) != 0xFFFFFFFFU) {
        return 0;
    }

    for (i = 0U; i < sizeof(k_exact_bloat) / sizeof(k_exact_bloat[0]); i++) {
        if (strcmp(name, k_exact_bloat[i]) == 0) {
            if (out_reason) *out_reason = UTILITY_RREASON_POLICY_BLOAT;
            return 1;
        }
    }
    for (i = 0U; i < sizeof(k_prefix_bloat) / sizeof(k_prefix_bloat[0]); i++) {
        if (res_starts_with(name, k_prefix_bloat[i])) {
            if (out_reason) *out_reason = UTILITY_RREASON_POLICY_BLOAT;
            return 1;
        }
    }
    for (i = 0U; i < sizeof(k_suffix_bloat) / sizeof(k_suffix_bloat[0]); i++) {
        if (res_ends_with(name, k_suffix_bloat[i])) {
            if (out_reason) *out_reason = UTILITY_RREASON_POLICY_BLOAT;
            return 1;
        }
    }
    return 0;
}

/* ============================================================================
 * 3. Tri-Distro Pure-ASCII Dependency Expression Parser
 * ========================================================================== */

typedef struct {
    char name[UTILITY_PKG_NAME_MAX];
    char op[8];
    char ver[UTILITY_PKG_VER_MAX];
} res_dep_alt_t;

#define RES_MAX_ALTS 16U

typedef struct {
    res_dep_alt_t alts[RES_MAX_ALTS];
    size_t        alt_count;
    int           is_rich_dep;
    char          raw_expr[128];
} res_dep_clause_t;

static void res_parse_single_alt(
    utility_distro_id_t distro,
    const char *seg,
    size_t seg_len,
    res_dep_alt_t *out
) {
    const char *s = seg;
    const char *e = seg + seg_len;
    const char *p;

    memset(out, 0, sizeof(*out));
    while (s < e && res_is_space((unsigned char)*s)) s++;
    while (e > s && res_is_space((unsigned char)e[-1])) e--;
    if (s >= e) return;

    if (distro == UTILITY_DISTRO_ARCH) {
        /* Arch %DEPENDS%: check 2-char operators strictly BEFORE 1-char */
        p = s;
        while (p < e) {
            if ((p + 1 < e) &&
                ((p[0] == '>' && p[1] == '=') || (p[0] == '<' && p[1] == '='))) {
                const char *ne = p;
                const char *vs = p + 2;
                while (ne > s && res_is_space((unsigned char)ne[-1])) ne--;
                while (vs < e && res_is_space((unsigned char)*vs)) vs++;
                res_copy_slice(out->name, sizeof(out->name), s, (size_t)(ne - s));
                res_copy_slice(out->op, sizeof(out->op), p, 2U);
                res_copy_slice(out->ver, sizeof(out->ver), vs, (size_t)(e - vs));
                return;
            }
            if (*p == '>' || *p == '<' || *p == '=') {
                const char *ne = p;
                const char *vs = p + 1;
                while (ne > s && res_is_space((unsigned char)ne[-1])) ne--;
                while (vs < e && res_is_space((unsigned char)*vs)) vs++;
                res_copy_slice(out->name, sizeof(out->name), s, (size_t)(ne - s));
                res_copy_slice(out->op, sizeof(out->op), p, 1U);
                res_copy_slice(out->ver, sizeof(out->ver), vs, (size_t)(e - vs));
                return;
            }
            p++;
        }
        res_copy_slice(out->name, sizeof(out->name), s, (size_t)(e - s));
        return;
    }

    if (distro == UTILITY_DISTRO_FEDORA) {
        /* RPM canonical format from primary.xml: "name op ver" (preserve soname parens) */
        p = s;
        while (p < e) {
            if (*p == ' ') {
                const char *q = p;
                while (q < e && *q == ' ') q++;
                if (q < e && (*q == '=' || *q == '>' || *q == '<')) {
                    const char *op_start = q;
                    const char *op_end = q;
                    const char *vs;
                    if ((q + 1 < e) &&
                        ((q[0] == '>' && q[1] == '=') ||
                         (q[0] == '<' && q[1] == '=') ||
                         (q[0] == '=' && q[1] == '='))) {
                        op_end = q + 2;
                    } else {
                        op_end = q + 1;
                    }
                    vs = op_end;
                    while (vs < e && res_is_space((unsigned char)*vs)) vs++;
                    res_copy_slice(out->name, sizeof(out->name), s, (size_t)(p - s));
                    res_copy_slice(out->op, sizeof(out->op), op_start, (size_t)(op_end - op_start));
                    res_copy_slice(out->ver, sizeof(out->ver), vs, (size_t)(e - vs));
                    return;
                }
            }
            p++;
        }
        res_copy_slice(out->name, sizeof(out->name), s, (size_t)(e - s));
        return;
    }

    /* Debian format: "name[:arch] [(op ver)]" */
    p = s;
    while (p < e && !res_is_space((unsigned char)*p) && *p != '(') {
        p++;
    }
    {
        const char *ne = p;
        const char *colon = s;
        while (colon < ne && *colon != ':') {
            colon++;
        }
        if (colon < ne) {
            ne = colon;
        }
        res_copy_slice(out->name, sizeof(out->name), s, (size_t)(ne - s));
    }

    while (p < e && res_is_space((unsigned char)*p)) p++;
    if (p < e && *p == '(') {
        const char *in_s = p + 1;
        const char *in_e = e;
        const char *op_s;
        const char *op_e;
        const char *vs;
        while (in_e > in_s && in_e[-1] != ')') in_e--;
        if (in_e > in_s && in_e[-1] == ')') in_e--;
        while (in_s < in_e && res_is_space((unsigned char)*in_s)) in_s++;
        while (in_e > in_s && res_is_space((unsigned char)in_e[-1])) in_e--;
        op_s = in_s;
        op_e = op_s;
        while (op_e < in_e && (*op_e == '<' || *op_e == '>' || *op_e == '=')) {
            op_e++;
        }
        vs = op_e;
        while (vs < in_e && res_is_space((unsigned char)*vs)) vs++;
        if (op_e > op_s && vs < in_e) {
            res_copy_slice(out->op, sizeof(out->op), op_s, (size_t)(op_e - op_s));
            res_copy_slice(out->ver, sizeof(out->ver), vs, (size_t)(in_e - vs));
        }
    }
}

static void res_parse_clause(
    utility_distro_id_t distro,
    const char *clause,
    size_t clause_len,
    res_dep_clause_t *out
) {
    const char *s = clause;
    const char *e = clause + clause_len;
    const char *cur;

    memset(out, 0, sizeof(*out));
    while (s < e && res_is_space((unsigned char)*s)) s++;
    while (e > s && res_is_space((unsigned char)e[-1])) e--;
    if (s >= e) return;

    res_copy_slice(out->raw_expr, sizeof(out->raw_expr), s, (size_t)(e - s));

    /* RPM boolean rich dependency: e.g. "(foo >= 1.0 or bar)" */
    if (distro == UTILITY_DISTRO_FEDORA && *s == '(') {
        out->is_rich_dep = 1;
        return;
    }

    cur = s;
    while (cur < e && out->alt_count < RES_MAX_ALTS) {
        const char *bar = cur;
        int paren_depth = 0;
        while (bar < e) {
            if (*bar == '(') paren_depth++;
            else if (*bar == ')' && paren_depth > 0) paren_depth--;
            else if (*bar == '|' && paren_depth == 0) break;
            bar++;
        }
        res_parse_single_alt(distro, cur, (size_t)(bar - cur), &out->alts[out->alt_count]);
        if (out->alts[out->alt_count].name[0] != '\0') {
            out->alt_count++;
        }
        if (bar < e && *bar == '|') {
            cur = bar + 1;
        } else {
            break;
        }
    }
}

/* ============================================================================
 * 4. Iterative Bounded DFS Resolver Engine (Heap Context; Stack-Safe)
 * ========================================================================== */

#define RES_NODE_UNVISITED 0U
#define RES_NODE_VISITING  1U
#define RES_NODE_VISITED   2U

typedef struct {
    char     name[UTILITY_PKG_NAME_MAX];
    char     version[UTILITY_PKG_VER_MAX];
    char     arch[UTILITY_PKG_ARCH_MAX];
    uint32_t state;
    uint32_t kind;
    uint32_t stage;
    uint32_t stage0_rank;
    uint32_t depth;
    uint32_t finish_order;
    uint32_t cli_order;
    int      is_target;
    int      is_installed;
    int      is_essential;
} res_node_t;

typedef struct {
    size_t      node_idx;
    const char *deps_ptr;
    size_t      deps_len;
    size_t      cursor;
    uint32_t    depth;
} res_dfs_frame_t;

typedef struct {
    const utility_tri_cfg_t *cfg;
    utility_repo_paths_t     paths;
    utility_distro_id_t      distro;
    utility_resolver_opts_t  opts;
    utility_pkgdeps_store_t  store;
    int                      store_open;
    res_node_t               nodes[UTILITY_RESOLVER_MAX_NODES];
    size_t                   node_count;
    res_dfs_frame_t          frames[UTILITY_RESOLVER_HARD_MAX_DEPTH + 4U];
    size_t                   frame_top;
    uint32_t                 finish_clock;
    utility_resolve_plan_t  *plan;
    utility_error_t          fatal_err;
} res_ctx_t;

static int res_find_node(const res_ctx_t *ctx, const char *name) {
    size_t i;
    for (i = 0U; i < ctx->node_count; i++) {
        if (strcmp(ctx->nodes[i].name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static int res_plan_push_edge(
    utility_resolve_plan_t *plan,
    const char *name,
    const char *version,
    const char *via_virtual,
    const char *constraint,
    uint32_t depth,
    uint32_t status,
    uint32_t reason,
    uint32_t stage
) {
    utility_resolve_edge_t *ed;
    if (plan->tree_count >= UTILITY_RESOLVER_MAX_EDGES) {
        return 0;
    }
    if (plan->tree_count == plan->tree_cap) {
        size_t ncap = (plan->tree_cap == 0U) ? 64U : (plan->tree_cap * 2U);
        utility_resolve_edge_t *ne;
        if (ncap > UTILITY_RESOLVER_MAX_EDGES) {
            ncap = UTILITY_RESOLVER_MAX_EDGES;
        }
        ne = (utility_resolve_edge_t *)realloc(
            plan->tree_edges, ncap * sizeof(utility_resolve_edge_t)
        );
        if (!ne) {
            return -1;
        }
        plan->tree_edges = ne;
        plan->tree_cap = ncap;
    }
    ed = &plan->tree_edges[plan->tree_count++];
    memset(ed, 0, sizeof(*ed));
    res_copy_str(ed->name, sizeof(ed->name), name);
    res_copy_str(ed->version, sizeof(ed->version), version ? version : "");
    res_copy_str(ed->via_virtual, sizeof(ed->via_virtual), via_virtual ? via_virtual : "");
    res_copy_str(ed->constraint, sizeof(ed->constraint), constraint ? constraint : "");
    ed->depth = depth;
    ed->status = status;
    ed->reason = reason;
    ed->stage = stage;
    return 0;
}

static int res_check_version_ok(
    utility_distro_id_t distro,
    const char *cand_ver,
    const char *op,
    const char *req_ver
) {
    int sat = 0;
    if (!op || op[0] == '\0' || !req_ver || req_ver[0] == '\0') {
        return 1;
    }
    if (!cand_ver || cand_ver[0] == '\0') {
        return 0;
    }
    if (utility_tri_pkg_dep_satisfies(distro, cand_ver, op, req_ver, &sat) != UTILITY_SUCCESS) {
        return 0;
    }
    return sat;
}

static void res_format_constraint(char *dst, size_t dst_sz, const char *op, const char *ver) {
    size_t pos = 0U;
    size_t olen;
    size_t vlen;
    if (!dst || dst_sz == 0U) return;
    dst[0] = '\0';
    if (!op || op[0] == '\0' || !ver || ver[0] == '\0') return;
    olen = strlen(op);
    vlen = strlen(ver);
    if (olen + 1U + vlen + 1U > dst_sz) {
        return;
    }
    memcpy(dst + pos, op, olen);
    pos += olen;
    dst[pos++] = ' ';
    memcpy(dst + pos, ver, vlen);
    pos += vlen;
    dst[pos] = '\0';
}

typedef struct {
    int                  found;
    int                  is_installed;
    int                  via_provide;
    int                  version_mismatch;
    int                  score;
    char                 pkg_name[UTILITY_PKG_NAME_MAX];
    char                 pkg_ver[UTILITY_PKG_VER_MAX];
    char                 pkg_arch[UTILITY_PKG_ARCH_MAX];
    char                 virtual_name[UTILITY_PKG_NAME_MAX];
    char                 constraint[64];
} res_pick_t;

static int res_score_candidate(
    const res_ctx_t *ctx,
    const char *pkg_name,
    int is_installed
) {
    int score = 0;
    int existing = res_find_node(ctx, pkg_name);
    uint32_t dummy_reason = 0U;

    if (is_installed) {
        score += 4000;
    }
    if (existing >= 0) {
        score += 2000;
    }
    if (!res_is_minimal_pruned(pkg_name, &dummy_reason)) {
        score += 1000;
    }
    if (res_stage0_rank(pkg_name) != 0xFFFFFFFFU) {
        score += 500;
    }
    return score;
}

static int res_pick_better(const res_pick_t *cand, const res_pick_t *best) {
    if (!cand->found) return 0;
    if (!best->found) return 1;
    if (cand->score != best->score) {
        return (cand->score > best->score) ? 1 : 0;
    }
    if (strlen(cand->pkg_name) != strlen(best->pkg_name)) {
        return (strlen(cand->pkg_name) < strlen(best->pkg_name)) ? 1 : 0;
    }
    return (res_ucmp(cand->pkg_name, best->pkg_name) < 0) ? 1 : 0;
}

/*
 * Evaluate a single alternative (concrete package OR full [lower, upper)
 * Provides range scan) with strict version-constraint verification.
 */
static void res_eval_alternative(
    res_ctx_t *ctx,
    const res_dep_alt_t *alt,
    res_pick_t *out_best
) {
    utility_installed_record_t inst;
    utility_pkg_record_t rec;
    res_pick_t cand;
    size_t lo = 0U;
    size_t hi = 0U;
    size_t i;

    memset(out_best, 0, sizeof(*out_best));
    if (!alt || alt->name[0] == '\0') {
        return;
    }

    /* 1. Concrete installed check */
    if (ctx->opts.skip_installed &&
        utility_installed_pkg_lookup(ctx->paths.installed_pkg_bin, alt->name, &inst) == UTILITY_SUCCESS) {
        if (res_check_version_ok(ctx->distro, inst.version, alt->op, alt->ver)) {
            memset(&cand, 0, sizeof(cand));
            cand.found = 1;
            cand.is_installed = 1;
            cand.score = res_score_candidate(ctx, inst.name, 1) + 100;
            res_copy_str(cand.pkg_name, sizeof(cand.pkg_name), inst.name);
            res_copy_str(cand.pkg_ver, sizeof(cand.pkg_ver), inst.version);
            res_copy_str(cand.pkg_arch, sizeof(cand.pkg_arch), inst.arch);
            res_format_constraint(cand.constraint, sizeof(cand.constraint), alt->op, alt->ver);
            *out_best = cand;
            return;
        }
        out_best->version_mismatch = 1;
    }

    /* 2. Concrete repo package check */
    if (utility_pkginfo_lookup(ctx->paths.pkginfo_bin, alt->name, &rec) == UTILITY_SUCCESS) {
        if (res_check_version_ok(ctx->distro, rec.version, alt->op, alt->ver)) {
            memset(&cand, 0, sizeof(cand));
            cand.found = 1;
            cand.is_installed = 0;
            cand.score = res_score_candidate(ctx, rec.name, 0) + 50;
            res_copy_str(cand.pkg_name, sizeof(cand.pkg_name), rec.name);
            res_copy_str(cand.pkg_ver, sizeof(cand.pkg_ver), rec.version);
            res_copy_str(cand.pkg_arch, sizeof(cand.pkg_arch), rec.arch);
            res_format_constraint(cand.constraint, sizeof(cand.constraint), alt->op, alt->ver);
            if (res_pick_better(&cand, out_best)) {
                *out_best = cand;
            }
        } else {
            out_best->version_mismatch = 1;
        }
    }

    /* 3. Full [lower, upper) Provides range scan across ALL concrete providers */
    if (ctx->store_open &&
        utility_pkgdeps_find_provides_range(&ctx->store, alt->name, &lo, &hi) == UTILITY_SUCCESS) {
        for (i = lo; i < hi; i++) {
            const char *pname = NULL;
            size_t plen = 0U;
            const char *pver = NULL;
            size_t pvlen = 0U;
            int p_inst = 0;
            const char *eff_ver = NULL;

            if (utility_pkgdeps_get_provide(&ctx->store, i, &pname, &plen, &pver, &pvlen) != UTILITY_SUCCESS) {
                continue;
            }
            if (!pname || plen == 0U) {
                continue;
            }

            memset(&cand, 0, sizeof(cand));
            if (ctx->opts.skip_installed &&
                utility_installed_pkg_lookup(ctx->paths.installed_pkg_bin, pname, &inst) == UTILITY_SUCCESS) {
                p_inst = 1;
                res_copy_str(cand.pkg_name, sizeof(cand.pkg_name), inst.name);
                res_copy_str(cand.pkg_ver, sizeof(cand.pkg_ver), inst.version);
                res_copy_str(cand.pkg_arch, sizeof(cand.pkg_arch), inst.arch);
                eff_ver = (pvlen > 0U && pver && pver[0] != '\0') ? pver : inst.version;
            } else if (utility_pkginfo_lookup(ctx->paths.pkginfo_bin, pname, &rec) == UTILITY_SUCCESS) {
                p_inst = 0;
                res_copy_str(cand.pkg_name, sizeof(cand.pkg_name), rec.name);
                res_copy_str(cand.pkg_ver, sizeof(cand.pkg_ver), rec.version);
                res_copy_str(cand.pkg_arch, sizeof(cand.pkg_arch), rec.arch);
                eff_ver = (pvlen > 0U && pver && pver[0] != '\0') ? pver : rec.version;
            } else {
                continue;
            }

            if (!res_check_version_ok(ctx->distro, eff_ver, alt->op, alt->ver)) {
                out_best->version_mismatch = 1;
                continue;
            }

            cand.found = 1;
            cand.is_installed = p_inst;
            cand.via_provide = 1;
            cand.score = res_score_candidate(ctx, cand.pkg_name, p_inst);
            res_copy_str(cand.virtual_name, sizeof(cand.virtual_name), alt->name);
            res_format_constraint(cand.constraint, sizeof(cand.constraint), alt->op, alt->ver);
            if (res_pick_better(&cand, out_best)) {
                *out_best = cand;
            }
        }
    }
}

static uint32_t res_classify_stage(const res_node_t *node) {
    if (node->is_target) {
        return UTILITY_RSTAGE_TARGETS;
    }
    if (node->stage0_rank != 0xFFFFFFFFU || node->is_essential) {
        return UTILITY_RSTAGE_CORE;
    }
    return UTILITY_RSTAGE_LIBS;
}

static uint32_t res_classify_kind(const res_node_t *node) {
    if (node->is_target) {
        return UTILITY_RNODE_TARGET;
    }
    if (node->stage == UTILITY_RSTAGE_CORE) {
        return UTILITY_RNODE_CORE;
    }
    if (res_starts_with(node->name, "lib")) {
        return UTILITY_RNODE_LIB;
    }
    return UTILITY_RNODE_DATA;
}

static int res_push_dfs_node(
    res_ctx_t *ctx,
    const char *pkg_name,
    const char *pkg_ver,
    const char *pkg_arch,
    const char *via_virtual,
    const char *constraint,
    uint32_t depth,
    int is_target,
    uint32_t cli_order
) {
    int existing = res_find_node(ctx, pkg_name);
    res_node_t *node;
    const char *deps_ptr = NULL;
    size_t deps_len = 0U;
    uint32_t dep_flags = 0U;
    size_t nidx;

    if (existing >= 0) {
        node = &ctx->nodes[existing];
        if (is_target) {
            node->is_target = 1;
            node->stage = UTILITY_RSTAGE_TARGETS;
            node->kind = UTILITY_RNODE_TARGET;
        }
        if (node->state == RES_NODE_VISITING) {
            ctx->plan->cycle_count++;
            return res_plan_push_edge(
                ctx->plan, node->name, node->version, via_virtual, constraint,
                depth, UTILITY_RNODE_CYCLE, UTILITY_RREASON_NONE, node->stage
            );
        }
        ctx->plan->seen_count++;
        return res_plan_push_edge(
            ctx->plan, node->name, node->version, via_virtual, constraint,
            depth, UTILITY_RNODE_SEEN, UTILITY_RREASON_NONE, node->stage
        );
    }

    if (ctx->node_count >= UTILITY_RESOLVER_MAX_NODES) {
        ctx->fatal_err = UTILITY_ERROR_SIZE_LIMIT;
        return -1;
    }
    if (depth > ctx->opts.max_depth) {
        ctx->plan->pruned_count++;
        if (ctx->opts.show_pruned) {
            return res_plan_push_edge(
                ctx->plan, pkg_name, pkg_ver, via_virtual, constraint,
                depth, UTILITY_RNODE_PRUNED, UTILITY_RREASON_DEPTH_LIMIT, UTILITY_RSTAGE_LIBS
            );
        }
        return 0;
    }

    if (ctx->store_open) {
        (void)utility_pkgdeps_find_deps(&ctx->store, pkg_name, &deps_ptr, &deps_len, &dep_flags);
    }

    nidx = ctx->node_count++;
    node = &ctx->nodes[nidx];
    memset(node, 0, sizeof(*node));
    res_copy_str(node->name, sizeof(node->name), pkg_name);
    res_copy_str(node->version, sizeof(node->version), pkg_ver);
    res_copy_str(node->arch, sizeof(node->arch), pkg_arch);
    node->state = RES_NODE_VISITING;
    node->is_target = is_target;
    node->cli_order = cli_order;
    node->depth = depth;
    node->stage0_rank = res_stage0_rank(pkg_name);
    node->is_essential = ((dep_flags & UTILITY_PKGDEP_FLAG_ESSENTIAL) != 0U) ? 1 : 0;
    if (node->is_essential && node->stage0_rank == 0xFFFFFFFFU) {
        node->stage0_rank = 5U;
    }
    node->stage = res_classify_stage(node);
    node->kind = res_classify_kind(node);

    if (res_plan_push_edge(
            ctx->plan, node->name, node->version, via_virtual, constraint,
            depth, node->kind, UTILITY_RREASON_NONE, node->stage) != 0) {
        ctx->fatal_err = UTILITY_ERROR_MEMORY_ALLOCATION;
        return -1;
    }

    /* Push iterative DFS frame (zero C-stack recursion) */
    if (ctx->frame_top >= (UTILITY_RESOLVER_HARD_MAX_DEPTH + 4U)) {
        node->state = RES_NODE_VISITED;
        node->finish_order = ++ctx->finish_clock;
        return 0;
    }
    ctx->frames[ctx->frame_top].node_idx = nidx;
    ctx->frames[ctx->frame_top].deps_ptr = (ctx->opts.mode == UTILITY_RESOLVE_MODE_NONE) ? NULL : deps_ptr;
    ctx->frames[ctx->frame_top].deps_len = (ctx->opts.mode == UTILITY_RESOLVE_MODE_NONE) ? 0U : deps_len;
    ctx->frames[ctx->frame_top].cursor = 0U;
    ctx->frames[ctx->frame_top].depth = depth;
    ctx->frame_top++;
    return 0;
}

static void res_run_iterative_dfs(res_ctx_t *ctx) {
    while (ctx->frame_top > 0U && ctx->fatal_err == UTILITY_SUCCESS) {
        res_dfs_frame_t *fr = &ctx->frames[ctx->frame_top - 1U];

        if (!fr->deps_ptr || fr->cursor >= fr->deps_len) {
            ctx->nodes[fr->node_idx].state = RES_NODE_VISITED;
            ctx->nodes[fr->node_idx].finish_order = ++ctx->finish_clock;
            ctx->frame_top--;
            continue;
        }

        /* Extract next 0x1F-delimited dependency clause */
        {
            const char *seg_start = fr->deps_ptr + fr->cursor;
            size_t rem = fr->deps_len - fr->cursor;
            size_t seg_len = 0U;
            res_dep_clause_t clause;
            uint32_t child_depth = fr->depth + 1U;

            while (seg_len < rem && seg_start[seg_len] != UTILITY_PKGDEPS_DELIM) {
                seg_len++;
            }
            fr->cursor += seg_len;
            if (fr->cursor < fr->deps_len && fr->deps_ptr[fr->cursor] == UTILITY_PKGDEPS_DELIM) {
                fr->cursor++;
            }

            res_parse_clause(ctx->distro, seg_start, seg_len, &clause);
            if (clause.is_rich_dep) {
                ctx->plan->pruned_count++;
                if (ctx->opts.show_pruned) {
                    if (res_plan_push_edge(
                            ctx->plan, clause.raw_expr, "", "", "",
                            child_depth, UTILITY_RNODE_PRUNED, UTILITY_RREASON_RICH_DEP,
                            UTILITY_RSTAGE_LIBS) != 0) {
                        ctx->fatal_err = UTILITY_ERROR_MEMORY_ALLOCATION;
                        return;
                    }
                }
                continue;
            }
            if (clause.alt_count == 0U) {
                continue;
            }

            /*
             * Strict precedence per locked design:
             *   1) Evaluate all alternatives for concrete / Provides matches
             *      (with version-constraint verification).
             *   2) If best match is [INSTALLED], short-circuit BEFORE pruning.
             *   3) In MINIMAL mode, check prune policy BEFORE recursing (NEVER
             *      recurse into [PRUNED] nodes).
             */
            {
                res_pick_t best;
                int any_ver_mismatch = 0;
                size_t a;
                memset(&best, 0, sizeof(best));

                for (a = 0U; a < clause.alt_count; a++) {
                    res_pick_t cand;
                    res_eval_alternative(ctx, &clause.alts[a], &cand);
                    if (cand.version_mismatch) {
                        any_ver_mismatch = 1;
                    }
                    if (cand.found && res_pick_better(&cand, &best)) {
                        best = cand;
                    }
                }

                if (best.found) {
                    /* Precedence Step 2: [INSTALLED] short-circuits before pruning */
                    if (best.is_installed) {
                        ctx->plan->installed_count++;
                        if (res_plan_push_edge(
                                ctx->plan, best.pkg_name, best.pkg_ver,
                                best.via_provide ? best.virtual_name : "",
                                best.constraint, child_depth,
                                UTILITY_RNODE_INSTALLED, UTILITY_RREASON_NONE,
                                UTILITY_RSTAGE_LIBS) != 0) {
                            ctx->fatal_err = UTILITY_ERROR_MEMORY_ALLOCATION;
                            return;
                        }
                        continue;
                    }

                    /* Precedence Step 3: MINIMAL mode prune check (NEVER recurse into pruned) */
                    if (ctx->opts.mode == UTILITY_RESOLVE_MODE_MINIMAL) {
                        uint32_t prune_reason = UTILITY_RREASON_NONE;
                        int existing = res_find_node(ctx, best.pkg_name);
                        int is_cli_target = (existing >= 0 && ctx->nodes[existing].is_target) ? 1 : 0;
                        if (!is_cli_target &&
                            (res_is_minimal_pruned(best.pkg_name, &prune_reason) ||
                             (best.via_provide && res_is_minimal_pruned(best.virtual_name, &prune_reason)))) {
                            ctx->plan->pruned_count++;
                            if (ctx->opts.show_pruned) {
                                if (res_plan_push_edge(
                                        ctx->plan, best.pkg_name, best.pkg_ver,
                                        best.via_provide ? best.virtual_name : "",
                                        best.constraint, child_depth,
                                        UTILITY_RNODE_PRUNED, prune_reason,
                                        UTILITY_RSTAGE_LIBS) != 0) {
                                    ctx->fatal_err = UTILITY_ERROR_MEMORY_ALLOCATION;
                                    return;
                                }
                            }
                            continue;
                        }
                    }

                    /* Normal resolution: push concrete node onto iterative DFS stack */
                    if (res_push_dfs_node(
                            ctx, best.pkg_name, best.pkg_ver, best.pkg_arch,
                            best.via_provide ? best.virtual_name : "",
                            best.constraint, child_depth, 0, 0xFFFFFFFFU) != 0) {
                        if (ctx->fatal_err == UTILITY_SUCCESS) {
                            ctx->fatal_err = UTILITY_ERROR_MEMORY_ALLOCATION;
                        }
                        return;
                    }
                } else {
                    /* No indexed candidate satisfied this clause: check MINIMAL prune first */
                    const char *primary_name = clause.alts[0].name;
                    char cbuf[64];
                    uint32_t prune_reason = UTILITY_RREASON_NONE;
                    res_format_constraint(cbuf, sizeof(cbuf), clause.alts[0].op, clause.alts[0].ver);

                    if (ctx->opts.mode == UTILITY_RESOLVE_MODE_MINIMAL &&
                        res_is_minimal_pruned(primary_name, &prune_reason)) {
                        ctx->plan->pruned_count++;
                        if (ctx->opts.show_pruned) {
                            if (res_plan_push_edge(
                                    ctx->plan, primary_name, "", "", cbuf,
                                    child_depth, UTILITY_RNODE_PRUNED, prune_reason,
                                    UTILITY_RSTAGE_LIBS) != 0) {
                                ctx->fatal_err = UTILITY_ERROR_MEMORY_ALLOCATION;
                                return;
                            }
                        }
                        continue;
                    }

                    ctx->plan->unindexed_count++;
                    if (res_plan_push_edge(
                            ctx->plan, primary_name, "", "", cbuf,
                            child_depth, UTILITY_RNODE_UNINDEXED,
                            any_ver_mismatch ? UTILITY_RREASON_VERSION_FAIL : UTILITY_RREASON_NONE,
                            UTILITY_RSTAGE_LIBS) != 0) {
                        ctx->fatal_err = UTILITY_ERROR_MEMORY_ALLOCATION;
                        return;
                    }
                    if (ctx->opts.strict_deps) {
                        ctx->fatal_err = UTILITY_ERR_NOT_FOUND;
                        return;
                    }
                }
            }
        }
    }
}

typedef struct {
    const res_node_t *node;
} res_order_ref_t;

static int res_order_ref_cmp(const void *a, const void *b) {
    const res_node_t *na = ((const res_order_ref_t *)a)->node;
    const res_node_t *nb = ((const res_order_ref_t *)b)->node;

    if (na->stage != nb->stage) {
        return (na->stage < nb->stage) ? -1 : 1;
    }
    /* Stage 0: pinned deterministic core sub-priority (libgcc-s1 before libc6) */
    if (na->stage == UTILITY_RSTAGE_CORE) {
        if (na->stage0_rank != nb->stage0_rank) {
            return (na->stage0_rank < nb->stage0_rank) ? -1 : 1;
        }
        return res_ucmp(na->name, nb->name);
    }
    /* Stage 1 & 2: topological post-order (dependencies before dependents) */
    if (na->finish_order != nb->finish_order) {
        return (na->finish_order < nb->finish_order) ? -1 : 1;
    }
    if (na->cli_order != nb->cli_order) {
        return (na->cli_order < nb->cli_order) ? -1 : 1;
    }
    return res_ucmp(na->name, nb->name);
}

void utility_resolver_opts_init(utility_resolver_opts_t *opts) {
    if (!opts) return;
    memset(opts, 0, sizeof(*opts));
    opts->mode = UTILITY_RESOLVE_MODE_MINIMAL;
    opts->max_depth = UTILITY_RESOLVER_DEFAULT_DEPTH;
    opts->skip_installed = 1;
    opts->strict_deps = 0;
    opts->include_core_floor = 1;
    opts->show_pruned = 1;
}

void utility_resolver_plan_free(utility_resolve_plan_t *plan) {
    if (!plan) return;
    free(plan->install_order);
    free(plan->tree_edges);
    memset(plan, 0, sizeof(*plan));
}

utility_error_t utility_resolver_resolve(
    const utility_tri_cfg_t *cfg,
    utility_distro_id_t distro,
    const char *const *targets,
    size_t target_count,
    const utility_resolver_opts_t *opts,
    utility_resolve_plan_t *out_plan
) {
    res_ctx_t *ctx;
    uint32_t pi_count = 0xFFFFFFFFU;
    utility_error_t rc;
    size_t i;

    if (!cfg || !targets || target_count == 0U || !out_plan) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    memset(out_plan, 0, sizeof(*out_plan));

    ctx = (res_ctx_t *)calloc(1U, sizeof(res_ctx_t));
    if (!ctx) {
        return UTILITY_ERROR_MEMORY_ALLOCATION;
    }
    ctx->cfg = cfg;
    ctx->distro = distro;
    ctx->plan = out_plan;
    ctx->fatal_err = UTILITY_SUCCESS;

    if (opts) {
        ctx->opts = *opts;
    } else {
        utility_resolver_opts_init(&ctx->opts);
    }
    if (ctx->opts.max_depth == 0U) {
        ctx->opts.max_depth = UTILITY_RESOLVER_DEFAULT_DEPTH;
    }
    if (ctx->opts.max_depth > UTILITY_RESOLVER_HARD_MAX_DEPTH) {
        ctx->opts.max_depth = UTILITY_RESOLVER_HARD_MAX_DEPTH;
    }

    out_plan->distro_id = (uint32_t)distro;
    out_plan->mode = ctx->opts.mode;

    rc = utility_tri_cfg_resolve_paths(cfg, distro, &ctx->paths);
    if (rc != UTILITY_SUCCESS) {
        free(ctx);
        return rc;
    }

    /* Read pkginfo.bin count to validate pkgdeps.bin lockstep consistency */
    (void)res_read_pkginfo_count(ctx->paths.pkginfo_bin, &pi_count);
    if (ctx->opts.mode != UTILITY_RESOLVE_MODE_NONE) {
        rc = utility_pkgdeps_open(
            &ctx->store, ctx->paths.pkgdeps_bin, (uint32_t)distro, pi_count
        );
        if (rc == UTILITY_SUCCESS) {
            ctx->store_open = 1;
        } else if (rc == UTILITY_ERR_PROTOCOL || rc == UTILITY_ERR_TRUNCATED) {
            /* Fail closed on corrupt or mismatched pkgdeps.bin sidecar */
            free(ctx);
            return rc;
        }
        /* UTILITY_ERR_NOT_FOUND allows graceful fallback if user hasn't re-synced yet */
    }

    /* Seed each explicit CLI target (targets are NEVER pruned) */
    for (i = 0U; i < target_count; i++) {
        const char *tname = targets[i];
        utility_pkg_record_t rec;
        utility_installed_record_t inst;
        res_dep_alt_t alt;
        res_pick_t pick;

        if (!tname || tname[0] == '\0') {
            continue;
        }

        if (utility_pkginfo_lookup(ctx->paths.pkginfo_bin, tname, &rec) == UTILITY_SUCCESS) {
            if (res_push_dfs_node(ctx, rec.name, rec.version, rec.arch, "", "", 0U, 1, (uint32_t)i) != 0) {
                if (ctx->fatal_err == UTILITY_SUCCESS) {
                    ctx->fatal_err = UTILITY_ERROR_MEMORY_ALLOCATION;
                }
                break;
            }
            res_run_iterative_dfs(ctx);
            if (ctx->fatal_err != UTILITY_SUCCESS) {
                break;
            }
        } else {
            /* Try resolving CLI target via virtual Provides */
            memset(&alt, 0, sizeof(alt));
            res_copy_str(alt.name, sizeof(alt.name), tname);
            res_eval_alternative(ctx, &alt, &pick);
            if (pick.found) {
                if (res_push_dfs_node(
                        ctx, pick.pkg_name, pick.pkg_ver, pick.pkg_arch,
                        pick.via_provide ? pick.virtual_name : "",
                        "", 0U, 1, (uint32_t)i) != 0) {
                    if (ctx->fatal_err == UTILITY_SUCCESS) {
                        ctx->fatal_err = UTILITY_ERROR_MEMORY_ALLOCATION;
                    }
                    break;
                }
                res_run_iterative_dfs(ctx);
                if (ctx->fatal_err != UTILITY_SUCCESS) {
                    break;
                }
            } else if (utility_installed_pkg_lookup(ctx->paths.installed_pkg_bin, tname, &inst) == UTILITY_SUCCESS) {
                out_plan->installed_count++;
                (void)res_plan_push_edge(
                    out_plan, inst.name, inst.version, "", "",
                    0U, UTILITY_RNODE_INSTALLED, UTILITY_RREASON_NONE, UTILITY_RSTAGE_TARGETS
                );
            } else {
                out_plan->unindexed_count++;
                (void)res_plan_push_edge(
                    out_plan, tname, "", "", "",
                    0U, UTILITY_RNODE_UNINDEXED, UTILITY_RREASON_NONE, UTILITY_RSTAGE_TARGETS
                );
                ctx->fatal_err = UTILITY_ERR_NOT_FOUND;
                break;
            }
        }
    }

    if (ctx->fatal_err == UTILITY_SUCCESS && ctx->node_count > 0U) {
        res_order_ref_t *refs = (res_order_ref_t *)malloc(ctx->node_count * sizeof(res_order_ref_t));
        if (!refs) {
            ctx->fatal_err = UTILITY_ERROR_MEMORY_ALLOCATION;
        } else {
            out_plan->install_order = (utility_resolve_pkg_t *)malloc(
                ctx->node_count * sizeof(utility_resolve_pkg_t)
            );
            if (!out_plan->install_order) {
                free(refs);
                ctx->fatal_err = UTILITY_ERROR_MEMORY_ALLOCATION;
            } else {
                out_plan->install_cap = ctx->node_count;
                for (i = 0U; i < ctx->node_count; i++) {
                    refs[i].node = &ctx->nodes[i];
                }
                if (ctx->node_count > 1U) {
                    qsort(refs, ctx->node_count, sizeof(res_order_ref_t), res_order_ref_cmp);
                }
                for (i = 0U; i < ctx->node_count; i++) {
                    const res_node_t *n = refs[i].node;
                    utility_resolve_pkg_t *dst = &out_plan->install_order[out_plan->install_count++];
                    memset(dst, 0, sizeof(*dst));
                    res_copy_str(dst->name, sizeof(dst->name), n->name);
                    res_copy_str(dst->version, sizeof(dst->version), n->version);
                    res_copy_str(dst->arch, sizeof(dst->arch), n->arch);
                    dst->stage = n->stage;
                    dst->stage0_rank = n->stage0_rank;
                    dst->kind = n->kind;
                    dst->depth = n->depth;
                    if (n->stage == UTILITY_RSTAGE_CORE) out_plan->stage0_count++;
                    else if (n->stage == UTILITY_RSTAGE_LIBS) out_plan->stage1_count++;
                    else out_plan->stage2_count++;
                }
                free(refs);
            }
        }
    }

    rc = ctx->fatal_err;
    if (ctx->store_open) {
        utility_pkgdeps_close(&ctx->store);
    }
    free(ctx);

    if (rc != UTILITY_SUCCESS) {
        utility_resolver_plan_free(out_plan);
    }
    return rc;
}

/* ============================================================================
 * 5. White-Hat Output Renderers (Blue / Cyan / White / Gold / Silver, thin ->)
 * ========================================================================== */

static const char *res_distro_label(uint32_t distro_id) {
    if (distro_id == (uint32_t)UTILITY_DISTRO_FEDORA) return "rpm";
    if (distro_id == (uint32_t)UTILITY_DISTRO_ARCH)   return "arch";
    return "deb";
}

static const char *res_mode_label(uint32_t mode) {
    if (mode == UTILITY_RESOLVE_MODE_FULL) return "full";
    if (mode == UTILITY_RESOLVE_MODE_NONE) return "none";
    return "minimal";
}

static const char *res_prune_tag(uint32_t reason) {
    if (reason == UTILITY_RREASON_POLICY_SCRIPT) return "[PRUNED: policy/script]";
    if (reason == UTILITY_RREASON_RICH_DEP)      return "[PRUNED: rich-dep]";
    if (reason == UTILITY_RREASON_DEPTH_LIMIT)   return "[PRUNED: max-depth]";
    return "[PRUNED: policy]";
}

void utility_resolver_print_tree(
    const utility_ui_theme_t *theme,
    const utility_resolve_plan_t *plan,
    FILE *out
) {
    utility_ui_theme_t local_theme;
    const utility_ui_theme_t *t;
    int ansi;
    const char *c_blue;
    const char *c_cyan;
    const char *c_white;
    const char *c_gold;
    const char *c_silver;
    const char *c_reset;
    size_t i;

    if (!plan || !out) return;
    if (theme) {
        t = theme;
    } else {
        utility_ui_theme_arch_utils(&local_theme);
        t = &local_theme;
    }

    ansi     = utility_ui_use_color(out);
    c_blue   = (ansi && t->color_primary) ? t->color_primary : "";
    c_cyan   = (ansi && t->color_accent)  ? t->color_accent  : "";
    c_white  = (ansi && t->color_text)    ? t->color_text    : "";
    c_gold   = (ansi && t->color_gold)    ? t->color_gold    : "";
    c_silver = (ansi && t->color_silver)  ? t->color_silver  : "";
    c_reset  = (ansi && t->color_reset)   ? t->color_reset   : "";

    fprintf(
        out,
        "%s%s%s %sresolve-tree%s (%s%s%s, mode=%s%s%s)\n",
        c_blue, t->banner_prefix ? t->banner_prefix : "[arch-utils]", c_reset,
        c_white, c_reset,
        c_cyan, res_distro_label(plan->distro_id), c_reset,
        c_gold, res_mode_label(plan->mode), c_reset
    );

    for (i = 0U; i < plan->tree_count; i++) {
        const utility_resolve_edge_t *ed = &plan->tree_edges[i];
        uint32_t d;

        if (ed->depth == 0U) {
            fprintf(out, "  %s%s%s", c_white, ed->name, c_reset);
            if (ed->version[0] != '\0') {
                fprintf(out, " %s(%s)%s", c_silver, ed->version, c_reset);
            }
            if (ed->via_virtual[0] != '\0') {
                fprintf(out, " %s[provides: %s]%s", c_cyan, ed->via_virtual, c_reset);
            }
            if (ed->status == UTILITY_RNODE_INSTALLED) {
                fprintf(out, " %s[INSTALLED]%s", c_cyan, c_reset);
            } else if (ed->status == UTILITY_RNODE_UNINDEXED) {
                fprintf(out, " %s[UNINDEXED]%s", c_gold, c_reset);
            } else {
                fprintf(out, " %s[TARGET]%s", c_blue, c_reset);
            }
            fprintf(out, "\n");
            continue;
        }

        fprintf(out, "  ");
        for (d = 1U; d < ed->depth; d++) {
            fprintf(out, "   ");
        }

        if (ed->status == UTILITY_RNODE_PRUNED) {
            fprintf(out, "%sx>%s %s%s%s", c_silver, c_reset, c_silver, ed->name, c_reset);
            if (ed->constraint[0] != '\0') {
                fprintf(out, " %s(%s)%s", c_silver, ed->constraint, c_reset);
            }
            fprintf(out, " %s%s%s\n", c_silver, res_prune_tag(ed->reason), c_reset);
            continue;
        }

        fprintf(out, "%s->%s ", c_cyan, c_reset);

        if (ed->status == UTILITY_RNODE_CORE) {
            fprintf(out, "%s%s%s", c_gold, ed->name, c_reset);
        } else if (ed->status == UTILITY_RNODE_INSTALLED || ed->status == UTILITY_RNODE_SEEN) {
            fprintf(out, "%s%s%s", c_silver, ed->name, c_reset);
        } else if (ed->status == UTILITY_RNODE_CYCLE || ed->status == UTILITY_RNODE_UNINDEXED) {
            fprintf(out, "%s%s%s", c_gold, ed->name, c_reset);
        } else {
            fprintf(out, "%s%s%s", c_white, ed->name, c_reset);
        }

        if (ed->version[0] != '\0') {
            fprintf(out, " %s(%s)%s", c_silver, ed->version, c_reset);
        } else if (ed->constraint[0] != '\0') {
            fprintf(out, " %s(%s)%s", c_silver, ed->constraint, c_reset);
        }

        if (ed->via_virtual[0] != '\0') {
            fprintf(out, " %s[provides: %s]%s", c_cyan, ed->via_virtual, c_reset);
        }

        if (ed->status == UTILITY_RNODE_CORE) {
            fprintf(out, " %s[CORE]%s", c_gold, c_reset);
        } else if (ed->status == UTILITY_RNODE_LIB) {
            fprintf(out, " %s[LIB]%s", c_cyan, c_reset);
        } else if (ed->status == UTILITY_RNODE_DATA) {
            fprintf(out, " %s[DATA]%s", c_silver, c_reset);
        } else if (ed->status == UTILITY_RNODE_INSTALLED) {
            fprintf(out, " %s[INSTALLED]%s", c_cyan, c_reset);
        } else if (ed->status == UTILITY_RNODE_SEEN) {
            fprintf(out, " %s[SEEN]%s", c_silver, c_reset);
        } else if (ed->status == UTILITY_RNODE_CYCLE) {
            fprintf(out, " %s[CYCLE]%s", c_gold, c_reset);
        } else if (ed->status == UTILITY_RNODE_UNINDEXED) {
            if (ed->reason == UTILITY_RREASON_VERSION_FAIL) {
                fprintf(out, " %s[VERSION MISMATCH]%s", c_gold, c_reset);
            } else {
                fprintf(out, " %s[UNINDEXED]%s", c_gold, c_reset);
            }
        }
        fprintf(out, "\n");
    }
}

void utility_resolver_print_plan(
    const utility_ui_theme_t *theme,
    const utility_resolve_plan_t *plan,
    const char *target_root,
    FILE *out
) {
    utility_ui_theme_t local_theme;
    const utility_ui_theme_t *t;
    int ansi;
    const char *c_blue;
    const char *c_cyan;
    const char *c_white;
    const char *c_gold;
    const char *c_silver;
    const char *c_reset;
    uint32_t stage;
    size_t i;

    if (!plan || !out) return;
    if (theme) {
        t = theme;
    } else {
        utility_ui_theme_arch_utils(&local_theme);
        t = &local_theme;
    }

    ansi     = utility_ui_use_color(out);
    c_blue   = (ansi && t->color_primary) ? t->color_primary : "";
    c_cyan   = (ansi && t->color_accent)  ? t->color_accent  : "";
    c_white  = (ansi && t->color_text)    ? t->color_text    : "";
    c_gold   = (ansi && t->color_gold)    ? t->color_gold    : "";
    c_silver = (ansi && t->color_silver)  ? t->color_silver  : "";
    c_reset  = (ansi && t->color_reset)   ? t->color_reset   : "";

    fprintf(
        out,
        "%s%s%s %sInstall Plan%s -> %s%s%s (%s%u%s pkgs | %s%u%s installed | %s%u%s pruned | %s%u%s cycles)\n",
        c_blue, t->banner_prefix ? t->banner_prefix : "[arch-utils]", c_reset,
        c_white, c_reset,
        c_cyan, (target_root && target_root[0] != '\0') ? target_root : "(default)", c_reset,
        c_white, (unsigned)plan->install_count, c_reset,
        c_cyan, (unsigned)plan->installed_count, c_reset,
        c_silver, (unsigned)plan->pruned_count, c_reset,
        c_gold, (unsigned)plan->cycle_count, c_reset
    );

    for (stage = 0U; stage <= 2U; stage++) {
        const char *stage_name = (stage == 0U) ? "Stage 0 (Core Runtime)" :
                                 (stage == 1U) ? "Stage 1 (Shared Libs & Data)" :
                                                 "Stage 2 (Target Packages)";
        const char *stage_col  = (stage == 0U) ? c_gold :
                                 (stage == 1U) ? c_cyan : c_white;
        int printed_header = 0;

        for (i = 0U; i < plan->install_count; i++) {
            const utility_resolve_pkg_t *p = &plan->install_order[i];
            if (p->stage != stage) continue;
            if (!printed_header) {
                fprintf(out, "  %s%s%s\n", stage_col, stage_name, c_reset);
                printed_header = 1;
            }
            fprintf(
                out,
                "    %s->%s %s%s%s %s(%s)%s\n",
                c_cyan, c_reset,
                c_white, p->name, c_reset,
                c_silver, p->version[0] ? p->version : "?", c_reset
            );
        }
    }
}
