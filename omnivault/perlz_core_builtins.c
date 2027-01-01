/******************************************************************************
- Filename:    perlz_core_builtins.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Stage-1 Full miniperl Built-in Functions:
               substr, index, rindex, lc, uc, lcfirst, ucfirst, chop, chr, ord,
               hex, oct, int, abs, sprintf, pack/unpack, quotemeta, reverse,
               scalar, ref, caller, warn, binmode, read, seek, tell, eof,
               opendir/readdir/closedir, stat/lstat, file tests (-e..-l),
               mkdir/rmdir/unlink/rename/chdir/getcwd, splice.
               Pure ANSI C89, zero <ctype.h>, zero external libs.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>

#include "perlz_core_builtins.h"

/* --- ASCII Helpers (zero <ctype.h>) --- */
static unsigned char bi_tolower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c - 'A' + 'a') : c;
}

static unsigned char bi_toupper(unsigned char c) {
    return (c >= 'a' && c <= 'z') ? (unsigned char)(c - 'a' + 'A') : c;
}

static int bi_is_alnum(unsigned char c) {
    return ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_') ? 1 : 0;
}

static int bi_hex_digit(unsigned char c) {
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    return -1;
}

static int bi_to_cstr(perlz_thr_t *thr, const perlz_val_t *v, char *buf, size_t cap) {
    char tmp[64];
    utility_slice_t sl;
    if (!v || !buf || cap == 0U) return -1;
    (void)perlz_val_to_str_view(thr, v, tmp, &sl);
    if (sl.len >= cap) return -1;
    if (sl.len > 0U && memchr(sl.data, '\0', sl.len) != NULL) return -1;
    if (sl.len > 0U) memcpy(buf, sl.data, sl.len);
    buf[sl.len] = '\0';
    return 0;
}

static utility_i64_t bi_as_i64(const perlz_val_t *v) {
    int is_fl = 0;
    utility_i64_t iv = 0;
    double fv = 0.0;
    if (!v) return 0;
    if (v->tag == (utility_u32_t)PERLZ_VAL_INT) return v->u.i;
    if (v->tag == (utility_u32_t)PERLZ_VAL_UINT) return (utility_i64_t)v->u.u64;
    if (perlz_val_to_num(v, &is_fl, &iv, &fv) != 0) return 0;
    return is_fl ? (utility_i64_t)fv : iv;
}

static double bi_as_f64(const perlz_val_t *v) {
    int is_fl = 0;
    utility_i64_t iv = 0;
    double fv = 0.0;
    if (!v) return 0.0;
    if (v->tag == (utility_u32_t)PERLZ_VAL_FLOAT) return v->u.f;
    if (perlz_val_to_num(v, &is_fl, &iv, &fv) != 0) return 0.0;
    return is_fl ? fv : (double)iv;
}

void perlz_dir_close_all(perlz_thr_t *thr) {
    utility_u32_t i;
    if (!thr) return;
    for (i = 0U; i < PERLZ_MAX_OPEN_DIRS; i++) {
        if (thr->open_dirs[i] != NULL) {
            (void)closedir(thr->open_dirs[i]);
            thr->open_dirs[i] = NULL;
        }
    }
}

/* --- sprintf formatter (safe bounded C89 implementation) --- */
static int bi_do_sprintf(
    perlz_thr_t *thr,
    const perlz_val_t *args,
    utility_u32_t argc,
    perlz_val_t *out_ret
) {
    char tmp_fmt[64];
    utility_slice_t fmt;
    perlz_strbuf_t sb;
    size_t i = 0U;
    utility_u32_t aidx = 1U;
    int rc;

    if (argc < 1U) {
        *out_ret = perlz_val_str_borrowed("", 0U);
        return 0;
    }
    (void)perlz_val_to_str_view(thr, &args[0], tmp_fmt, &fmt);
    perlz_strbuf_init(&sb);

    while (i < fmt.len) {
        if (fmt.data[i] != '%') {
            (void)perlz_strbuf_append(&sb, fmt.data + i, 1U, 4U * 1024U * 1024U);
            i++;
            continue;
        }
        if (i + 1U < fmt.len && fmt.data[i + 1U] == '%') {
            (void)perlz_strbuf_append(&sb, "%", 1U, 4U * 1024U * 1024U);
            i += 2U;
            continue;
        }
        {
            char spec[32];
            size_t sp = 0U;
            char conv = '\0';
            spec[sp++] = '%';
            i++;
            while (i < fmt.len && sp < sizeof(spec) - 4U) {
                char c = fmt.data[i++];
                if (c == 'd' || c == 'i' || c == 'u' || c == 'x' || c == 'X' ||
                    c == 'o' || c == 'f' || c == 'g' || c == 'e' || c == 's' || c == 'c') {
                    conv = c;
                    break;
                }
                if (c == '-' || c == '+' || c == ' ' || c == '0' || c == '#' ||
                    c == '.' || (c >= '0' && c <= '9')) {
                    spec[sp++] = c;
                } else if (c == 'l') {
                    /* ignore redundant length modifier; we promote below */
                } else {
                    break;
                }
            }
            if (conv == 's') {
                char ts[64];
                utility_slice_t sv = utility_slice_empty();
                if (aidx < argc) {
                    (void)perlz_val_to_str_view(thr, &args[aidx++], ts, &sv);
                }
                if (sp == 1U) {
                    (void)perlz_strbuf_append(&sb, sv.data ? sv.data : "", sv.len, 4U * 1024U * 1024U);
                } else {
                    char fbuf[512];
                    char cstr[256];
                    size_t cl = (sv.len < sizeof(cstr) - 1U) ? sv.len : (sizeof(cstr) - 1U);
                    int n;
                    if (cl > 0U) memcpy(cstr, sv.data, cl);
                    cstr[cl] = '\0';
                    spec[sp++] = 's';
                    spec[sp] = '\0';
                    n = snprintf(fbuf, sizeof(fbuf), spec, cstr);
                    if (n > 0) (void)perlz_strbuf_append(&sb, fbuf, (size_t)n, 4U * 1024U * 1024U);
                }
            } else if (conv == 'd' || conv == 'i') {
                char fbuf[128];
                long v = (aidx < argc) ? (long)bi_as_i64(&args[aidx++]) : 0L;
                int n;
                spec[sp++] = 'l';
                spec[sp++] = conv;
                spec[sp] = '\0';
                n = snprintf(fbuf, sizeof(fbuf), spec, v);
                if (n > 0) (void)perlz_strbuf_append(&sb, fbuf, (size_t)n, 4U * 1024U * 1024U);
            } else if (conv == 'u' || conv == 'x' || conv == 'X' || conv == 'o') {
                char fbuf[128];
                unsigned long v = (aidx < argc) ? (unsigned long)bi_as_i64(&args[aidx++]) : 0UL;
                int n;
                spec[sp++] = 'l';
                spec[sp++] = conv;
                spec[sp] = '\0';
                n = snprintf(fbuf, sizeof(fbuf), spec, v);
                if (n > 0) (void)perlz_strbuf_append(&sb, fbuf, (size_t)n, 4U * 1024U * 1024U);
            } else if (conv == 'f' || conv == 'g' || conv == 'e') {
                char fbuf[128];
                double v = (aidx < argc) ? bi_as_f64(&args[aidx++]) : 0.0;
                int n;
                spec[sp++] = conv;
                spec[sp] = '\0';
                n = snprintf(fbuf, sizeof(fbuf), spec, v);
                if (n > 0) (void)perlz_strbuf_append(&sb, fbuf, (size_t)n, 4U * 1024U * 1024U);
            } else if (conv == 'c') {
                char ch = (char)((aidx < argc) ? (bi_as_i64(&args[aidx++]) & 0xFF) : 0);
                (void)perlz_strbuf_append(&sb, &ch, 1U, 4U * 1024U * 1024U);
            }
        }
    }

    rc = perlz_val_str_owned(thr, sb.data ? sb.data : "", sb.len, out_ret);
    perlz_strbuf_free(&sb);
    return rc;
}

