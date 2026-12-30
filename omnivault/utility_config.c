/******************************************************************************
- Filename:    utility_config.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-22
- Description: Layer 0 pure C89 key=value configuration loader, dynamic path
               expansion (~, ${VAR}, ${pwd}), sysroot DB re-anchoring,
               upper-layer inheritance overlay, and "/" live-root latch.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_config.h"
#include <limits.h>

static int cfg_is_space(unsigned char c) {
    return (c == (unsigned char)' '  || c == (unsigned char)'\t' ||
            c == (unsigned char)'\n' || c == (unsigned char)'\r' ||
            c == (unsigned char)'\v' || c == (unsigned char)'\f') ? 1 : 0;
}

static unsigned char cfg_to_lower(unsigned char c) {
    if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
        return (unsigned char)(c + ((unsigned char)'a' - (unsigned char)'A'));
    }
    return c;
}

static void cfg_latch_fault(
    utility_tri_cfg_t *cfg,
    utility_error_t err,
    utility_u32_t line_no
) {
    if (!cfg) {
        return;
    }
    cfg->cfg_state = (utility_i32_t)UTILITY_STATE_FAULT;
    cfg->fault_code = (utility_i32_t)err;
    cfg->fault_line = line_no;
}

/*
 * Exact prefix-boundary check: returns 1 iff path == prefix or
 * path starts with prefix followed immediately by '/'.
 * Prevents sibling-prefix bypasses such as /srv/lib/arch-utils_dir_evil.
 */
static int cfg_has_prefix_boundary(const char *path, const char *prefix) {
    size_t plen;
    if (!path || !prefix || prefix[0] == '\0') {
        return 0;
    }
    plen = strlen(prefix);
    while (plen > 1U && prefix[plen - 1U] == '/') {
        plen--;
    }
    if (plen == 1U && prefix[0] == '/') {
        return (path[0] == '/') ? 1 : 0;
    }
    if (strncmp(path, prefix, plen) != 0) {
        return 0;
    }
    return (path[plen] == '\0' || path[plen] == '/') ? 1 : 0;
}

/* Returns 1 if raw or expanded path contains any explicit ".." path segment. */
static int cfg_has_dotdot_segment(const char *path) {
    const char *p = path;
    if (!p) {
        return 1;
    }
    while (*p != '\0') {
        const char *seg;
        size_t slen;
        while (*p == '/') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        seg = p;
        while (*p != '\0' && *p != '/') {
            p++;
        }
        slen = (size_t)(p - seg);
        if (slen == 2U && seg[0] == '.' && seg[1] == '.') {
            return 1;
        }
    }
    return 0;
}

static int cfg_has_ctrl_bytes(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    if (!p) {
        return 1;
    }
    while (*p != 0U) {
        if (*p < 0x20U || *p == 0x7FU) {
            return 1;
        }
        p++;
    }
    return 0;
}

/*
 * Audit every existing path component from confined root down to path via
 * lstat()/realpath() so symlinks cannot escape outside the confined root.
 */
static utility_error_t cfg_audit_symlinks_under_root(const char *path, const char *root) {
    char root_real[UTILITY_CFG_PATH_MAX];
    char cur[UTILITY_CFG_PATH_MAX];
    char resolved[UTILITY_CFG_PATH_MAX];
    size_t rlen;
    size_t plen;
    size_t pos;

    if (!path || !root || root[0] != '/') {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (!cfg_has_prefix_boundary(path, root)) {
        return UTILITY_ERR_SEC_TRAVERSAL;
    }

    /* Resolve root canonical path if it exists on disk */
    if (realpath(root, root_real) == NULL) {
        size_t rl = strlen(root);
        while (rl > 1U && root[rl - 1U] == '/') {
            rl--;
        }
        if (rl >= sizeof(root_real)) {
            return UTILITY_ERROR_BUFFER_OVERFLOW;
        }
        memcpy(root_real, root, rl);
        root_real[rl] = '\0';
    }

    rlen = strlen(root);
    while (rlen > 1U && root[rlen - 1U] == '/') {
        rlen--;
    }
    plen = strlen(path);
    if (plen >= sizeof(cur)) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }

    /* Walk each component boundary at and below root */
    pos = rlen;
    for (;;) {
        struct stat st;
        size_t next_pos = pos;

        if (next_pos > 0U) {
            memcpy(cur, path, next_pos);
            cur[next_pos] = '\0';
            if (lstat(cur, &st) == 0) {
                if (S_ISLNK(st.st_mode)) {
                    if (realpath(cur, resolved) == NULL) {
                        return UTILITY_ERR_SEC_SYMLINK_ESCAPE;
                    }
                    if (!cfg_has_prefix_boundary(resolved, root_real)) {
                        return UTILITY_ERR_SEC_SYMLINK_ESCAPE;
                    }
                }
            }
        }

        if (next_pos >= plen) {
            break;
        }
        while (next_pos < plen && path[next_pos] == '/') {
            next_pos++;
        }
        if (next_pos >= plen) {
            break;
        }
        while (next_pos < plen && path[next_pos] != '/') {
            next_pos++;
        }
        pos = next_pos;
    }

    return UTILITY_SUCCESS;
}

