/******************************************************************************
 * Filename:    crackpkg_builder.c
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Pure-C PKGBUILD parser, .SRCINFO generator, Layer 0 HTTP/local
 *              source fetcher + SHA-256 verifier, and root-capable isolated
 *              subshell executor (prepare -> build -> check -> package).
 *              Works identically as root (UID 0) or non-root without fakeroot.
 * LICENSE:     GPL v3
 ******************************************************************************/

#include "crackpkg.h"
#include "utility_digestion.h"
#include "utility_network.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>

static int cp_mkdir_p(const char *dir_path) {
    char tmp[1024];
    char *p;
    size_t len;

    if (!dir_path || dir_path[0] == '\0') return 0;
    len = strlen(dir_path);
    if (len >= sizeof(tmp)) return -1;
    memcpy(tmp, dir_path, len + 1U);
    if (len > 1U && tmp[len - 1U] == '/') tmp[len - 1U] = '\0';

    for (p = tmp + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
    return 0;
}

static char *cp_skip_ws(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    return s;
}

static void cp_rtrim(char *s) {
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1U])) {
        s[--n] = '\0';
    }
}

static void cp_strip_quotes(char *s) {
    size_t n;
    cp_rtrim(s);
    n = strlen(s);
    if (n >= 2U && ((s[0] == '"' && s[n - 1U] == '"') ||
                    (s[0] == '\'' && s[n - 1U] == '\''))) {
        memmove(s, s + 1U, n - 2U);
        s[n - 2U] = '\0';
    }
}

static void cp_expand_vars(const crackpkg_recipe_t *r, const char *in, char *out, size_t out_sz) {
    size_t o = 0;
    const char *p = in;
    while (*p != '\0' && o + 1U < out_sz) {
        if (*p == '$') {
            const char *rep = NULL;
            size_t adv = 0;
            if (strncmp(p, "${pkgname}", 10) == 0) { rep = r->pkgname; adv = 10; }
            else if (strncmp(p, "$pkgname", 8) == 0 && !isalnum((unsigned char)p[8]) && p[8] != '_') { rep = r->pkgname; adv = 8; }
            else if (strncmp(p, "${pkgver}", 9) == 0) { rep = r->pkgver; adv = 9; }
            else if (strncmp(p, "$pkgver", 7) == 0 && !isalnum((unsigned char)p[7]) && p[7] != '_') { rep = r->pkgver; adv = 7; }
            else if (strncmp(p, "${pkgrel}", 9) == 0) { rep = r->pkgrel; adv = 9; }
            else if (strncmp(p, "$pkgrel", 7) == 0 && !isalnum((unsigned char)p[7]) && p[7] != '_') { rep = r->pkgrel; adv = 7; }
            if (rep) {
                size_t rlen = strlen(rep);
                if (o + rlen >= out_sz) rlen = out_sz - 1U - o;
                memcpy(out + o, rep, rlen);
                o += rlen;
                p += adv;
                continue;
            }
        }
        out[o++] = *p++;
    }
    out[o] = '\0';
}