/* --- pack() / unpack() core binary formats (C,c,S,s,L,l,Q,q,n,N,v,V,a,A,Z,H,h) --- */
static int bi_do_pack(
    perlz_thr_t *thr,
    const perlz_val_t *args,
    utility_u32_t argc,
    perlz_val_t *out_ret
) {
    char tbuf[64];
    utility_slice_t tmpl;
    perlz_strbuf_t sb;
    size_t i = 0U;
    utility_u32_t aidx = 1U;
    int rc;

    if (argc < 1U) {
        *out_ret = perlz_val_str_borrowed("", 0U);
        return 0;
    }
    (void)perlz_val_to_str_view(thr, &args[0], tbuf, &tmpl);
    perlz_strbuf_init(&sb);

    while (i < tmpl.len) {
        char code = tmpl.data[i++];
        size_t count = 1U;
        int star = 0;

        if (code == ' ' || code == '\t' || code == '\n') continue;
        if (i < tmpl.len && tmpl.data[i] == '*') {
            star = 1;
            i++;
        } else if (i < tmpl.len && tmpl.data[i] >= '0' && tmpl.data[i] <= '9') {
            count = 0U;
            while (i < tmpl.len && tmpl.data[i] >= '0' && tmpl.data[i] <= '9') {
                count = count * 10U + (size_t)(tmpl.data[i++] - '0');
            }
        }

        if (code == 'a' || code == 'A' || code == 'Z') {
            char ts[64];
            utility_slice_t sv = utility_slice_empty();
            size_t take;
            char pad = (code == 'A') ? ' ' : '\0';
            if (aidx < argc) (void)perlz_val_to_str_view(thr, &args[aidx++], ts, &sv);
            if (star) count = sv.len + ((code == 'Z') ? 1U : 0U);
            take = (sv.len < count) ? sv.len : count;
            if (take > 0U) (void)perlz_strbuf_append(&sb, sv.data, take, 4U * 1024U * 1024U);
            while (take < count) {
                (void)perlz_strbuf_append(&sb, &pad, 1U, 4U * 1024U * 1024U);
                take++;
            }
        } else if (code == 'H' || code == 'h') {
            char ts[64];
            utility_slice_t sv = utility_slice_empty();
            size_t nibs;
            size_t k;
            if (aidx < argc) (void)perlz_val_to_str_view(thr, &args[aidx++], ts, &sv);
            nibs = star ? sv.len : count;
            for (k = 0U; k < nibs; k += 2U) {
                int n1 = (k < sv.len) ? bi_hex_digit((unsigned char)sv.data[k]) : 0;
                int n2 = (k + 1U < sv.len && k + 1U < nibs) ? bi_hex_digit((unsigned char)sv.data[k + 1U]) : 0;
                unsigned char b;
                if (n1 < 0) n1 = 0;
                if (n2 < 0) n2 = 0;
                b = (code == 'H') ? (unsigned char)((n1 << 4) | n2) : (unsigned char)((n2 << 4) | n1);
                (void)perlz_strbuf_append(&sb, (const char *)&b, 1U, 4U * 1024U * 1024U);
            }
        } else {
            size_t reps = star ? ((aidx < argc) ? (size_t)(argc - aidx) : 0U) : count;
            size_t r;
            for (r = 0U; r < reps; r++) {
                utility_u64_t uv = (aidx < argc) ? (utility_u64_t)bi_as_i64(&args[aidx++]) : 0UL;
                unsigned char b[8];
                if (code == 'C' || code == 'c') {
                    b[0] = (unsigned char)(uv & 0xFFU);
                    (void)perlz_strbuf_append(&sb, (const char *)b, 1U, 4U * 1024U * 1024U);
                } else if (code == 'n') {
                    b[0] = (unsigned char)((uv >> 8) & 0xFFU);
                    b[1] = (unsigned char)(uv & 0xFFU);
                    (void)perlz_strbuf_append(&sb, (const char *)b, 2U, 4U * 1024U * 1024U);
                } else if (code == 'v' || code == 'S' || code == 's') {
                    b[0] = (unsigned char)(uv & 0xFFU);
                    b[1] = (unsigned char)((uv >> 8) & 0xFFU);
                    (void)perlz_strbuf_append(&sb, (const char *)b, 2U, 4U * 1024U * 1024U);
                } else if (code == 'N') {
                    b[0] = (unsigned char)((uv >> 24) & 0xFFU);
                    b[1] = (unsigned char)((uv >> 16) & 0xFFU);
                    b[2] = (unsigned char)((uv >> 8) & 0xFFU);
                    b[3] = (unsigned char)(uv & 0xFFU);
                    (void)perlz_strbuf_append(&sb, (const char *)b, 4U, 4U * 1024U * 1024U);
                } else if (code == 'V' || code == 'L' || code == 'l') {
                    b[0] = (unsigned char)(uv & 0xFFU);
                    b[1] = (unsigned char)((uv >> 8) & 0xFFU);
                    b[2] = (unsigned char)((uv >> 16) & 0xFFU);
                    b[3] = (unsigned char)((uv >> 24) & 0xFFU);
                    (void)perlz_strbuf_append(&sb, (const char *)b, 4U, 4U * 1024U * 1024U);
                } else if (code == 'Q' || code == 'q') {
                    int bi;
                    for (bi = 0; bi < 8; bi++) b[bi] = (unsigned char)((uv >> (bi * 8)) & 0xFFU);
                    (void)perlz_strbuf_append(&sb, (const char *)b, 8U, 4U * 1024U * 1024U);
                }
            }
        }
    }

    rc = perlz_val_str_owned(thr, sb.data ? sb.data : "", sb.len, out_ret);
    perlz_strbuf_free(&sb);
    return rc;
}