static void cfg_copy_str(char *dst, size_t dst_sz, const char *src) {
    size_t len;
    if (!dst || dst_sz == 0) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= dst_sz) {
        len = dst_sz - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static int cfg_join_path(char *dst, size_t dst_sz, const char *base, const char *leaf) {
    size_t blen;
    size_t llen;
    int need_slash;

    if (!dst || dst_sz == 0 || !base || !leaf) {
        return -1;
    }
    blen = strlen(base);
    while (blen > 1 && base[blen - 1] == '/') {
        blen--;
    }
    while (*leaf == '/') {
        leaf++;
    }
    llen = strlen(leaf);
    need_slash = (blen > 0 && base[blen - 1] != '/') ? 1 : 0;
    if (blen + (size_t)need_slash + llen + 1 > dst_sz) {
        return -1;
    }
    memcpy(dst, base, blen);
    if (need_slash) {
        dst[blen] = '/';
        memcpy(dst + blen + 1, leaf, llen);
        dst[blen + 1 + llen] = '\0';
    } else {
        memcpy(dst + blen, leaf, llen);
        dst[blen + llen] = '\0';
    }
    return 0;
}

static char *cfg_trim_inplace(char *s) {
    char *end;
    if (!s) {
        return s;
    }
    while (*s != '\0' && cfg_is_space((unsigned char)*s)) {
        s++;
    }
    end = s + strlen(s);
    while (end > s && cfg_is_space((unsigned char)end[-1])) {
        end--;
    }
    *end = '\0';
    return s;
}

static char *cfg_unquote_inplace(char *s) {
    size_t len;
    if (!s) {
        return s;
    }
    len = strlen(s);
    if (len >= 2 && ((s[0] == '"' && s[len - 1] == '"') ||
                     (s[0] == '\'' && s[len - 1] == '\''))) {
        s[len - 1] = '\0';
        return s + 1;
    }
    return s;
}

static int cfg_parse_bool(const char *val, int *out_bool) {
    if (!val || !out_bool) {
        return -1;
    }
    if (strcmp(val, "1") == 0 || strcmp(val, "true") == 0 ||
        strcmp(val, "TRUE") == 0 || strcmp(val, "yes") == 0 ||
        strcmp(val, "YES") == 0 || strcmp(val, "on") == 0) {
        *out_bool = 1;
        return 0;
    }
    if (strcmp(val, "0") == 0 || strcmp(val, "false") == 0 ||
        strcmp(val, "FALSE") == 0 || strcmp(val, "no") == 0 ||
        strcmp(val, "NO") == 0 || strcmp(val, "off") == 0) {
        *out_bool = 0;
        return 0;
    }
    return -1;
}

static int cfg_parse_int(const char *val, int min_v, int max_v, int *out_v) {
    char *endp = NULL;
    long parsed;

    if (!val || val[0] == '\0' || !out_v) {
        return -1;
    }
    errno = 0;
    parsed = strtol(val, &endp, 10);
    if (errno != 0 || endp == val || *endp != '\0') {
        return -1;
    }
    if (parsed < (long)min_v || parsed > (long)max_v) {
        return -1;
    }
    *out_v = (int)parsed;
    return 0;
}

static int cfg_check_safe_path_value(const char *val) {
    if (!val || val[0] == '\0') {
        return -1;
    }
    if (strlen(val) >= UTILITY_CFG_PATH_MAX) {
        return -1;
    }
    if (cfg_has_ctrl_bytes(val)) {
        return -1;
    }
    return 0;
}

static const char *cfg_default_triplet_for_arch(const char *arch) {
    if (!arch) {
        return "x86_64-linux-gnu";
    }
    if (strcmp(arch, "amd64") == 0 || strcmp(arch, "x86_64") == 0) {
        return "x86_64-linux-gnu";
    }
    if (strcmp(arch, "arm64") == 0 || strcmp(arch, "aarch64") == 0) {
        return "aarch64-linux-gnu";
    }
    if (strcmp(arch, "riscv64") == 0) {
        return "riscv64-linux-gnu";
    }
    if (strcmp(arch, "armhf") == 0 || strcmp(arch, "armv7hl") == 0) {
        return "arm-linux-gnueabihf";
    }
    if (strcmp(arch, "i386") == 0 || strcmp(arch, "i686") == 0) {
        return "i386-linux-gnu";
    }
    if (strcmp(arch, "ppc64el") == 0 || strcmp(arch, "ppc64le") == 0) {
        return "powerpc64le-linux-gnu";
    }
    if (strcmp(arch, "s390x") == 0) {
        return "s390x-linux-gnu";
    }
    if (strcmp(arch, "loong64") == 0 || strcmp(arch, "loongarch64") == 0) {
        return "loongarch64-linux-gnu";
    }
    return "x86_64-linux-gnu";
}

static const char *cfg_norm_arch_short(const char *arch) {
    if (!arch) {
        return "amd64";
    }
    if (strcmp(arch, "x86_64") == 0) {
        return "amd64";
    }
    if (strcmp(arch, "aarch64") == 0) {
        return "arm64";
    }
    if (strcmp(arch, "i686") == 0) {
        return "i386";
    }
    return arch;
}

/*
 * Pure C89 dynamic path expansion:
 *   1. Leading ~ or ~/ -> $HOME
 *   2. ${pwd}          -> getcwd()
 *   3. ${VAR}          -> getenv("VAR")
 * Strips trailing '/' unless the expanded path is "/".
 */
utility_error_t utility_tri_cfg_expand_path(
    const char *raw_path,
    char *out_buf,
    size_t out_sz
) {
    char tmp[UTILITY_CFG_PATH_MAX];
    size_t pos = 0;
    const char *p;

    if (!raw_path || !out_buf || out_sz == 0) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (raw_path[0] == '\0') {
        out_buf[0] = '\0';
        return UTILITY_SUCCESS;
    }

    p = raw_path;

    /* 1. Tilde expansion at start */
    if (p[0] == '~' && (p[1] == '/' || p[1] == '\0')) {
        const char *home = getenv("HOME");
        if (home && home[0] != '\0') {
            size_t hlen = strlen(home);
            while (hlen > 1 && home[hlen - 1] == '/') {
                hlen--;
            }
            if (pos + hlen >= sizeof(tmp)) {
                return UTILITY_ERROR_BUFFER_OVERFLOW;
            }
            memcpy(tmp + pos, home, hlen);
            pos += hlen;
            p++;
        }
    }

    /* 2. ${pwd} and ${VAR} expansion */
    while (*p != '\0') {
        if (p[0] == '$' && p[1] == '{') {
            const char *close_brace = strchr(p + 2, '}');
            if (close_brace && close_brace > p + 2) {
                char var_name[128];
                size_t vlen = (size_t)(close_brace - (p + 2));
                const char *repl = NULL;
                char cwd_buf[UTILITY_CFG_PATH_MAX];

                if (vlen >= sizeof(var_name)) {
                    return UTILITY_ERROR_BUFFER_OVERFLOW;
                }
                memcpy(var_name, p + 2, vlen);
                var_name[vlen] = '\0';

                if (strcmp(var_name, "pwd") == 0 || strcmp(var_name, "PWD") == 0) {
                    if (getcwd(cwd_buf, sizeof(cwd_buf)) != NULL) {
                        repl = cwd_buf;
                    } else {
                        repl = getenv("PWD");
                    }
                } else {
                    repl = getenv(var_name);
                }

                if (repl && repl[0] != '\0') {
                    size_t rlen = strlen(repl);
                    while (rlen > 1 && repl[rlen - 1] == '/') {
                        rlen--;
                    }
                    if (pos + rlen >= sizeof(tmp)) {
                        return UTILITY_ERROR_BUFFER_OVERFLOW;
                    }
                    memcpy(tmp + pos, repl, rlen);
                    pos += rlen;
                }
                p = close_brace + 1;
                continue;
            }
        }
        if (pos + 1 >= sizeof(tmp)) {
            return UTILITY_ERROR_BUFFER_OVERFLOW;
        }
        tmp[pos++] = *p++;
    }

    /* Strip trailing slash unless root "/" */
    while (pos > 1 && tmp[pos - 1] == '/') {
        pos--;
    }
    tmp[pos] = '\0';

    if (pos + 1 > out_sz) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }
    memcpy(out_buf, tmp, pos + 1);
    return UTILITY_SUCCESS;
}

/*
 * Lexically normalize a POSIX path without requiring it to exist on disk.
 * Used as fallback if realpath() fails (e.g. sysroot not yet created).
 */
static int cfg_normalize_path_lexical(const char *in_path, char *out_buf, size_t out_sz) {
    char tmp[UTILITY_CFG_PATH_MAX];
    const char *seg_starts[256];
    size_t seg_lens[256];
    size_t depth = 0;
    size_t pos = 0;
    const char *p;
    size_t i;
    int is_abs;

    if (!in_path || in_path[0] == '\0' || !out_buf || out_sz < 2) {
        return -1;
    }
    is_abs = (in_path[0] == '/');
    p = in_path;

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
        if (len == 1 && start[0] == '.') {
            continue;
        }
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            if (depth > 0) {
                depth--;
            } else if (!is_abs) {
                return -1;
            }
            continue;
        }
        if (depth >= 256) {
            return -1;
        }
        seg_starts[depth] = start;
        seg_lens[depth] = len;
        depth++;
    }

    if (is_abs) {
        tmp[pos++] = '/';
    }
    for (i = 0; i < depth; i++) {
        if (i > 0) {
            if (pos + 1 >= sizeof(tmp)) {
                return -1;
            }
            tmp[pos++] = '/';
        }
        if (pos + seg_lens[i] >= sizeof(tmp)) {
            return -1;
        }
        memcpy(tmp + pos, seg_starts[i], seg_lens[i]);
        pos += seg_lens[i];
    }
    if (pos == 0) {
        tmp[pos++] = is_abs ? '/' : '.';
    }
    tmp[pos] = '\0';

    if (pos + 1 > out_sz) {
        return -1;
    }
    memcpy(out_buf, tmp, pos + 1);
    return 0;
}

/*
 * Parse and validate a Debian-style repository line:
 *   deb [opts] <url> <suite> <component> [...]
 * Multiple repo lines are allowed; the first populates primary mirror fields.
 * Malformed lines (unclosed '[', missing URL/suite/component) return an error.
 */