static void cp_push_array_item(
    crackpkg_recipe_t *r,
    const char *key,
    const char *val
) {
    char expanded[CRACKPKG_MAX_STR];
    if (!val || val[0] == '\0') return;
    cp_expand_vars(r, val, expanded, sizeof(expanded));

    if (strcmp(key, "arch") == 0 && r->arch_count < CRACKPKG_MAX_ARCH) {
        strncpy(r->arch[r->arch_count], expanded, sizeof(r->arch[0]) - 1U);
        r->arch[r->arch_count][sizeof(r->arch[0]) - 1U] = '\0';
        r->arch_count++;
    } else if (strcmp(key, "license") == 0 && r->license_count < CRACKPKG_MAX_ARCH) {
        strncpy(r->license[r->license_count], expanded, sizeof(r->license[0]) - 1U);
        r->license[r->license_count][sizeof(r->license[0]) - 1U] = '\0';
        r->license_count++;
    } else if (strcmp(key, "depends") == 0 && r->depends_count < CRACKPKG_MAX_ARRAY) {
        strncpy(r->depends[r->depends_count], expanded, sizeof(r->depends[0]) - 1U);
        r->depends[r->depends_count][sizeof(r->depends[0]) - 1U] = '\0';
        r->depends_count++;
    } else if (strcmp(key, "makedepends") == 0 && r->makedepends_count < CRACKPKG_MAX_ARRAY) {
        strncpy(r->makedepends[r->makedepends_count], expanded, sizeof(r->makedepends[0]) - 1U);
        r->makedepends[r->makedepends_count][sizeof(r->makedepends[0]) - 1U] = '\0';
        r->makedepends_count++;
    } else if (strcmp(key, "backup") == 0 && r->backup_count < CRACKPKG_MAX_ARRAY) {
        strncpy(r->backup[r->backup_count], expanded, sizeof(r->backup[0]) - 1U);
        r->backup[r->backup_count][sizeof(r->backup[0]) - 1U] = '\0';
        r->backup_count++;
    } else if (strcmp(key, "source") == 0 && r->source_count < CRACKPKG_MAX_ARRAY) {
        strncpy(r->source[r->source_count], expanded, sizeof(r->source[0]) - 1U);
        r->source[r->source_count][sizeof(r->source[0]) - 1U] = '\0';
        r->source_count++;
    } else if (strcmp(key, "sha256sums") == 0 && r->sha256sums_count < CRACKPKG_MAX_ARRAY) {
        strncpy(r->sha256sums[r->sha256sums_count], expanded, sizeof(r->sha256sums[0]) - 1U);
        r->sha256sums[r->sha256sums_count][sizeof(r->sha256sums[0]) - 1U] = '\0';
        r->sha256sums_count++;
    }
}

/* Parse quoted or unquoted tokens inside a bash array body; returns 1 when closing ')' seen */
static int cp_parse_array_fragment(
    crackpkg_recipe_t *r,
    const char *key,
    const char *frag
) {
    const char *p = frag;
    while (*p != '\0') {
        char tok[CRACKPKG_MAX_STR];
        size_t tlen = 0;

        while (*p && isspace((unsigned char)*p)) p++;
        if (*p == '\0' || *p == '#') break;
        if (*p == ')') return 1;

        if (*p == '\'' || *p == '"') {
            char q = *p++;
            while (*p && *p != q) {
                if (q == '"' && *p == '\\' && p[1] != '\0') p++;
                if (tlen + 1U < sizeof(tok)) tok[tlen++] = *p;
                p++;
            }
            if (*p == q) p++;
            tok[tlen] = '\0';
            cp_push_array_item(r, key, tok);
        } else {
            while (*p && !isspace((unsigned char)*p) && *p != ')' && *p != '#') {
                if (tlen + 1U < sizeof(tok)) tok[tlen++] = *p;
                p++;
            }
            tok[tlen] = '\0';
            if (tlen > 0) {
                cp_push_array_item(r, key, tok);
            }
            if (*p == ')') return 1;
        }
    }
    return 0;
}

static int cp_is_known_array_key(const char *key) {
    return (strcmp(key, "arch") == 0 ||
            strcmp(key, "license") == 0 ||
            strcmp(key, "depends") == 0 ||
            strcmp(key, "makedepends") == 0 ||
            strcmp(key, "backup") == 0 ||
            strcmp(key, "source") == 0 ||
            strcmp(key, "sha256sums") == 0);
}