static int bi_do_unpack(
    perlz_thr_t *thr,
    const perlz_val_t *args,
    utility_u32_t argc,
    perlz_val_t *out_ret
) {
    char tbuf[64], dbuf[64];
    utility_slice_t tmpl, data;
    perlz_val_t arr;
    size_t i = 0U;
    size_t pos = 0U;

    if (argc < 2U) {
        return perlz_arr_create(thr, 2U, out_ret);
    }
    (void)perlz_val_to_str_view(thr, &args[0], tbuf, &tmpl);
    (void)perlz_val_to_str_view(thr, &args[1], dbuf, &data);
    if (perlz_arr_create(thr, 4U, &arr) != 0) return -1;

    while (i < tmpl.len) {
        char code = tmpl.data[i++];
        size_t count = 1U;
        int star = 0;

        if (code == ' ' || code == '\t' || code == '\n') continue;
        if (i < tmpl.len && tmpl.data[i] == '*') {
            star = 1;
            i++;
        } else if (i < tmpl.len && tmpl.data[i] >= '0' && tmpl.data[i] <= '9') {
            count = 0U;
            while (i < tmpl.len && tmpl.data[i] >= '0' && tmpl.data[i] <= '9') {
                count = count * 10U + (size_t)(tmpl.data[i++] - '0');
            }
        }

        if (code == 'a' || code == 'A' || code == 'Z') {
            size_t avail = (pos < data.len) ? (data.len - pos) : 0U;
            size_t take = star ? avail : ((count < avail) ? count : avail);
            size_t out_len = take;
            perlz_val_t sv;
            if (code == 'A') {
                while (out_len > 0U && (data.data[pos + out_len - 1U] == ' ' || data.data[pos + out_len - 1U] == '\0')) {
                    out_len--;
                }
            } else if (code == 'Z') {
                size_t k;
                for (k = 0U; k < out_len; k++) {
                    if (data.data[pos + k] == '\0') { out_len = k; break; }
                }
            }
            if (perlz_val_str_owned(thr, data.data + pos, out_len, &sv) == 0) {
                (void)perlz_arr_push(thr, arr.u.arr, sv);
            }
            pos += take;
        } else if (code == 'H' || code == 'h') {
            static const char k_hex[] = "0123456789abcdef";
            size_t avail = (pos < data.len) ? (data.len - pos) : 0U;
            size_t nibs = star ? (avail * 2U) : count;
            perlz_strbuf_t hs;
            size_t k;
            perlz_val_t sv;
            perlz_strbuf_init(&hs);
            for (k = 0U; k < nibs && pos < data.len; k++) {
                unsigned char byte = (unsigned char)data.data[pos];
                unsigned char nib;
                if ((k & 1U) == 0U) {
                    nib = (code == 'H') ? (unsigned char)(byte >> 4) : (unsigned char)(byte & 0x0FU);
                } else {
                    nib = (code == 'H') ? (unsigned char)(byte & 0x0FU) : (unsigned char)(byte >> 4);
                    pos++;
                }
                (void)perlz_strbuf_append(&hs, &k_hex[nib], 1U, 4U * 1024U * 1024U);
            }
            if ((nibs & 1U) != 0U && pos < data.len) pos++;
            if (perlz_val_str_owned(thr, hs.data ? hs.data : "", hs.len, &sv) == 0) {
                (void)perlz_arr_push(thr, arr.u.arr, sv);
            }
            perlz_strbuf_free(&hs);
        } else {
            size_t elem_sz = 1U;
            size_t reps;
            size_t r;
            if (code == 'n' || code == 'v' || code == 'S' || code == 's') elem_sz = 2U;
            else if (code == 'N' || code == 'V' || code == 'L' || code == 'l') elem_sz = 4U;
            else if (code == 'Q' || code == 'q') elem_sz = 8U;
            reps = star ? ((pos < data.len) ? ((data.len - pos) / elem_sz) : 0U) : count;
            for (r = 0U; r < reps && pos + elem_sz <= data.len; r++) {
                const unsigned char *p = (const unsigned char *)(data.data + pos);
                utility_i64_t val = 0;
                if (code == 'C') val = (utility_i64_t)p[0];
                else if (code == 'c') val = (utility_i64_t)(signed char)p[0];
                else if (code == 'n') val = (utility_i64_t)(((utility_u32_t)p[0] << 8) | p[1]);
                else if (code == 'v' || code == 'S') val = (utility_i64_t)(((utility_u32_t)p[1] << 8) | p[0]);
                else if (code == 's') val = (utility_i64_t)(short)(((utility_u32_t)p[1] << 8) | p[0]);
                else if (code == 'N') val = (utility_i64_t)(((utility_u32_t)p[0] << 24) | ((utility_u32_t)p[1] << 16) | ((utility_u32_t)p[2] << 8) | p[3]);
                else if (code == 'V' || code == 'L') val = (utility_i64_t)(((utility_u32_t)p[3] << 24) | ((utility_u32_t)p[2] << 16) | ((utility_u32_t)p[1] << 8) | p[0]);
                else if (code == 'l') val = (utility_i64_t)(utility_i32_t)(((utility_u32_t)p[3] << 24) | ((utility_u32_t)p[2] << 16) | ((utility_u32_t)p[1] << 8) | p[0]);
                else if (code == 'Q' || code == 'q') {
                    utility_u64_t qv = 0UL;
                    int bi;
                    for (bi = 0; bi < 8; bi++) qv |= ((utility_u64_t)p[bi] << (bi * 8));
                    val = (utility_i64_t)qv;
                }
                (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int(val));
                pos += elem_sz;
            }
        }
    }

    *out_ret = arr;
    return 0;
}