static utility_error_t cfg_try_parse_deb_line(utility_tri_cfg_t *cfg, const char *trimmed, int is_src_only) {
    char copy[1024];
    char *p;
    char *tok_url;
    char *tok_suite;
    char *tok_comp;
    size_t prefix_len = is_src_only ? 8U : 4U;

    if (!cfg || !trimmed) {
        return UTILITY_ERROR_NULL_POINTER;
    }

    cfg_copy_str(copy, sizeof(copy), trimmed + prefix_len);
    p = copy;
    while (*p != '\0' && cfg_is_space((unsigned char)*p)) {
        p++;
    }
    /* Skip optional [arch=...] bracket option */
    if (*p == '[') {
        char *rb = strchr(p, ']');
        if (!rb) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        p = rb + 1;
        while (*p != '\0' && cfg_is_space((unsigned char)*p)) {
            p++;
        }
    }

    tok_url = p;
    while (*p != '\0' && !cfg_is_space((unsigned char)*p)) {
        p++;
    }
    if (tok_url == p || *p == '\0') {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    *p++ = '\0';
    while (*p != '\0' && cfg_is_space((unsigned char)*p)) {
        p++;
    }

    tok_suite = p;
    while (*p != '\0' && !cfg_is_space((unsigned char)*p)) {
        p++;
    }
    if (tok_suite == p || *p == '\0') {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    *p++ = '\0';
    while (*p != '\0' && cfg_is_space((unsigned char)*p)) {
        p++;
    }

    tok_comp = p;
    while (*p != '\0' && !cfg_is_space((unsigned char)*p)) {
        p++;
    }
    *p = '\0';

    if (tok_url[0] == '\0' || tok_suite[0] == '\0' || tok_comp[0] == '\0') {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (!is_src_only && !cfg->has_deb_repo_line) {
        cfg_copy_str(cfg->mirror_url, sizeof(cfg->mirror_url), tok_url);
        cfg_copy_str(cfg->suite, sizeof(cfg->suite), tok_suite);
        cfg_copy_str(cfg->component, sizeof(cfg->component), tok_comp);
        cfg->has_deb_repo_line = 1;
    }
    return UTILITY_SUCCESS;
}

/*
 * Parse and validate an RPM repository source line:
 *   rpm [opts] <base_url> [...]
 * Multiple repo lines are allowed; the first populates fedora_mirror_url.
 */
static utility_error_t cfg_try_parse_rpm_line(utility_tri_cfg_t *cfg, const char *trimmed) {
    char copy[1024];
    char *p;
    char *tok_url;

    if (!cfg || !trimmed) {
        return UTILITY_ERROR_NULL_POINTER;
    }

    cfg_copy_str(copy, sizeof(copy), trimmed + 4);
    p = copy;
    while (*p != '\0' && cfg_is_space((unsigned char)*p)) {
        p++;
    }
    if (*p == '[') {
        char *rb = strchr(p, ']');
        if (!rb) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        p = rb + 1;
        while (*p != '\0' && cfg_is_space((unsigned char)*p)) {
            p++;
        }
    }
    tok_url = p;
    while (*p != '\0' && !cfg_is_space((unsigned char)*p)) {
        p++;
    }
    *p = '\0';

    if (tok_url[0] == '\0') {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (!cfg->has_rpm_repo_line) {
        cfg_copy_str(cfg->fedora_mirror_url, sizeof(cfg->fedora_mirror_url), tok_url);
        cfg->has_rpm_repo_line = 1;
    }
    return UTILITY_SUCCESS;
}

/*
 * Parse and validate an Arch/ALPM repository source line:
 *   arch [opts] <base_url> [repo_name]
 * Multiple repo lines are allowed; the first populates arch_mirror_url / arch_repo_name.
 */
static utility_error_t cfg_try_parse_arch_line(utility_tri_cfg_t *cfg, const char *line) {
    char buf[1024];
    char *p;
    char *tok_url;
    char *tok_repo = NULL;

    if (!cfg || !line) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    cfg_copy_str(buf, sizeof(buf), line);
    p = buf;
    while (*p != '\0' && !cfg_is_space((unsigned char)*p)) {
        p++;
    }
    while (*p != '\0' && cfg_is_space((unsigned char)*p)) {
        p++;
    }
    if (*p == '[') {
        char *rb = strchr(p, ']');
        if (!rb) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        p = rb + 1;
        while (*p != '\0' && cfg_is_space((unsigned char)*p)) {
            p++;
        }
    }
    tok_url = p;
    while (*p != '\0' && !cfg_is_space((unsigned char)*p)) {
        p++;
    }
    if (*p != '\0') {
        *p++ = '\0';
        while (*p != '\0' && cfg_is_space((unsigned char)*p)) {
            p++;
        }
        if (*p != '\0' && *p != '#') {
            tok_repo = p;
            while (*p != '\0' && !cfg_is_space((unsigned char)*p)) {
                p++;
            }
            *p = '\0';
        }
    }

    if (tok_url[0] == '\0') {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (!cfg->has_arch_repo_line) {
        cfg_copy_str(cfg->arch_mirror_url, sizeof(cfg->arch_mirror_url), tok_url);
        cfg->has_arch_repo_line = 1;
        if (tok_repo && tok_repo[0] != '\0') {
            cfg_copy_str(cfg->arch_repo_name, sizeof(cfg->arch_repo_name), tok_repo);
        }
    }
    return UTILITY_SUCCESS;
}

/*
 * O(1), zero-heap bit index for Layer 0 scalar keys (per-file duplicate check).
 * Returns -1 for unknown/overlay keys, or bit index 0..31 for canonical Layer 0 keys.
 */
static int cfg_scalar_key_bit(const char *key) {
    if (!key) return -1;
    if (strcmp(key, "ARCH_UTILS_CONFIG_PATH") == 0) return 0;
    if (strcmp(key, "debian_dir") == 0) return 1;
    if (strcmp(key, "fedora_dir") == 0) return 2;
    if (strcmp(key, "arch_dir") == 0) return 3;
    if (strcmp(key, "target_root") == 0 || strcmp(key, "install_dir") == 0) return 4;
    if (strcmp(key, "arch-utils_dir") == 0 || strcmp(key, "arch_utils_dir") == 0) return 5;
    if (strcmp(key, "download_dir") == 0) return 6;
    if (strcmp(key, "control_dir") == 0) return 7;
    if (strcmp(key, "build_dir") == 0) return 8;
    if (strcmp(key, "arch-utils_db") == 0 || strcmp(key, "arch_utils_db") == 0 ||
        strcmp(key, "db_root") == 0) return 9;
    if (strcmp(key, "target_sysroot") == 0) return 10;
    if (strcmp(key, "target_pkgs") == 0) return 11;
    if (strcmp(key, "target_arch") == 0 || strcmp(key, "arch") == 0 ||
        strcmp(key, "architecture") == 0) return 12;
    if (strcmp(key, "mirror_url") == 0) return 13;
    if (strcmp(key, "fedora_mirror_url") == 0 || strcmp(key, "rpm_mirror_url") == 0) return 14;
    if (strcmp(key, "arch_mirror_url") == 0 || strcmp(key, "alpm_mirror_url") == 0) return 15;
    if (strcmp(key, "arch_repo_name") == 0 || strcmp(key, "arch_repo") == 0) return 16;
    if (strcmp(key, "suite") == 0) return 17;
    if (strcmp(key, "component") == 0) return 18;
    if (strcmp(key, "max_threads") == 0) return 19;
    if (strcmp(key, "connect_timeout_ms") == 0) return 20;
    if (strcmp(key, "io_timeout_ms") == 0) return 21;
    if (strcmp(key, "allow_live_root") == 0) return 22;
    if (strcmp(key, "clean_up") == 0 || strcmp(key, "cleanup") == 0) return 23;
    if (strcmp(key, "md5_checks") == 0) return 24;
    if (strcmp(key, "gpg_check") == 0) return 25;
    if (strcmp(key, "dpkg_host") == 0 || strcmp(key, "deb_host") == 0) return 26;
    if (strcmp(key, "rpm_host") == 0) return 27;
    if (strcmp(key, "pacman_host") == 0 || strcmp(key, "arch_host") == 0) return 28;
    return -1;
}

static utility_error_t cfg_parse_stream(
    utility_tri_cfg_t *cfg,
    FILE *fp,
    utility_cfg_extra_kv_fn extra_cb,
    void *extra_ctx
) {
    char line[2048];
    utility_u64_t seen_mask = (utility_u64_t)0U;
    utility_u32_t line_no = (utility_u32_t)0U;

    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        size_t raw_len;
        char *trimmed;
        char *eq;
        char *key;
        char *val;
        int recognized = 0;
        int key_bit;
        utility_error_t rc;

        line_no++;
        raw_len = strlen(line);

        /* Detect overlong lines while permitting exact-buffer-fill EOF lines */
        if (raw_len > 0U && line[raw_len - 1U] != '\n' && !feof(fp)) {
            int peek_ch = fgetc(fp);
            if (peek_ch != EOF && peek_ch != '\n') {
                cfg_latch_fault(cfg, UTILITY_ERROR_SIZE_LIMIT, line_no);
                return UTILITY_ERROR_SIZE_LIMIT;
            }
        }

        /* Strip trailing CR/LF so CRLF-edited configs never poison keys or paths */
        while (raw_len > 0U && (line[raw_len - 1U] == '\n' || line[raw_len - 1U] == '\r')) {
            line[--raw_len] = '\0';
        }

        trimmed = cfg_trim_inplace(line);
        if (trimmed[0] == '\0' || trimmed[0] == '#' || trimmed[0] == ';') {
            continue;
        }

        /* Multi-line repository declarations (deb / rpm / arch / deb-src) are allowed to repeat */
        if (strncmp(trimmed, "deb ", 4) == 0 || strncmp(trimmed, "deb\t", 4) == 0) {
            rc = cfg_try_parse_deb_line(cfg, trimmed, 0);
            if (rc != UTILITY_SUCCESS) {
                cfg_latch_fault(cfg, rc, line_no);
                return rc;
            }
            if (extra_cb) {
                if (extra_cb(trimmed, "", extra_ctx) != 0) {
                    cfg_latch_fault(cfg, UTILITY_ERROR_INVALID_INPUT, line_no);
                    return UTILITY_ERROR_INVALID_INPUT;
                }
            }
            continue;
        }
        if (strncmp(trimmed, "rpm ", 4) == 0 || strncmp(trimmed, "rpm\t", 4) == 0) {
            rc = cfg_try_parse_rpm_line(cfg, trimmed);
            if (rc != UTILITY_SUCCESS) {
                cfg_latch_fault(cfg, rc, line_no);
                return rc;
            }
            if (extra_cb) {
                if (extra_cb(trimmed, "", extra_ctx) != 0) {
                    cfg_latch_fault(cfg, UTILITY_ERROR_INVALID_INPUT, line_no);
                    return UTILITY_ERROR_INVALID_INPUT;
                }
            }
            continue;
        }
        if (strncmp(trimmed, "arch ", 5) == 0 || strncmp(trimmed, "arch\t", 5) == 0) {
            rc = cfg_try_parse_arch_line(cfg, trimmed);
            if (rc != UTILITY_SUCCESS) {
                cfg_latch_fault(cfg, rc, line_no);
                return rc;
            }
            if (extra_cb) {
                if (extra_cb(trimmed, "", extra_ctx) != 0) {
                    cfg_latch_fault(cfg, UTILITY_ERROR_INVALID_INPUT, line_no);
                    return UTILITY_ERROR_INVALID_INPUT;
                }
            }
            continue;
        }
        if (strncmp(trimmed, "deb-src ", 8) == 0 || strncmp(trimmed, "deb-src\t", 8) == 0) {
            rc = cfg_try_parse_deb_line(cfg, trimmed, 1);
            if (rc != UTILITY_SUCCESS) {
                cfg_latch_fault(cfg, rc, line_no);
                return rc;
            }
            if (extra_cb) {
                if (extra_cb(trimmed, "", extra_ctx) != 0) {
                    cfg_latch_fault(cfg, UTILITY_ERROR_INVALID_INPUT, line_no);
                    return UTILITY_ERROR_INVALID_INPUT;
                }
            }
            continue;
        }

        eq = strchr(trimmed, '=');
        if (!eq) {
            if (extra_cb) {
                if (extra_cb(trimmed, "", extra_ctx) != 0) {
                    cfg_latch_fault(cfg, UTILITY_ERROR_INVALID_INPUT, line_no);
                    return UTILITY_ERROR_INVALID_INPUT;
                }
                continue;
            }
            cfg_latch_fault(cfg, UTILITY_ERROR_INVALID_INPUT, line_no);
            return UTILITY_ERROR_INVALID_INPUT;
        }

        *eq = '\0';
        key = cfg_trim_inplace(trimmed);
        val = cfg_unquote_inplace(cfg_trim_inplace(eq + 1));
        if (key[0] == '\0') {
            cfg_latch_fault(cfg, UTILITY_ERROR_INVALID_INPUT, line_no);
            return UTILITY_ERROR_INVALID_INPUT;
        }

        /* Per-file duplicate scalar key detection (overlays start with a fresh mask) */
        key_bit = cfg_scalar_key_bit(key);
        if (key_bit >= 0) {
            utility_u64_t bit = ((utility_u64_t)1U) << (unsigned int)key_bit;
            if ((seen_mask & bit) != (utility_u64_t)0U) {
                cfg_latch_fault(cfg, UTILITY_ERROR_INVALID_INPUT, line_no);
                return UTILITY_ERROR_INVALID_INPUT;
            }
            seen_mask |= bit;
        }

        rc = utility_tri_cfg_set_kv(cfg, key, val, &recognized);
        if (rc != UTILITY_SUCCESS) {
            cfg_latch_fault(cfg, rc, line_no);
            return rc;
        }
        if (!recognized) {
            if (extra_cb) {
                if (extra_cb(key, val, extra_ctx) != 0) {
                    cfg_latch_fault(cfg, UTILITY_ERROR_INVALID_INPUT, line_no);
                    return UTILITY_ERROR_INVALID_INPUT;
                }
            } else {
                cfg_latch_fault(cfg, UTILITY_ERROR_INVALID_INPUT, line_no);
                return UTILITY_ERROR_INVALID_INPUT;
            }
        }
    }

    if (ferror(fp)) {
        cfg_latch_fault(cfg, UTILITY_ERROR, line_no);
        return UTILITY_ERROR;
    }
    return UTILITY_SUCCESS;
}

void utility_tri_cfg_init(utility_tri_cfg_t *cfg) {
    if (!cfg) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg_copy_str(cfg->debian_dir, sizeof(cfg->debian_dir), UTILITY_DEFAULT_DEBIAN_DIR);
    cfg_copy_str(cfg->fedora_dir, sizeof(cfg->fedora_dir), UTILITY_DEFAULT_FEDORA_DIR);
    cfg_copy_str(cfg->arch_dir, sizeof(cfg->arch_dir), UTILITY_DEFAULT_ARCH_DIR);
    cfg_copy_str(cfg->target_root, sizeof(cfg->target_root), UTILITY_DEFAULT_TARGET_ROOT);
    cfg_copy_str(cfg->mirror_url, sizeof(cfg->mirror_url), UTILITY_DEFAULT_MIRROR_URL);
    cfg_copy_str(cfg->suite, sizeof(cfg->suite), UTILITY_DEFAULT_SUITE);
    cfg_copy_str(cfg->component, sizeof(cfg->component), UTILITY_DEFAULT_COMPONENT);
    cfg_copy_str(cfg->arch, sizeof(cfg->arch), UTILITY_DEFAULT_ARCH);
    cfg->max_threads = UTILITY_CFG_DEFAULT_THREADS;
    cfg->connect_timeout_ms = 15000;
    cfg->io_timeout_ms = 30000;
    cfg->allow_live_root = 0;
    cfg->loaded_base = 0;
    cfg->loaded_overlay = 0;

    cfg_copy_str(cfg->arch_utils_dir, sizeof(cfg->arch_utils_dir), UTILITY_DEFAULT_ARCH_UTILS_DIR);
    cfg_copy_str(cfg->download_dir, sizeof(cfg->download_dir), UTILITY_DEFAULT_DOWNLOAD_DIR);
    cfg_copy_str(cfg->control_dir, sizeof(cfg->control_dir), UTILITY_DEFAULT_CONTROL_DIR);
    cfg_copy_str(cfg->build_dir, sizeof(cfg->build_dir), UTILITY_DEFAULT_BUILD_DIR);
    cfg_copy_str(cfg->install_dir, sizeof(cfg->install_dir), UTILITY_DEFAULT_INSTALL_DIR);
    cfg_copy_str(cfg->arch_utils_db, sizeof(cfg->arch_utils_db), UTILITY_DEFAULT_ARCH_UTILS_DB);
    cfg_copy_str(cfg->target_sysroot, sizeof(cfg->target_sysroot), UTILITY_DEFAULT_TARGET_SYSROOT);
    cfg_copy_str(cfg->target_pkgs, sizeof(cfg->target_pkgs), UTILITY_DEFAULT_TARGET_PKGS);
    cfg_copy_str(cfg->target_arch, sizeof(cfg->target_arch), UTILITY_DEFAULT_TARGET_ARCH);
    cfg_copy_str(cfg->target_triplet, sizeof(cfg->target_triplet), UTILITY_DEFAULT_TARGET_TRIPLET);
    cfg->clean_up = 1;
    cfg->md5_checks = 1;
    cfg_copy_str(cfg->dpkg_host, sizeof(cfg->dpkg_host), "auto");
    cfg_copy_str(cfg->rpm_host, sizeof(cfg->rpm_host), "auto");
    cfg_copy_str(cfg->pacman_host, sizeof(cfg->pacman_host), "auto");
    cfg->gpg_check = 0;
    cfg_copy_str(cfg->fedora_mirror_url, sizeof(cfg->fedora_mirror_url), UTILITY_DEFAULT_FEDORA_MIRROR_URL);
    cfg_copy_str(cfg->arch_mirror_url, sizeof(cfg->arch_mirror_url), UTILITY_DEFAULT_ARCH_MIRROR_URL);
    cfg_copy_str(cfg->arch_repo_name, sizeof(cfg->arch_repo_name), UTILITY_DEFAULT_ARCH_REPO_NAME);
    cfg->explicit_debian_dir = 0;
    cfg->explicit_fedora_dir = 0;
    cfg->explicit_arch_dir = 0;
    cfg->has_deb_repo_line = 0;
    cfg->has_rpm_repo_line = 0;
    cfg->has_arch_repo_line = 0;
    cfg->cfg_state = (utility_i32_t)0;
    cfg->fault_code = (utility_i32_t)UTILITY_SUCCESS;
    cfg->fault_line = (utility_u32_t)0U;
}

utility_error_t utility_tri_cfg_set_target_spec(
    utility_tri_cfg_t *cfg,
    const char *spec,
    int auto_mount_root
) {
    char arch_part[UTILITY_CFG_STR_MAX];
    char triplet_part[UTILITY_CFG_STR_MAX];
    const char *colon;
    const char *norm_arch;
    size_t alen;

    if (!cfg || !spec) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (spec[0] == '\0' || strlen(spec) >= UTILITY_CFG_STR_MAX) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    colon = strchr(spec, ':');
    if (colon) {
        alen = (size_t)(colon - spec);
        if (alen == 0 || alen >= sizeof(arch_part) || colon[1] == '\0') {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        memcpy(arch_part, spec, alen);
        arch_part[alen] = '\0';
        cfg_copy_str(triplet_part, sizeof(triplet_part), colon + 1);
    } else {
        cfg_copy_str(arch_part, sizeof(arch_part), spec);
        cfg_copy_str(triplet_part, sizeof(triplet_part), cfg_default_triplet_for_arch(arch_part));
    }

    norm_arch = cfg_norm_arch_short(arch_part);
    cfg_copy_str(cfg->arch, sizeof(cfg->arch), norm_arch);
    cfg_copy_str(cfg->target_triplet, sizeof(cfg->target_triplet), triplet_part);

    {
        size_t nlen = strlen(norm_arch);
        size_t tlen = strlen(triplet_part);
        if (nlen + 1U + tlen + 1U > sizeof(cfg->target_arch)) {
            return UTILITY_ERROR_BUFFER_OVERFLOW;
        }
        memcpy(cfg->target_arch, norm_arch, nlen);
        cfg->target_arch[nlen] = ':';
        memcpy(cfg->target_arch + nlen + 1U, triplet_part, tlen + 1U);
    }

    if (auto_mount_root) {
        char mnt_path[UTILITY_CFG_PATH_MAX];
        if (cfg_join_path(mnt_path, sizeof(mnt_path), "/mnt/arch-utils", norm_arch) != 0) {
            return UTILITY_ERROR_BUFFER_OVERFLOW;
        }
        cfg_copy_str(cfg->target_root, sizeof(cfg->target_root), mnt_path);
        cfg_copy_str(cfg->install_dir, sizeof(cfg->install_dir), mnt_path);
    }

    return UTILITY_SUCCESS;
}

static int cfg_is_forbidden_system_root(const char *path) {
    static const char *const k_forbidden[] = {
        "/var/lib",
        "/etc",
        "/proc",
        "/sys",
        "/dev",
        "/boot",
        "/usr",
        "/bin",
        "/sbin",
        "/lib",
        "/lib64",
        "/root"
    };
    size_t i;
    for (i = 0U; i < (sizeof(k_forbidden) / sizeof(k_forbidden[0])); i++) {
        if (cfg_has_prefix_boundary(path, k_forbidden[i])) {
            return 1;
        }
    }
    return 0;
}

static utility_error_t cfg_expand_and_store_path_ex(
    const utility_tri_cfg_t *cfg,
    char *dst,
    size_t dst_sz,
    const char *val,
    int allow_live_root_slash
) {
    char expanded[UTILITY_CFG_PATH_MAX];
    const char *base_root;
    size_t base_len;
    utility_error_t rc;

    if (cfg_check_safe_path_value(val) != 0) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    /* Reject explicit ".." traversal segments BEFORE expansion or lexical collapse */
    if (cfg_has_dotdot_segment(val)) {
        return UTILITY_ERR_SEC_TRAVERSAL;
    }

    rc = utility_tri_cfg_expand_path(val, expanded, sizeof(expanded));
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }
    if (expanded[0] == '\0' || expanded[0] != '/') {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (cfg_has_ctrl_bytes(expanded)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (cfg_has_dotdot_segment(expanded)) {
        return UTILITY_ERR_SEC_TRAVERSAL;
    }
    if (strcmp(expanded, "/") == 0) {
        if (!allow_live_root_slash) {
            return UTILITY_ERR_SEC_TRAVERSAL;
        }
        cfg_copy_str(dst, dst_sz, expanded);
        return UTILITY_SUCCESS;
    }
    if (cfg_is_forbidden_system_root(expanded)) {
        return UTILITY_ERR_SEC_TRAVERSAL;
    }

    /* Block sibling-prefix bypasses against the configured Layer 0 base root */
    base_root = (cfg && cfg->arch_utils_dir[0] != '\0')
                    ? cfg->arch_utils_dir
                    : UTILITY_DEFAULT_ARCH_UTILS_DIR;
    base_len = strlen(base_root);
    while (base_len > 1U && base_root[base_len - 1U] == '/') {
        base_len--;
    }
    if (base_len > 1U && strncmp(expanded, base_root, base_len) == 0) {
        if (expanded[base_len] != '\0' && expanded[base_len] != '/') {
            return UTILITY_ERR_SEC_TRAVERSAL;
        }
        rc = cfg_audit_symlinks_under_root(expanded, base_root);
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
    } else if (cfg_has_prefix_boundary(expanded, "/srv/lib")) {
        rc = cfg_audit_symlinks_under_root(expanded, "/srv/lib");
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
    } else if (cfg_has_prefix_boundary(expanded, "/mnt/arch-utils")) {
        rc = cfg_audit_symlinks_under_root(expanded, "/mnt/arch-utils");
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
    } else if (cfg_has_prefix_boundary(expanded, "/tmp")) {
        rc = cfg_audit_symlinks_under_root(expanded, "/tmp");
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
    }

    cfg_copy_str(dst, dst_sz, expanded);
    return UTILITY_SUCCESS;
}

utility_error_t utility_tri_cfg_set_kv(
    utility_tri_cfg_t *cfg,
    const char *key,
    const char *val,
    int *out_recognized
) {
    int ival;
    utility_error_t rc;

    if (out_recognized) {
        *out_recognized = 0;
    }
    if (!cfg || !key || !val) {
        return UTILITY_ERROR_NULL_POINTER;
    }

    if (strcmp(key, "ARCH_UTILS_CONFIG_PATH") == 0) {
        if (out_recognized) *out_recognized = 1;
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "debian_dir") == 0) {
        if (out_recognized) *out_recognized = 1;
        rc = cfg_expand_and_store_path_ex(cfg, cfg->debian_dir, sizeof(cfg->debian_dir), val, 0);
        if (rc == UTILITY_SUCCESS) {
            cfg->explicit_debian_dir = 1;
        }
        return rc;
    }
    if (strcmp(key, "fedora_dir") == 0) {
        if (out_recognized) *out_recognized = 1;
        rc = cfg_expand_and_store_path_ex(cfg, cfg->fedora_dir, sizeof(cfg->fedora_dir), val, 0);
        if (rc == UTILITY_SUCCESS) {
            cfg->explicit_fedora_dir = 1;
        }
        return rc;
    }
    if (strcmp(key, "arch_dir") == 0) {
        if (out_recognized) *out_recognized = 1;
        rc = cfg_expand_and_store_path_ex(cfg, cfg->arch_dir, sizeof(cfg->arch_dir), val, 0);
        if (rc == UTILITY_SUCCESS) {
            cfg->explicit_arch_dir = 1;
        }
        return rc;
    }
    if (strcmp(key, "target_root") == 0 || strcmp(key, "install_dir") == 0) {
        char expanded[UTILITY_CFG_PATH_MAX];
        if (out_recognized) *out_recognized = 1;
        rc = cfg_expand_and_store_path_ex(cfg, expanded, sizeof(expanded), val, 1);
        if (rc != UTILITY_SUCCESS) return rc;
        cfg_copy_str(cfg->target_root, sizeof(cfg->target_root), expanded);
        cfg_copy_str(cfg->install_dir, sizeof(cfg->install_dir), expanded);
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "arch-utils_dir") == 0 || strcmp(key, "arch_utils_dir") == 0) {
        if (out_recognized) *out_recognized = 1;
        return cfg_expand_and_store_path_ex(cfg, cfg->arch_utils_dir, sizeof(cfg->arch_utils_dir), val, 0);
    }
    if (strcmp(key, "download_dir") == 0) {
        if (out_recognized) *out_recognized = 1;
        return cfg_expand_and_store_path_ex(cfg, cfg->download_dir, sizeof(cfg->download_dir), val, 0);
    }
    if (strcmp(key, "control_dir") == 0) {
        if (out_recognized) *out_recognized = 1;
        return cfg_expand_and_store_path_ex(cfg, cfg->control_dir, sizeof(cfg->control_dir), val, 0);
    }
    if (strcmp(key, "build_dir") == 0) {
        if (out_recognized) *out_recognized = 1;
        return cfg_expand_and_store_path_ex(cfg, cfg->build_dir, sizeof(cfg->build_dir), val, 0);
    }
    if (strcmp(key, "arch-utils_db") == 0 || strcmp(key, "arch_utils_db") == 0 ||
        strcmp(key, "db_root") == 0) {
        if (out_recognized) *out_recognized = 1;
        rc = cfg_expand_and_store_path_ex(cfg, cfg->arch_utils_db, sizeof(cfg->arch_utils_db), val, 0);
        if (rc != UTILITY_SUCCESS) return rc;
        if (!cfg->explicit_debian_dir) {
            cfg_join_path(cfg->debian_dir, sizeof(cfg->debian_dir), cfg->arch_utils_db, "deb");
        }
        if (!cfg->explicit_fedora_dir) {
            cfg_join_path(cfg->fedora_dir, sizeof(cfg->fedora_dir), cfg->arch_utils_db, "rpm");
        }
        if (!cfg->explicit_arch_dir) {
            cfg_join_path(cfg->arch_dir, sizeof(cfg->arch_dir), cfg->arch_utils_db, "arch");
        }
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "target_sysroot") == 0) {
        if (out_recognized) *out_recognized = 1;
        return cfg_expand_and_store_path_ex(cfg, cfg->target_sysroot, sizeof(cfg->target_sysroot), val, 0);
    }
    if (strcmp(key, "target_pkgs") == 0) {
        if (out_recognized) *out_recognized = 1;
        return cfg_expand_and_store_path_ex(cfg, cfg->target_pkgs, sizeof(cfg->target_pkgs), val, 0);
    }
    if (strcmp(key, "target_arch") == 0) {
        if (out_recognized) *out_recognized = 1;
        return utility_tri_cfg_set_target_spec(cfg, val, 0);
    }
    if (strcmp(key, "mirror_url") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (val[0] == '\0' || strlen(val) >= UTILITY_CFG_URL_MAX) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg_copy_str(cfg->mirror_url, sizeof(cfg->mirror_url), val);
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "fedora_mirror_url") == 0 || strcmp(key, "rpm_mirror_url") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (val[0] == '\0' || strlen(val) >= UTILITY_CFG_URL_MAX) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg_copy_str(cfg->fedora_mirror_url, sizeof(cfg->fedora_mirror_url), val);
        cfg->has_rpm_repo_line = 1;
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "arch_mirror_url") == 0 || strcmp(key, "alpm_mirror_url") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (val[0] == '\0' || strlen(val) >= UTILITY_CFG_URL_MAX) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg_copy_str(cfg->arch_mirror_url, sizeof(cfg->arch_mirror_url), val);
        cfg->has_arch_repo_line = 1;
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "arch_repo_name") == 0 || strcmp(key, "arch_repo") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (val[0] == '\0' || strlen(val) >= UTILITY_CFG_STR_MAX) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg_copy_str(cfg->arch_repo_name, sizeof(cfg->arch_repo_name), val);
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "suite") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (val[0] == '\0' || strlen(val) >= UTILITY_CFG_STR_MAX) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg_copy_str(cfg->suite, sizeof(cfg->suite), val);
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "component") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (val[0] == '\0' || strlen(val) >= UTILITY_CFG_STR_MAX) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg_copy_str(cfg->component, sizeof(cfg->component), val);
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "arch") == 0 || strcmp(key, "architecture") == 0) {
        if (out_recognized) *out_recognized = 1;
        return utility_tri_cfg_set_target_spec(cfg, val, 0);
    }
    if (strcmp(key, "max_threads") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (cfg_parse_int(val, UTILITY_CFG_MIN_THREADS, UTILITY_CFG_MAX_THREADS, &ival) != 0) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg->max_threads = ival;
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "connect_timeout_ms") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (cfg_parse_int(val, 100, 300000, &ival) != 0) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg->connect_timeout_ms = ival;
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "io_timeout_ms") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (cfg_parse_int(val, 100, 600000, &ival) != 0) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg->io_timeout_ms = ival;
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "allow_live_root") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (cfg_parse_bool(val, &ival) != 0) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg->allow_live_root = ival;
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "clean_up") == 0 || strcmp(key, "cleanup") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (cfg_parse_bool(val, &ival) != 0) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg->clean_up = ival;
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "md5_checks") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (cfg_parse_bool(val, &ival) != 0) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg->md5_checks = ival;
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "gpg_check") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (cfg_parse_bool(val, &ival) != 0) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg->gpg_check = ival;
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "dpkg_host") == 0 || strcmp(key, "deb_host") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (val[0] == '\0' || strlen(val) >= sizeof(cfg->dpkg_host)) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg_copy_str(cfg->dpkg_host, sizeof(cfg->dpkg_host), val);
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "rpm_host") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (val[0] == '\0' || strlen(val) >= sizeof(cfg->rpm_host)) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg_copy_str(cfg->rpm_host, sizeof(cfg->rpm_host), val);
        return UTILITY_SUCCESS;
    }
    if (strcmp(key, "pacman_host") == 0 || strcmp(key, "arch_host") == 0) {
        if (out_recognized) *out_recognized = 1;
        if (val[0] == '\0' || strlen(val) >= sizeof(cfg->pacman_host)) {
            return UTILITY_ERROR_INVALID_INPUT;
        }
        cfg_copy_str(cfg->pacman_host, sizeof(cfg->pacman_host), val);
        return UTILITY_SUCCESS;
    }

    return UTILITY_SUCCESS;
}