int crackpkg_parse_pkgbuild(const char *path, crackpkg_recipe_t *out) {
    FILE *fp;
    char line[2048];
    char active_arr_key[32];
    int in_func = 0;
    int brace_depth = 0;

    if (!path || !out) return -1;
    memset(out, 0, sizeof(*out));
    active_arr_key[0] = '\0';

    fp = fopen(path, "rb");
    if (!fp) return -1;

    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        char *p = cp_skip_ws(line);
        cp_rtrim(p);

        if (p[0] == '\0' || p[0] == '#') continue;

        /* Track function definitions (prepare/build/check/package) */
        if (!in_func && active_arr_key[0] == '\0') {
            if (strncmp(p, "prepare()", 9) == 0 || strncmp(p, "function prepare", 16) == 0) {
                out->has_prepare = 1;
                in_func = 1;
            } else if (strncmp(p, "build()", 7) == 0 || strncmp(p, "function build", 14) == 0) {
                out->has_build = 1;
                in_func = 1;
            } else if (strncmp(p, "check()", 7) == 0 || strncmp(p, "function check", 14) == 0) {
                out->has_check = 1;
                in_func = 1;
            } else if (strncmp(p, "package()", 9) == 0 || strncmp(p, "function package", 16) == 0) {
                out->has_package = 1;
                in_func = 1;
            }
            if (in_func) {
                const char *c;
                brace_depth = 0;
                for (c = p; *c != '\0'; c++) {
                    if (*c == '{') brace_depth++;
                    else if (*c == '}') brace_depth--;
                }
                if (brace_depth <= 0 && strchr(p, '}') != NULL) {
                    in_func = 0;
                }
                continue;
            }
        } else if (in_func) {
            const char *c;
            for (c = p; *c != '\0'; c++) {
                if (*c == '{') brace_depth++;
                else if (*c == '}') brace_depth--;
            }
            if (brace_depth <= 0) {
                in_func = 0;
            }
            continue;
        }

        /* Continuation of multi-line bash array */
        if (active_arr_key[0] != '\0') {
            if (cp_parse_array_fragment(out, active_arr_key, p)) {
                active_arr_key[0] = '\0';
            }
            continue;
        }

        /* Key=Value or Key=(...) assignment */
        {
            char *eq = strchr(p, '=');
            if (!eq || eq == p) continue;
            *eq = '\0';
            {
                char *key = p;
                char *val = cp_skip_ws(eq + 1);
                cp_rtrim(key);

                if (val[0] == '(' && cp_is_known_array_key(key)) {
                    if (!cp_parse_array_fragment(out, key, val + 1)) {
                        strncpy(active_arr_key, key, sizeof(active_arr_key) - 1U);
                        active_arr_key[sizeof(active_arr_key) - 1U] = '\0';
                    }
                    continue;
                }

                /* Strip inline comment outside quotes */
                {
                    char *c;
                    int in_sq = 0, in_dq = 0;
                    for (c = val; *c != '\0'; c++) {
                        if (*c == '\'' && !in_dq) in_sq = !in_sq;
                        else if (*c == '"' && !in_sq) in_dq = !in_dq;
                        else if (*c == '#' && !in_sq && !in_dq) {
                            *c = '\0';
                            break;
                        }
                    }
                }
                cp_strip_quotes(val);

                if (strcmp(key, "pkgname") == 0) {
                    strncpy(out->pkgname, val, sizeof(out->pkgname) - 1U);
                } else if (strcmp(key, "pkgver") == 0) {
                    strncpy(out->pkgver, val, sizeof(out->pkgver) - 1U);
                } else if (strcmp(key, "pkgrel") == 0) {
                    strncpy(out->pkgrel, val, sizeof(out->pkgrel) - 1U);
                } else if (strcmp(key, "epoch") == 0) {
                    strncpy(out->epoch, val, sizeof(out->epoch) - 1U);
                } else if (strcmp(key, "pkgdesc") == 0) {
                    strncpy(out->pkgdesc, val, sizeof(out->pkgdesc) - 1U);
                } else if (strcmp(key, "url") == 0) {
                    strncpy(out->url, val, sizeof(out->url) - 1U);
                } else if (strcmp(key, "install") == 0) {
                    strncpy(out->install_script, val, sizeof(out->install_script) - 1U);
                }
            }
        }
    }

    fclose(fp);

    if (out->pkgrel[0] == '\0') {
        strcpy(out->pkgrel, "1");
    }
    if (out->arch_count == 0) {
        strcpy(out->arch[0], "x86_64");
        out->arch_count = 1;
    }
    return (out->pkgname[0] != '\0' && out->pkgver[0] != '\0') ? 0 : -1;
}