static int bi_push_stat(perlz_thr_t *thr, const struct stat *st, perlz_val_t *out_ret) {
    perlz_val_t arr;
    if (perlz_arr_create(thr, 13U, &arr) != 0) return -1;
    (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int((utility_i64_t)st->st_dev));
    (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int((utility_i64_t)st->st_ino));
    (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int((utility_i64_t)st->st_mode));
    (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int((utility_i64_t)st->st_nlink));
    (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int((utility_i64_t)st->st_uid));
    (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int((utility_i64_t)st->st_gid));
    (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int((utility_i64_t)st->st_rdev));
    (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int((utility_i64_t)st->st_size));
    (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int((utility_i64_t)st->st_atime));
    (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int((utility_i64_t)st->st_mtime));
    (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int((utility_i64_t)st->st_ctime));
    *out_ret = arr;
    return 0;
}

int perlz_builtin_invoke(
    perlz_thr_t *thr,
    perlz_builtin_id_t id,
    const perlz_val_t *args,
    utility_u32_t argc,
    perlz_val_t *out_ret
) {
    char t1[64], t2[64];
    utility_slice_t s1, s2;

    if (!thr || !out_ret) return -1;
    *out_ret = perlz_val_undef();

    switch (id) {
        case PZ_BI_SUBSTR: {
            utility_i64_t off;
            utility_i64_t len;
            size_t uoff;
            size_t ulen;
            if (argc < 2U) return 0;
            (void)perlz_val_to_str_view(thr, &args[0], t1, &s1);
            off = bi_as_i64(&args[1]);
            if (off < 0) {
                off = (utility_i64_t)s1.len + off;
                if (off < 0) off = 0;
            }
            if ((size_t)off >= s1.len) {
                *out_ret = perlz_val_str_borrowed("", 0U);
                return 0;
            }
            uoff = (size_t)off;
            if (argc >= 3U) {
                len = bi_as_i64(&args[2]);
                if (len < 0) {
                    utility_i64_t endp = (utility_i64_t)s1.len + len;
                    ulen = (endp > off) ? (size_t)(endp - off) : 0U;
                } else {
                    ulen = ((size_t)len > s1.len - uoff) ? (s1.len - uoff) : (size_t)len;
                }
            } else {
                ulen = s1.len - uoff;
            }
            return perlz_val_str_owned(thr, s1.data + uoff, ulen, out_ret);
        }

        case PZ_BI_INDEX: {
            size_t pos = 0U;
            size_t k;
            if (argc < 2U) { *out_ret = perlz_val_int(-1); return 0; }
            (void)perlz_val_to_str_view(thr, &args[0], t1, &s1);
            (void)perlz_val_to_str_view(thr, &args[1], t2, &s2);
            if (argc >= 3U) {
                utility_i64_t p = bi_as_i64(&args[2]);
                if (p > 0) pos = (size_t)p;
            }
            if (s2.len == 0U) {
                *out_ret = perlz_val_int((utility_i64_t)((pos <= s1.len) ? pos : s1.len));
                return 0;
            }
            if (pos + s2.len <= s1.len) {
                for (k = pos; k + s2.len <= s1.len; k++) {
                    if (memcmp(s1.data + k, s2.data, s2.len) == 0) {
                        *out_ret = perlz_val_int((utility_i64_t)k);
                        return 0;
                    }
                }
            }
            *out_ret = perlz_val_int(-1);
            return 0;
        }

        case PZ_BI_RINDEX: {
            size_t maxp;
            size_t k;
            if (argc < 2U) { *out_ret = perlz_val_int(-1); return 0; }
            (void)perlz_val_to_str_view(thr, &args[0], t1, &s1);
            (void)perlz_val_to_str_view(thr, &args[1], t2, &s2);
            maxp = s1.len;
            if (argc >= 3U) {
                utility_i64_t p = bi_as_i64(&args[2]);
                if (p < 0) { *out_ret = perlz_val_int(-1); return 0; }
                if ((size_t)p < maxp) maxp = (size_t)p;
            }
            if (s2.len == 0U) {
                *out_ret = perlz_val_int((utility_i64_t)maxp);
                return 0;
            }
            if (s2.len <= s1.len) {
                size_t start = (maxp + s2.len <= s1.len) ? maxp : (s1.len - s2.len);
                for (k = start + 1U; k > 0U; k--) {
                    size_t idx = k - 1U;
                    if (memcmp(s1.data + idx, s2.data, s2.len) == 0) {
                        *out_ret = perlz_val_int((utility_i64_t)idx);
                        return 0;
                    }
                }
            }
            *out_ret = perlz_val_int(-1);
            return 0;
        }

        case PZ_BI_LC:
        case PZ_BI_UC:
        case PZ_BI_LCFIRST:
        case PZ_BI_UCFIRST: {
            perlz_val_t sv;
            char *p;
            size_t k;
            if (argc < 1U) { *out_ret = perlz_val_str_borrowed("", 0U); return 0; }
            (void)perlz_val_to_str_view(thr, &args[0], t1, &s1);
            if (perlz_val_str_owned(thr, s1.data, s1.len, &sv) != 0) return -1;
            p = (char *)sv.u.s.data;
            if (id == PZ_BI_LC) {
                for (k = 0U; k < sv.u.s.len; k++) p[k] = (char)bi_tolower((unsigned char)p[k]);
            } else if (id == PZ_BI_UC) {
                for (k = 0U; k < sv.u.s.len; k++) p[k] = (char)bi_toupper((unsigned char)p[k]);
            } else if (id == PZ_BI_LCFIRST && sv.u.s.len > 0U) {
                p[0] = (char)bi_tolower((unsigned char)p[0]);
            } else if (id == PZ_BI_UCFIRST && sv.u.s.len > 0U) {
                p[0] = (char)bi_toupper((unsigned char)p[0]);
            }
            *out_ret = sv;
            return 0;
        }

        case PZ_BI_CHOP_VAL: {
            if (argc < 1U) { *out_ret = perlz_val_str_borrowed("", 0U); return 0; }
            (void)perlz_val_to_str_view(thr, &args[0], t1, &s1);
            if (s1.len == 0U) { *out_ret = perlz_val_str_borrowed("", 0U); return 0; }
            return perlz_val_str_owned(thr, s1.data + s1.len - 1U, 1U, out_ret);
        }

        case PZ_BI_CHR: {
            char ch = (char)((argc >= 1U) ? (bi_as_i64(&args[0]) & 0xFF) : 0);
            return perlz_val_str_owned(thr, &ch, 1U, out_ret);
        }

        case PZ_BI_ORD: {
            if (argc < 1U) { *out_ret = perlz_val_int(0); return 0; }
            (void)perlz_val_to_str_view(thr, &args[0], t1, &s1);
            *out_ret = perlz_val_int(s1.len > 0U ? (utility_i64_t)(unsigned char)s1.data[0] : 0);
            return 0;
        }

        case PZ_BI_HEX: {
            utility_u64_t acc = 0UL;
            size_t k = 0U;
            if (argc < 1U) { *out_ret = perlz_val_int(0); return 0; }
            (void)perlz_val_to_str_view(thr, &args[0], t1, &s1);
            if (s1.len >= 2U && s1.data[0] == '0' && (s1.data[1] == 'x' || s1.data[1] == 'X')) k = 2U;
            for (; k < s1.len; k++) {
                int hv;
                if (s1.data[k] == '_') continue;
                hv = bi_hex_digit((unsigned char)s1.data[k]);
                if (hv < 0) break;
                acc = (acc << 4) | (utility_u64_t)hv;
            }
            *out_ret = perlz_val_int((utility_i64_t)acc);
            return 0;
        }

        case PZ_BI_OCT: {
            utility_u64_t acc = 0UL;
            size_t k = 0U;
            if (argc < 1U) { *out_ret = perlz_val_int(0); return 0; }
            (void)perlz_val_to_str_view(thr, &args[0], t1, &s1);
            if (s1.len >= 2U && s1.data[0] == '0' && (s1.data[1] == 'x' || s1.data[1] == 'X')) {
                for (k = 2U; k < s1.len; k++) {
                    int hv = bi_hex_digit((unsigned char)s1.data[k]);
                    if (hv < 0) break;
                    acc = (acc << 4) | (utility_u64_t)hv;
                }
            } else if (s1.len >= 2U && s1.data[0] == '0' && (s1.data[1] == 'b' || s1.data[1] == 'B')) {
                for (k = 2U; k < s1.len; k++) {
                    if (s1.data[k] != '0' && s1.data[k] != '1') break;
                    acc = (acc << 1) | (utility_u64_t)(s1.data[k] - '0');
                }
            } else {
                for (k = 0U; k < s1.len; k++) {
                    if (s1.data[k] < '0' || s1.data[k] > '7') break;
                    acc = (acc << 3) | (utility_u64_t)(s1.data[k] - '0');
                }
            }
            *out_ret = perlz_val_int((utility_i64_t)acc);
            return 0;
        }

        case PZ_BI_INT:
            *out_ret = perlz_val_int((argc >= 1U) ? bi_as_i64(&args[0]) : 0);
            return 0;

        case PZ_BI_ABS: {
            if (argc < 1U) { *out_ret = perlz_val_int(0); return 0; }
            if (args[0].tag == (utility_u32_t)PERLZ_VAL_FLOAT) {
                double f = args[0].u.f;
                *out_ret = perlz_val_float(f < 0.0 ? -f : f);
            } else {
                utility_i64_t iv = bi_as_i64(&args[0]);
                *out_ret = perlz_val_int(iv < 0 ? -iv : iv);
            }
            return 0;
        }

        case PZ_BI_SPRINTF:
            return bi_do_sprintf(thr, args, argc, out_ret);

        case PZ_BI_PACK:
            return bi_do_pack(thr, args, argc, out_ret);

        case PZ_BI_UNPACK:
            return bi_do_unpack(thr, args, argc, out_ret);

        case PZ_BI_QUOTEMETA: {
            perlz_strbuf_t sb;
            size_t k;
            int rc;
            if (argc < 1U) { *out_ret = perlz_val_str_borrowed("", 0U); return 0; }
            (void)perlz_val_to_str_view(thr, &args[0], t1, &s1);
            perlz_strbuf_init(&sb);
            for (k = 0U; k < s1.len; k++) {
                if (!bi_is_alnum((unsigned char)s1.data[k])) {
                    (void)perlz_strbuf_append(&sb, "\\", 1U, 4U * 1024U * 1024U);
                }
                (void)perlz_strbuf_append(&sb, s1.data + k, 1U, 4U * 1024U * 1024U);
            }
            rc = perlz_val_str_owned(thr, sb.data ? sb.data : "", sb.len, out_ret);
            perlz_strbuf_free(&sb);
            return rc;
        }

        case PZ_BI_REVERSE: {
            if (argc < 1U) { *out_ret = perlz_val_str_borrowed("", 0U); return 0; }
            if (argc == 1U && args[0].tag == (utility_u32_t)PERLZ_VAL_ARR && args[0].u.arr) {
                const perlz_arr_t *sa = args[0].u.arr;
                perlz_val_t na;
                utility_u32_t k;
                if (perlz_arr_create(thr, sa->len > 0U ? sa->len : 2U, &na) != 0) return -1;
                for (k = sa->len; k > 0U; k--) {
                    perlz_val_t ev;
                    if (perlz_val_clone(thr, &sa->items[k - 1U], &ev) != 0 ||
                        perlz_arr_push(thr, na.u.arr, ev) != 0) {
                        perlz_val_drop(thr, &na);
                        return -1;
                    }
                }
                *out_ret = na;
                return 0;
            }
            if (argc > 1U) {
                perlz_val_t na;
                utility_u32_t k;
                if (perlz_arr_create(thr, argc, &na) != 0) return -1;
                for (k = argc; k > 0U; k--) {
                    perlz_val_t ev;
                    if (perlz_val_clone(thr, &args[k - 1U], &ev) != 0 ||
                        perlz_arr_push(thr, na.u.arr, ev) != 0) {
                        perlz_val_drop(thr, &na);
                        return -1;
                    }
                }
                *out_ret = na;
                return 0;
            }
            {
                perlz_val_t sv;
                char *p;
                size_t k;
                (void)perlz_val_to_str_view(thr, &args[0], t1, &s1);
                if (perlz_val_str_owned(thr, s1.data, s1.len, &sv) != 0) return -1;
                p = (char *)sv.u.s.data;
                for (k = 0U; k < sv.u.s.len / 2U; k++) {
                    char tmpc = p[k];
                    p[k] = p[sv.u.s.len - 1U - k];
                    p[sv.u.s.len - 1U - k] = tmpc;
                }
                *out_ret = sv;
                return 0;
            }
        }

        case PZ_BI_SCALAR: {
            if (argc < 1U) { *out_ret = perlz_val_undef(); return 0; }
            if (args[0].tag == (utility_u32_t)PERLZ_VAL_ARR && args[0].u.arr) {
                *out_ret = perlz_val_int((utility_i64_t)args[0].u.arr->len);
                return 0;
            }
            if (args[0].tag == (utility_u32_t)PERLZ_VAL_HASH && args[0].u.hash) {
                *out_ret = perlz_val_int((utility_i64_t)args[0].u.hash->used);
                return 0;
            }
            return perlz_val_clone(thr, &args[0], out_ret);
        }

        case PZ_BI_REF: {
            const char *r = "";
            if (argc < 1U) { *out_ret = perlz_val_str_borrowed("", 0U); return 0; }
            if (args[0].tag == (utility_u32_t)PERLZ_VAL_ARR) r = "ARRAY";
            else if (args[0].tag == (utility_u32_t)PERLZ_VAL_HASH && args[0].u.hash) {
                if (args[0].u.hash->class_id > 0U && thr->prog &&
                    args[0].u.hash->class_id < thr->prog->class_len) {
                    r = thr->prog->classes[args[0].u.hash->class_id].name;
                } else {
                    r = "HASH";
                }
            } else if (args[0].tag == (utility_u32_t)PERLZ_VAL_CLOSURE) r = "CODE";
            else if (args[0].tag == (utility_u32_t)PERLZ_VAL_OPAQUE) r = "OPAQUE";
            else if (args[0].tag == (utility_u32_t)PERLZ_VAL_FH) r = "GLOB";
            return perlz_val_str_owned(thr, r, strlen(r), out_ret);
        }

        case PZ_BI_CALLER: {
            perlz_val_t arr;
            const char *pkg = "main";
            const char *sub_name = "main";
            utility_u32_t level = (argc >= 1U) ? (utility_u32_t)bi_as_i64(&args[0]) : 0U;
            perlz_val_t vpkg, vfile, vsub;

            if (thr->fp > level && thr->prog) {
                utility_u32_t sidx = thr->frames[thr->fp - 1U - level].sub_idx;
                if (sidx < thr->prog->sub_len && thr->prog->subs[sidx].name) {
                    sub_name = thr->prog->subs[sidx].name;
                }
            }
            if (perlz_arr_create(thr, 4U, &arr) != 0) return -1;
            if (perlz_val_str_owned(thr, pkg, strlen(pkg), &vpkg) == 0) (void)perlz_arr_push(thr, arr.u.arr, vpkg);
            if (perlz_val_str_owned(thr, "perlz", 5U, &vfile) == 0) (void)perlz_arr_push(thr, arr.u.arr, vfile);
            (void)perlz_arr_push(thr, arr.u.arr, perlz_val_int((utility_i64_t)(thr->fp + 1U)));
            if (perlz_val_str_owned(thr, sub_name, strlen(sub_name), &vsub) == 0) (void)perlz_arr_push(thr, arr.u.arr, vsub);
            *out_ret = arr;
            return 0;
        }

        case PZ_BI_WARN: {
            FILE *efp = thr->err_fp ? thr->err_fp : stderr;
            utility_u32_t k;
            for (k = 0U; k < argc; k++) {
                (void)perlz_val_to_str_view(thr, &args[k], t1, &s1);
                if (s1.len > 0U) (void)fwrite(s1.data, 1U, s1.len, efp);
            }
            fputc('\n', efp);
            *out_ret = perlz_val_bool(1);
            return 0;
        }

        case PZ_BI_BINMODE:
            /* perlz_file_io.c always opens files in binary mode ("rb"/"wb"/"ab") */
            *out_ret = perlz_val_bool(1);
            return 0;

        case PZ_BI_READ: {
            utility_i64_t slot;
            utility_i64_t want;
            FILE *fp;
            char *buf;
            size_t got;
            if (argc < 2U || args[0].tag != (utility_u32_t)PERLZ_VAL_FH) {
                *out_ret = perlz_val_undef();
                return 0;
            }
            slot = args[0].u.i;
            want = bi_as_i64(&args[1]);
            if (slot < 0 || (utility_u32_t)slot >= PERLZ_MAX_OPEN_FILES || want < 0 || want > 4 * 1024 * 1024) {
                *out_ret = perlz_val_undef();
                return 0;
            }
            fp = thr->open_files[slot];
            if (!fp) { *out_ret = perlz_val_undef(); return 0; }
            buf = (char *)malloc((size_t)want + 1U);
            if (!buf) { thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION; return -1; }
            got = (want > 0) ? fread(buf, 1U, (size_t)want, fp) : 0U;
            buf[got] = '\0';
            if (perlz_val_str_owned(thr, buf, got, out_ret) != 0) {
                free(buf);
                return -1;
            }
            free(buf);
            return 0;
        }

        case PZ_BI_SEEK: {
            utility_i64_t slot;
            long off;
            int whence;
            if (argc < 3U || args[0].tag != (utility_u32_t)PERLZ_VAL_FH) {
                *out_ret = perlz_val_bool(0); return 0;
            }
            slot = args[0].u.i;
            off = (long)bi_as_i64(&args[1]);
            whence = (int)bi_as_i64(&args[2]);
            if (slot < 0 || (utility_u32_t)slot >= PERLZ_MAX_OPEN_FILES || !thr->open_files[slot]) {
                *out_ret = perlz_val_bool(0); return 0;
            }
            *out_ret = perlz_val_bool(fseek(thr->open_files[slot], off,
                                            (whence == 1) ? SEEK_CUR : (whence == 2) ? SEEK_END : SEEK_SET) == 0);
            return 0;
        }

        case PZ_BI_TELL: {
            utility_i64_t slot;
            if (argc < 1U || args[0].tag != (utility_u32_t)PERLZ_VAL_FH) {
                *out_ret = perlz_val_int(-1); return 0;
            }
            slot = args[0].u.i;
            if (slot < 0 || (utility_u32_t)slot >= PERLZ_MAX_OPEN_FILES || !thr->open_files[slot]) {
                *out_ret = perlz_val_int(-1); return 0;
            }
            *out_ret = perlz_val_int((utility_i64_t)ftell(thr->open_files[slot]));
            return 0;
        }

        case PZ_BI_EOF: {
            utility_i64_t slot;
            if (argc < 1U || args[0].tag != (utility_u32_t)PERLZ_VAL_FH) {
                *out_ret = perlz_val_bool(1); return 0;
            }
            slot = args[0].u.i;
            if (slot < 0 || (utility_u32_t)slot >= PERLZ_MAX_OPEN_FILES || !thr->open_files[slot]) {
                *out_ret = perlz_val_bool(1); return 0;
            }
            *out_ret = perlz_val_bool(feof(thr->open_files[slot]) != 0);
            return 0;
        }

        case PZ_BI_OPENDIR: {
            char path[512];
            utility_u32_t slot = PERLZ_MAX_OPEN_DIRS;
            utility_u32_t k;
            DIR *dp;
            if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
                thr->abi_fault_override = PERLZ_ERR_PERM;
                thr->fault = UTILITY_ERROR_INVALID_INPUT;
                return -1;
            }
            if (argc < 1U || bi_to_cstr(thr, &args[0], path, sizeof(path)) != 0) {
                *out_ret = perlz_val_undef(); return 0;
            }
            for (k = 0U; k < PERLZ_MAX_OPEN_DIRS; k++) {
                if (thr->open_dirs[k] == NULL) { slot = k; break; }
            }
            if (slot >= PERLZ_MAX_OPEN_DIRS) { *out_ret = perlz_val_undef(); return 0; }
            dp = opendir(path);
            if (!dp) { *out_ret = perlz_val_undef(); return 0; }
            thr->open_dirs[slot] = dp;
            out_ret->tag = (utility_u32_t)PERLZ_VAL_DIR;
            out_ret->flags = PERLZ_VFLAG_NONE;
            out_ret->u.i = (utility_i64_t)slot;
            return 0;
        }

        case PZ_BI_READDIR: {
            utility_i64_t slot;
            struct dirent *de;
            if (argc < 1U || args[0].tag != (utility_u32_t)PERLZ_VAL_DIR) {
                *out_ret = perlz_val_undef(); return 0;
            }
            slot = args[0].u.i;
            if (slot < 0 || (utility_u32_t)slot >= PERLZ_MAX_OPEN_DIRS || !thr->open_dirs[slot]) {
                *out_ret = perlz_val_undef(); return 0;
            }
            de = readdir(thr->open_dirs[slot]);
            if (!de) { *out_ret = perlz_val_undef(); return 0; }
            return perlz_val_str_owned(thr, de->d_name, strlen(de->d_name), out_ret);
        }

        case PZ_BI_CLOSEDIR: {
            utility_i64_t slot;
            if (argc < 1U || args[0].tag != (utility_u32_t)PERLZ_VAL_DIR) {
                *out_ret = perlz_val_bool(0); return 0;
            }
            slot = args[0].u.i;
            if (slot < 0 || (utility_u32_t)slot >= PERLZ_MAX_OPEN_DIRS || !thr->open_dirs[slot]) {
                *out_ret = perlz_val_bool(0); return 0;
            }
            (void)closedir(thr->open_dirs[slot]);
            thr->open_dirs[slot] = NULL;
            *out_ret = perlz_val_bool(1);
            return 0;
        }

        case PZ_BI_STAT:
        case PZ_BI_LSTAT: {
            char path[512];
            struct stat st;
            if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
                thr->abi_fault_override = PERLZ_ERR_PERM;
                thr->fault = UTILITY_ERROR_INVALID_INPUT;
                return -1;
            }
            if (argc < 1U || bi_to_cstr(thr, &args[0], path, sizeof(path)) != 0) {
                *out_ret = perlz_val_undef(); return 0;
            }
            if ((id == PZ_BI_LSTAT ? lstat(path, &st) : stat(path, &st)) != 0) {
                *out_ret = perlz_val_undef(); return 0;
            }
            return bi_push_stat(thr, &st, out_ret);
        }

        case PZ_BI_FT_EXISTS:
        case PZ_BI_FT_FILE:
        case PZ_BI_FT_DIR:
        case PZ_BI_FT_READABLE:
        case PZ_BI_FT_WRITABLE:
        case PZ_BI_FT_EXEC:
        case PZ_BI_FT_SIZE:
        case PZ_BI_FT_ZERO:
        case PZ_BI_FT_SYMLINK: {
            char path[512];
            struct stat st;
            if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
                thr->abi_fault_override = PERLZ_ERR_PERM;
                thr->fault = UTILITY_ERROR_INVALID_INPUT;
                return -1;
            }
            if (argc < 1U || bi_to_cstr(thr, &args[0], path, sizeof(path)) != 0) {
                *out_ret = perlz_val_bool(0); return 0;
            }
            if (id == PZ_BI_FT_SYMLINK) {
                *out_ret = perlz_val_bool(lstat(path, &st) == 0 && S_ISLNK(st.st_mode));
                return 0;
            }
            if (id == PZ_BI_FT_READABLE) { *out_ret = perlz_val_bool(access(path, R_OK) == 0); return 0; }
            if (id == PZ_BI_FT_WRITABLE) { *out_ret = perlz_val_bool(access(path, W_OK) == 0); return 0; }
            if (id == PZ_BI_FT_EXEC)     { *out_ret = perlz_val_bool(access(path, X_OK) == 0); return 0; }
            if (stat(path, &st) != 0) {
                *out_ret = (id == PZ_BI_FT_SIZE) ? perlz_val_undef() : perlz_val_bool(0);
                return 0;
            }
            if (id == PZ_BI_FT_EXISTS) *out_ret = perlz_val_bool(1);
            else if (id == PZ_BI_FT_FILE) *out_ret = perlz_val_bool(S_ISREG(st.st_mode));
            else if (id == PZ_BI_FT_DIR)  *out_ret = perlz_val_bool(S_ISDIR(st.st_mode));
            else if (id == PZ_BI_FT_SIZE) *out_ret = perlz_val_int((utility_i64_t)st.st_size);
            else if (id == PZ_BI_FT_ZERO) *out_ret = perlz_val_bool(st.st_size == 0);
            return 0;
        }

        case PZ_BI_MKDIR: {
            char path[512];
            mode_t mode = (argc >= 2U) ? (mode_t)bi_as_i64(&args[1]) : (mode_t)0755;
            if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
                thr->abi_fault_override = PERLZ_ERR_PERM;
                thr->fault = UTILITY_ERROR_INVALID_INPUT;
                return -1;
            }
            if (argc < 1U || bi_to_cstr(thr, &args[0], path, sizeof(path)) != 0) {
                *out_ret = perlz_val_bool(0); return 0;
            }
            *out_ret = perlz_val_bool(mkdir(path, mode) == 0);
            return 0;
        }

        case PZ_BI_RMDIR:
        case PZ_BI_UNLINK:
        case PZ_BI_CHDIR: {
            char path[512];
            int ok = 0;
            if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
                thr->abi_fault_override = PERLZ_ERR_PERM;
                thr->fault = UTILITY_ERROR_INVALID_INPUT;
                return -1;
            }
            if (argc < 1U || bi_to_cstr(thr, &args[0], path, sizeof(path)) != 0) {
                *out_ret = perlz_val_bool(0); return 0;
            }
            if (id == PZ_BI_RMDIR) ok = (rmdir(path) == 0);
            else if (id == PZ_BI_UNLINK) ok = (unlink(path) == 0);
            else ok = (chdir(path) == 0);
            *out_ret = perlz_val_bool(ok);
            return 0;
        }

        case PZ_BI_RENAME: {
            char p1[512], p2[512];
            if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
                thr->abi_fault_override = PERLZ_ERR_PERM;
                thr->fault = UTILITY_ERROR_INVALID_INPUT;
                return -1;
            }
            if (argc < 2U || bi_to_cstr(thr, &args[0], p1, sizeof(p1)) != 0 ||
                bi_to_cstr(thr, &args[1], p2, sizeof(p2)) != 0) {
                *out_ret = perlz_val_bool(0); return 0;
            }
            *out_ret = perlz_val_bool(rename(p1, p2) == 0);
            return 0;
        }

        case PZ_BI_GETCWD: {
            char cwd[512];
            if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
                thr->abi_fault_override = PERLZ_ERR_PERM;
                thr->fault = UTILITY_ERROR_INVALID_INPUT;
                return -1;
            }
            if (getcwd(cwd, sizeof(cwd)) == NULL) {
                *out_ret = perlz_val_undef(); return 0;
            }
            return perlz_val_str_owned(thr, cwd, strlen(cwd), out_ret);
        }

        case PZ_BI_ENV_GET: {
            char key[128];
            const char *ev;
            if (argc < 1U || bi_to_cstr(thr, &args[0], key, sizeof(key)) != 0) {
                *out_ret = perlz_val_undef(); return 0;
            }
            ev = getenv(key);
            if (!ev) { *out_ret = perlz_val_undef(); return 0; }
            return perlz_val_str_owned(thr, ev, strlen(ev), out_ret);
        }

        default:
            return 0;
    }
}