int utility_tri_cfg_host_sync_enabled(
    const utility_tri_cfg_t *cfg,
    utility_distro_id_t distro
) {
    const char *v;
    char low[32];
    size_t i;

    if (!cfg) {
        return 0;
    }
    if (distro == UTILITY_DISTRO_FEDORA) {
        v = cfg->rpm_host;
    } else if (distro == UTILITY_DISTRO_ARCH) {
        v = cfg->pacman_host;
    } else {
        v = cfg->dpkg_host;
    }
    if (!v || v[0] == '\0') {
        return 0;
    }
    for (i = 0; i < sizeof(low) - 1U && v[i] != '\0'; i++) {
        low[i] = (char)cfg_to_lower((unsigned char)v[i]);
    }
    low[i] = '\0';

    if (strcmp(low, "no") == 0 || strcmp(low, "none") == 0 ||
        strcmp(low, "0") == 0 || strcmp(low, "false") == 0 ||
        strcmp(low, "off") == 0) {
        return 0;
    }
    if (strcmp(low, "yes") == 0 || strcmp(low, "auto") == 0 ||
        strcmp(low, "1") == 0 || strcmp(low, "true") == 0 ||
        strcmp(low, "on") == 0) {
        return 1;
    }
    return 0;
}

utility_error_t utility_tri_cfg_load_file(
    utility_tri_cfg_t *cfg,
    const char *path
) {
    FILE *fp;
    utility_error_t rc;

    if (!cfg || !path) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    utility_tri_cfg_init(cfg);

    fp = fopen(path, "r");
    if (!fp) {
        return UTILITY_ERROR;
    }
    rc = cfg_parse_stream(cfg, fp, NULL, NULL);
    fclose(fp);
    if (rc == UTILITY_SUCCESS) {
        cfg->loaded_base = 1;
    }
    return rc;
}