void crackpkg_print_srcinfo(const crackpkg_recipe_t *r, FILE *out) {
    size_t i;
    if (!r || !out) return;

    fprintf(out, "pkgbase = %s\n", r->pkgname);
    if (r->pkgdesc[0] != '\0') fprintf(out, "\tpkgdesc = %s\n", r->pkgdesc);
    fprintf(out, "\tpkgver = %s\n", r->pkgver);
    fprintf(out, "\tpkgrel = %s\n", r->pkgrel);
    if (r->epoch[0] != '\0' && strcmp(r->epoch, "0") != 0) {
        fprintf(out, "\tepoch = %s\n", r->epoch);
    }
    if (r->url[0] != '\0') fprintf(out, "\turl = %s\n", r->url);
    if (r->install_script[0] != '\0') fprintf(out, "\tinstall = %s\n", r->install_script);

    for (i = 0; i < r->arch_count; i++)        fprintf(out, "\tarch = %s\n", r->arch[i]);
    for (i = 0; i < r->license_count; i++)     fprintf(out, "\tlicense = %s\n", r->license[i]);
    for (i = 0; i < r->makedepends_count; i++) fprintf(out, "\tmakedepends = %s\n", r->makedepends[i]);
    for (i = 0; i < r->depends_count; i++)     fprintf(out, "\tdepends = %s\n", r->depends[i]);
    for (i = 0; i < r->backup_count; i++)      fprintf(out, "\tbackup = %s\n", r->backup[i]);
    for (i = 0; i < r->source_count; i++)      fprintf(out, "\tsource = %s\n", r->source[i]);
    for (i = 0; i < r->sha256sums_count; i++)  fprintf(out, "\tsha256sums = %s\n", r->sha256sums[i]);
    fprintf(out, "\npkgname = %s\n", r->pkgname);
}

static int cp_copy_file(const char *src_path, const char *dst_path) {
    int in_fd, out_fd;
    unsigned char buf[16384];
    ssize_t n;

    in_fd = open(src_path, O_RDONLY);
    if (in_fd < 0) return -1;
    out_fd = open(dst_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out_fd < 0) {
        close(in_fd);
        return -1;
    }
    while ((n = read(in_fd, buf, sizeof(buf))) > 0) {
        ssize_t off = 0;
        while (off < n) {
            ssize_t w = write(out_fd, buf + off, (size_t)(n - off));
            if (w <= 0) {
                close(in_fd);
                close(out_fd);
                return -1;
            }
            off += w;
        }
    }
    close(in_fd);
    close(out_fd);
    return (n < 0) ? -1 : 0;
}

int crackpkg_fetch_and_verify_sources(
    const crackpkg_recipe_t *r,
    const char *pkgbuild_dir,
    const char *srcdir,
    const utility_tri_cfg_t *cfg,
    int skip_checksums,
    int verbose
) {
    size_t i;

    if (!r || !srcdir) return -1;
    if (cp_mkdir_p(srcdir) != 0) return -1;

    for (i = 0; i < r->source_count; i++) {
        const char *entry = r->source[i];
        const char *sep = strstr(entry, "::");
        const char *uri = sep ? (sep + 2) : entry;
        char fname[256];
        char dst_path[1024];

        if (sep) {
            size_t flen = (size_t)(sep - entry);
            if (flen >= sizeof(fname)) flen = sizeof(fname) - 1U;
            memcpy(fname, entry, flen);
            fname[flen] = '\0';
        } else {
            const char *slash = strrchr(uri, '/');
            const char *base = slash ? (slash + 1) : uri;
            strncpy(fname, base, sizeof(fname) - 1U);
            fname[sizeof(fname) - 1U] = '\0';
        }

        if (snprintf(dst_path, sizeof(dst_path), "%s/%s", srcdir, fname) >= (int)sizeof(dst_path)) {
            return -1;
        }

        if (strncmp(uri, "http://", 7) == 0 || strncmp(uri, "https://", 8) == 0) {
            utility_dl_job_t job;
            utility_error_t rc;
            memset(&job, 0, sizeof(job));
            job.url = uri;
            job.dest_path = dst_path;
            if (!skip_checksums && i < r->sha256sums_count &&
                strcmp(r->sha256sums[i], "SKIP") != 0 && strlen(r->sha256sums[i]) == 64U) {
                job.expected_sha256 = r->sha256sums[i];
            }
            if (verbose) {
                printf("[crackpkg] Fetching %s -> %s\n", uri, dst_path);
            }
            rc = utility_repo_download_multiple(cfg, &job, 1U, NULL, NULL);
            if (rc != UTILITY_SUCCESS || job.result != UTILITY_SUCCESS) {
                fprintf(stderr, "[crackpkg] Failed to fetch source '%s' (code %d)\n",
                        uri, (int)(rc != UTILITY_SUCCESS ? rc : job.result));
                return -1;
            }
        } else {
            char local_src[1024];
            if (uri[0] == '/') {
                strncpy(local_src, uri, sizeof(local_src) - 1U);
                local_src[sizeof(local_src) - 1U] = '\0';
            } else {
                if (snprintf(local_src, sizeof(local_src), "%s/%s",
                             pkgbuild_dir ? pkgbuild_dir : ".", uri) >= (int)sizeof(local_src)) {
                    return -1;
                }
            }
            if (verbose) {
                printf("[crackpkg] Staging local source %s -> %s\n", local_src, dst_path);
            }
            if (cp_copy_file(local_src, dst_path) != 0) {
                fprintf(stderr, "[crackpkg] Failed to stage local source '%s'\n", local_src);
                return -1;
            }
        }

        if (!skip_checksums && i < r->sha256sums_count &&
            strcmp(r->sha256sums[i], "SKIP") != 0 && r->sha256sums[i][0] != '\0') {
            char actual_hex[65];
            if (utility_digest_file_sha256(dst_path, actual_hex) != UTILITY_MATTER_OK) {
                fprintf(stderr, "[crackpkg] Failed to compute SHA-256 for '%s'\n", dst_path);
                return -1;
            }
            if (strcmp(actual_hex, r->sha256sums[i]) != 0) {
                fprintf(stderr, "[crackpkg] SHA-256 mismatch for '%s':\n  expected: %s\n  actual:   %s\n",
                        fname, r->sha256sums[i], actual_hex);
                return -1;
            }
            if (verbose) {
                printf("[crackpkg] SHA-256 OK: %s\n", fname);
            }
        }
    }

    return 0;
}