utility_error_t utility_tri_cfg_load_default(utility_tri_cfg_t *cfg) {
    const char *env_path;
    FILE *fp;
    utility_error_t rc;

    if (!cfg) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    utility_tri_cfg_init(cfg);

    env_path = getenv(UTILITY_CONFIG_ENV_VAR);
    if (env_path && env_path[0] != '\0') {
        fp = fopen(env_path, "r");
        if (!fp) {
            return UTILITY_ERROR;
        }
        rc = cfg_parse_stream(cfg, fp, NULL, NULL);
        fclose(fp);
        if (rc == UTILITY_SUCCESS) {
            cfg->loaded_base = 1;
        }
        return rc;
    }

    fp = fopen(UTILITY_DEFAULT_CONFIG_PATH, "r");
    if (!fp) {
        if (errno == ENOENT) {
            return UTILITY_SUCCESS;
        }
        return UTILITY_ERROR;
    }
    rc = cfg_parse_stream(cfg, fp, NULL, NULL);
    fclose(fp);
    if (rc == UTILITY_SUCCESS) {
        cfg->loaded_base = 1;
    }
    return rc;
}

utility_error_t utility_tri_cfg_overlay_file(
    utility_tri_cfg_t *cfg,
    const char *path,
    utility_cfg_extra_kv_fn extra_cb,
    void *extra_ctx
) {
    FILE *fp;
    utility_error_t rc;

    if (!cfg || !path) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (cfg->cfg_state == (utility_i32_t)UTILITY_STATE_FAULT) {
        return UTILITY_ERR_SEC_FAULT_STATE;
    }
    fp = fopen(path, "r");
    if (!fp) {
        return UTILITY_ERROR;
    }
    rc = cfg_parse_stream(cfg, fp, extra_cb, extra_ctx);
    fclose(fp);
    if (rc == UTILITY_SUCCESS) {
        cfg->loaded_overlay = 1;
    }
    return rc;
}