int crackpkg_run_build(
    const crackpkg_recipe_t *r,
    const char *pkgbuild_path,
    const char *srcdir,
    const char *pkgdir,
    const char *carch,
    const char *chost,
    int no_check,
    int verbose
) {
    char abs_pb[1024];
    char script[4096];
    pid_t pid;
    int status = 0;

    if (!r || !pkgbuild_path || !srcdir || !pkgdir) return -1;
    if (cp_mkdir_p(srcdir) != 0 || cp_mkdir_p(pkgdir) != 0) return -1;

    if (!realpath(pkgbuild_path, abs_pb)) {
        strncpy(abs_pb, pkgbuild_path, sizeof(abs_pb) - 1U);
        abs_pb[sizeof(abs_pb) - 1U] = '\0';
    }

    /*
     * Root-capable build script (explicitly permits UID 0 without fakeroot!).
     * Sources PKGBUILD in an isolated /bin/sh -e subshell and runs defined phases.
     */
    snprintf(
        script,
        sizeof(script),
        "set -e\n"
        ". '%s'\n"
        "%s"
        "%s"
        "%s"
        "%s",
        abs_pb,
        r->has_prepare ? "cd \"$srcdir\" && prepare\n" : "",
        r->has_build   ? "cd \"$srcdir\" && build\n"   : "",
        (r->has_check && !no_check) ? "cd \"$srcdir\" && check\n" : "",
        r->has_package ? "cd \"$srcdir\" && package\n" : ""
    );

    if (verbose) {
        printf("[crackpkg] Executing PKGBUILD phases (uid=%u, CARCH=%s, pkgdir=%s)...\n",
               (unsigned)geteuid(), carch ? carch : "x86_64", pkgdir);
    }

    pid = fork();
    if (pid < 0) {
        fprintf(stderr, "[crackpkg] fork() failed: %s\n", strerror(errno));
        return -1;
    }
    if (pid == 0) {
        setenv("srcdir", srcdir, 1);
        setenv("pkgdir", pkgdir, 1);
        setenv("pkgname", r->pkgname, 1);
        setenv("pkgver", r->pkgver, 1);
        setenv("pkgrel", r->pkgrel, 1);
        setenv("CARCH", (carch && carch[0]) ? carch : "x86_64", 1);
        setenv("CHOST", (chost && chost[0]) ? chost : "x86_64-pc-linux-gnu", 1);
        if (chdir(srcdir) != 0) {
            _exit(126);
        }
        if (access("/bin/bash", X_OK) == 0) {
            execl("/bin/bash", "bash", "-e", "-c", script, (char *)NULL);
        } else if (access("/usr/bin/bash", X_OK) == 0) {
            execl("/usr/bin/bash", "bash", "-e", "-c", script, (char *)NULL);
        }
        execl("/bin/sh", "sh", "-e", "-c", script, (char *)NULL);
        _exit(127);
    }

    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return -1;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "[crackpkg] Build subshell failed (exit=%d)\n",
                WIFEXITED(status) ? WEXITSTATUS(status) : -1);
        return -1;
    }
    return 0;
}