utility_error_t utility_tri_cfg_load_stack(
    utility_tri_cfg_t *cfg,
    const char *base_path,
    const char *overlay_path,
    utility_cfg_extra_kv_fn extra_cb,
    void *extra_ctx
) {
    utility_error_t rc;

    if (!cfg) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (base_path) {
        rc = utility_tri_cfg_load_file(cfg, base_path);
    } else {
        rc = utility_tri_cfg_load_default(cfg);
    }
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }
    if (overlay_path) {
        rc = utility_tri_cfg_overlay_file(cfg, overlay_path, extra_cb, extra_ctx);
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
    }
    return UTILITY_SUCCESS;
}

utility_error_t utility_tri_cfg_resolve_paths(
    const utility_tri_cfg_t *cfg,
    utility_distro_id_t distro,
    utility_repo_paths_t *out_paths
) {
    char computed_base[UTILITY_CFG_PATH_MAX];
    char norm_root[UTILITY_CFG_PATH_MAX];
    const char *distro_leaf = NULL;
    const char *explicit_base = NULL;
    int is_explicit = 0;

    if (!cfg || !out_paths) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (cfg->cfg_state == (utility_i32_t)UTILITY_STATE_FAULT) {
        return UTILITY_ERR_SEC_FAULT_STATE;
    }
    memset(out_paths, 0, sizeof(*out_paths));

    switch (distro) {
        case UTILITY_DISTRO_DEBIAN:
            distro_leaf = "deb";
            explicit_base = cfg->debian_dir;
            is_explicit = cfg->explicit_debian_dir;
            break;
        case UTILITY_DISTRO_FEDORA:
            distro_leaf = "rpm";
            explicit_base = cfg->fedora_dir;
            is_explicit = cfg->explicit_fedora_dir;
            break;
        case UTILITY_DISTRO_ARCH:
            distro_leaf = "arch";
            explicit_base = cfg->arch_dir;
            is_explicit = cfg->explicit_arch_dir;
            break;
        default:
            return UTILITY_ERROR_INVALID_INPUT;
    }

    {
        const char *db_root = (cfg->arch_utils_db[0] != '\0')
                                  ? cfg->arch_utils_db
                                  : UTILITY_DEFAULT_ARCH_UTILS_DB;
        char derived_default[UTILITY_CFG_PATH_MAX];
        int direct_override = 0;

        derived_default[0] = '\0';
        (void)cfg_join_path(derived_default, sizeof(derived_default), db_root, distro_leaf);
        if (explicit_base && explicit_base[0] != '\0' &&
            strcmp(explicit_base, derived_default) != 0) {
            direct_override = 1;
        }

        if (is_explicit || direct_override) {
            if (!explicit_base || explicit_base[0] == '\0') {
                return UTILITY_ERROR_INVALID_INPUT;
            }
            cfg_copy_str(computed_base, sizeof(computed_base), explicit_base);
        } else {
            int is_live_root = 0;

            if (cfg->target_root[0] != '\0' &&
                cfg_normalize_path_lexical(cfg->target_root, norm_root, sizeof(norm_root)) == 0 &&
                strcmp(norm_root, "/") == 0) {
                is_live_root = 1;
            }

            if (is_live_root || cfg->target_root[0] == '\0') {
                /* Live root '/': use host arch-utils_db/{deb,rpm,arch} */
                if (cfg_join_path(computed_base, sizeof(computed_base), db_root, distro_leaf) != 0) {
                    return UTILITY_ERROR_BUFFER_OVERFLOW;
                }
            } else {
                /* Non-'/' target sysroot: re-anchor DB inside <sysroot>/<db_root>/{deb,rpm,arch} */
                char sysroot_db[UTILITY_CFG_PATH_MAX];
                size_t rlen;

                if (cfg_normalize_path_lexical(cfg->target_root, norm_root, sizeof(norm_root)) != 0) {
                    return UTILITY_ERROR_INVALID_INPUT;
                }
                rlen = strlen(norm_root);
                if (strncmp(db_root, norm_root, rlen) == 0 &&
                    (db_root[rlen] == '/' || db_root[rlen] == '\0')) {
                    cfg_copy_str(sysroot_db, sizeof(sysroot_db), db_root);
                } else {
                    if (cfg_join_path(sysroot_db, sizeof(sysroot_db), norm_root, db_root) != 0) {
                        return UTILITY_ERROR_BUFFER_OVERFLOW;
                    }
                }
                if (cfg_join_path(computed_base, sizeof(computed_base), sysroot_db, distro_leaf) != 0) {
                    return UTILITY_ERROR_BUFFER_OVERFLOW;
                }
            }
        }
    }

    cfg_copy_str(out_paths->base_dir, sizeof(out_paths->base_dir), computed_base);
    if (cfg_join_path(out_paths->pkginfo_bin, sizeof(out_paths->pkginfo_bin), computed_base, "pkginfo.bin") != 0 ||
        cfg_join_path(out_paths->autocomplete_bin, sizeof(out_paths->autocomplete_bin), computed_base, "autocomplete.bin") != 0 ||
        cfg_join_path(out_paths->installed_dir, sizeof(out_paths->installed_dir), computed_base, "installed") != 0 ||
        cfg_join_path(out_paths->cache_dir, sizeof(out_paths->cache_dir), computed_base, "cache") != 0 ||
        cfg_join_path(out_paths->installed_pkg_bin, sizeof(out_paths->installed_pkg_bin), computed_base, "installed_pkg.bin") != 0 ||
        cfg_join_path(out_paths->installed_autocomplete_bin, sizeof(out_paths->installed_autocomplete_bin), computed_base, "installed_autocomplete.bin") != 0 ||
        cfg_join_path(out_paths->pkgdeps_bin, sizeof(out_paths->pkgdeps_bin), computed_base, "pkgdeps.bin") != 0) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }

    return UTILITY_SUCCESS;
}

utility_error_t utility_tri_cfg_check_live_root(
    const utility_tri_cfg_t *cfg,
    int *out_is_live_root
) {
    char lexical[UTILITY_CFG_PATH_MAX];
    struct stat st_root;
    struct stat st_target;
    const char *env_val;
    int is_root = 0;

    if (out_is_live_root) {
        *out_is_live_root = 0;
    }
    if (!cfg) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (cfg->cfg_state == (utility_i32_t)UTILITY_STATE_FAULT) {
        return UTILITY_ERR_SEC_FAULT_STATE;
    }
    if (cfg->target_root[0] == '\0') {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    if (cfg_normalize_path_lexical(cfg->target_root, lexical, sizeof(lexical)) != 0) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (strcmp(lexical, "/") == 0) {
        is_root = 1;
    } else if (stat("/", &st_root) == 0 && stat(cfg->target_root, &st_target) == 0) {
        if (st_target.st_dev == st_root.st_dev && st_target.st_ino == st_root.st_ino) {
            is_root = 1;
        }
    }

    if (out_is_live_root) {
        *out_is_live_root = is_root;
    }

    if (is_root) {
        env_val = getenv(UTILITY_LIVE_ROOT_ENV_VAR);
        if (!cfg->allow_live_root || !env_val || strcmp(env_val, "1") != 0) {
            return UTILITY_ERR_LIVE_ROOT_BLOCKED;
        }
    }

    return UTILITY_SUCCESS;
}

int utility_tri_cfg_is_faulted(const utility_tri_cfg_t *cfg) {
    if (!cfg) {
        return 1;
    }
    return (cfg->cfg_state == (utility_i32_t)UTILITY_STATE_FAULT) ? 1 : 0;
}

utility_error_t utility_tri_cfg_check_confinement(
    const utility_tri_cfg_t *cfg,
    const char *path
) {
    const char *root;
    if (!cfg || !path) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (cfg->cfg_state == (utility_i32_t)UTILITY_STATE_FAULT) {
        return UTILITY_ERR_SEC_FAULT_STATE;
    }
    if (path[0] != '/' || strlen(path) >= UTILITY_CFG_PATH_MAX || cfg_has_ctrl_bytes(path)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (cfg_has_dotdot_segment(path)) {
        return UTILITY_ERR_SEC_TRAVERSAL;
    }
    root = (cfg->arch_utils_dir[0] != '\0')
               ? cfg->arch_utils_dir
               : UTILITY_DEFAULT_ARCH_UTILS_DIR;
    if (cfg_has_prefix_boundary(path, root)) {
        return cfg_audit_symlinks_under_root(path, root);
    }
    if (cfg_has_prefix_boundary(path, "/tmp")) {
        return cfg_audit_symlinks_under_root(path, "/tmp");
    }
    if (cfg_has_prefix_boundary(path, "/mnt/arch-utils")) {
        return cfg_audit_symlinks_under_root(path, "/mnt/arch-utils");
    }
    return UTILITY_ERR_SEC_TRAVERSAL;
}

static utility_error_t cfg_audit_cli_root_symlinks(const char *expanded) {
    char cur[UTILITY_CFG_PATH_MAX];
    char resolved[UTILITY_CFG_PATH_MAX];
    size_t plen;
    size_t pos;

    if (!expanded || expanded[0] != '/') {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    plen = strlen(expanded);
    if (plen >= sizeof(cur)) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }

    pos = 0U;
    while (pos < plen) {
        struct stat st;
        size_t next_pos = pos;

        while (next_pos < plen && expanded[next_pos] == '/') {
            next_pos++;
        }
        if (next_pos >= plen) {
            break;
        }
        while (next_pos < plen && expanded[next_pos] != '/') {
            next_pos++;
        }

        memcpy(cur, expanded, next_pos);
        cur[next_pos] = '\0';
        if (lstat(cur, &st) == 0 && S_ISLNK(st.st_mode)) {
            if (realpath(cur, resolved) == NULL) {
                return UTILITY_ERR_SEC_SYMLINK_ESCAPE;
            }
            if (strcmp(resolved, "/") == 0 || cfg_is_forbidden_system_root(resolved)) {
                return UTILITY_ERR_SEC_SYMLINK_ESCAPE;
            }
        }
        pos = next_pos;
    }

    return UTILITY_SUCCESS;
}

utility_error_t utility_tri_cfg_set_cli_root(
    utility_tri_cfg_t *cfg,
    const char *raw_root
) {
    char expanded[UTILITY_CFG_PATH_MAX];
    struct stat st_root;
    struct stat st_target;
    utility_error_t rc;

    if (!cfg || !raw_root) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (cfg->cfg_state == (utility_i32_t)UTILITY_STATE_FAULT) {
        return UTILITY_ERR_SEC_FAULT_STATE;
    }
    if (cfg_check_safe_path_value(raw_root) != 0) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (cfg_has_dotdot_segment(raw_root)) {
        return UTILITY_ERR_SEC_TRAVERSAL;
    }

    rc = utility_tri_cfg_expand_path(raw_root, expanded, sizeof(expanded));
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }
    if (expanded[0] != '/' || cfg_has_ctrl_bytes(expanded)) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (cfg_has_dotdot_segment(expanded)) {
        return UTILITY_ERR_SEC_TRAVERSAL;
    }

    if (strcmp(expanded, "/") == 0) {
        /* Live-root "/" writes remain hard-gated by utility_tri_cfg_check_live_root() */
        cfg_copy_str(cfg->target_root, sizeof(cfg->target_root), "/");
        cfg_copy_str(cfg->install_dir, sizeof(cfg->install_dir), "/");
        return UTILITY_SUCCESS;
    }

    if (cfg_is_forbidden_system_root(expanded)) {
        return UTILITY_ERR_SEC_TRAVERSAL;
    }

    rc = cfg_audit_cli_root_symlinks(expanded);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    /* Block disguised live-root alias (e.g. symlink or bind pointing to host "/") */
    if (stat("/", &st_root) == 0 && stat(expanded, &st_target) == 0) {
        if (st_target.st_dev == st_root.st_dev && st_target.st_ino == st_root.st_ino) {
            return UTILITY_ERR_SEC_SYMLINK_ESCAPE;
        }
    }

    cfg_copy_str(cfg->target_root, sizeof(cfg->target_root), expanded);
    cfg_copy_str(cfg->install_dir, sizeof(cfg->install_dir), expanded);
    return UTILITY_SUCCESS;
}
