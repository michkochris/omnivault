/******************************************************************************
- Filename:    perlz_system.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Layer 0 Systems Intrinsics for perlz (Phase 4b):
               - Pure-compute (works with ALLOW_IO=0, ALLOW_NET=0):
                   sha256, gzip_enc, gzip_dec, xz_enc, xz_dec,
                   zstd_enc, zstd_dec, diff_unified
               - Network (gated strictly by PERLZ_CFG_FLAG_ALLOW_NET):
                   http_get (utility_net + utility_http_fsm + utility_tls13)
               - 128 KB static musl pthread stack safe: every codec, diff,
                 and HTTP/TLS context + chunk buffer is heap/arena allocated.
               - Zero strlen() on binary blobs; chunk-by-chunk max_thr_mem
                 metering blocks decompression & HTTP body bombs cleanly.
               Pure ANSI C89, zero <ctype.h>, zero //, zero %zu/%lld.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_internal.h"
#include "utility_digestion.h"
#include "utility_deflate.h"
#include "utility_xz.h"
#include "utility_zstd.h"
#include "utility_diff.h"
#include "utility_network.h"
#include "utility_http_fsm.h"
#include "utility_tls13.h"

#define PZ_SYS_CHUNK_SZ 4096U

static size_t pz_sys_mem_budget(const perlz_thr_t *thr) {
    if (!thr) return 0U;
    if (thr->mem_used >= thr->cfg.max_thr_mem) return 0U;
    return (size_t)(thr->cfg.max_thr_mem - thr->mem_used);
}

/* --- 1. SHA-256 (FIPS 180-4 -> 64-char lowercase hex) --- */
int perlz_sys_sha256(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out) {
    utility_sha256_ctx_t ctx;
    unsigned char digest[32];
    char hex[65];

    if (!thr || !out) return -1;
    utility_sha256_init(&ctx);
    if (len > 0U && data) {
        utility_sha256_update(&ctx, (const unsigned char *)data, len);
    }
    utility_sha256_final(&ctx, digest);
    utility_digest_to_hex(digest, 32U, hex);
    return perlz_val_str_owned(thr, hex, 64U, out);
}

/* --- 2. GZIP Encode & Decode (RFC 1951 / 1952 — Heap-Allocated State) --- */
int perlz_sys_gzip_enc(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out) {
    utility_deflate_t *st;
    unsigned char *chunk;
    perlz_strbuf_t sb;
    size_t pos = 0U;
    size_t budget;
    utility_deflate_status_t drc;
    int rc = -1;

    if (!thr || !out) return -1;
    budget = pz_sys_mem_budget(thr);
    st = (utility_deflate_t *)calloc(1U, sizeof(utility_deflate_t));
    chunk = (unsigned char *)malloc(PZ_SYS_CHUNK_SZ);
    if (!st || !chunk) {
        free(st);
        free(chunk);
        thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION;
        return -1;
    }

    utility_deflate_init(st, UTILITY_DEFLATE_MODE_GZIP);
    perlz_strbuf_init(&sb);

    for (;;) {
        size_t consumed = 0U, produced = 0U;
        const unsigned char *in_ptr = (pos < len && data) ? (const unsigned char *)(data + pos) : NULL;
        size_t in_rem = (pos < len) ? (len - pos) : 0U;
        drc = utility_deflate_step(st, in_ptr, in_rem, &consumed,
                                   chunk, PZ_SYS_CHUNK_SZ, &produced, 1);
        pos += consumed;
        if (produced > 0U) {
            if (perlz_strbuf_append(&sb, (const char *)chunk, produced, budget) != 0) {
                thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                goto done;
            }
        }
        if (drc == UTILITY_DEFLATE_STREAM_END) break;
        if (drc < 0) { thr->fault = UTILITY_ERROR; goto done; }
        if (consumed == 0U && produced == 0U) { thr->fault = UTILITY_ERROR; goto done; }
    }

    rc = perlz_val_str_owned(thr, sb.data ? sb.data : "", sb.len, out);
done:
    perlz_strbuf_free(&sb);
    free(chunk);
    free(st);
    return rc;
}

int perlz_sys_gzip_dec(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out) {
    utility_inflate_t *st;
    unsigned char *chunk;
    perlz_strbuf_t sb;
    size_t pos = 0U;
    size_t budget;
    utility_deflate_status_t drc;
    int rc = -1;

    if (!thr || !out) return -1;
    budget = pz_sys_mem_budget(thr);
    st = (utility_inflate_t *)calloc(1U, sizeof(utility_inflate_t));
    chunk = (unsigned char *)malloc(PZ_SYS_CHUNK_SZ);
    if (!st || !chunk) {
        free(st);
        free(chunk);
        thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION;
        return -1;
    }

    utility_inflate_init(st, UTILITY_DEFLATE_MODE_GZIP);
    perlz_strbuf_init(&sb);

    for (;;) {
        size_t consumed = 0U, produced = 0U;
        const unsigned char *in_ptr = (pos < len && data) ? (const unsigned char *)(data + pos) : NULL;
        size_t in_rem = (pos < len) ? (len - pos) : 0U;
        drc = utility_inflate_step(st, in_ptr, in_rem, &consumed,
                                   chunk, PZ_SYS_CHUNK_SZ, &produced, 1);
        pos += consumed;
        if (produced > 0U) {
            if (perlz_strbuf_append(&sb, (const char *)chunk, produced, budget) != 0) {
                thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                goto done;
            }
        }
        if (drc == UTILITY_DEFLATE_STREAM_END) break;
        if (drc < 0) { thr->fault = UTILITY_ERROR_INVALID_INPUT; goto done; }
        if (consumed == 0U && produced == 0U) { thr->fault = UTILITY_ERROR_INVALID_INPUT; goto done; }
    }

    rc = perlz_val_str_owned(thr, sb.data ? sb.data : "", sb.len, out);
done:
    perlz_strbuf_free(&sb);
    free(chunk);
    free(st);
    return rc;
}

/* --- 3. XZ Encode & Decode (.xz 1.0.4 / LZMA2 — Heap-Allocated State) --- */
int perlz_sys_xz_enc(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out) {
    utility_xz_enc_t *st;
    unsigned char *chunk;
    perlz_strbuf_t sb;
    size_t pos = 0U;
    size_t budget;
    utility_xz_status_t xrc;
    int rc = -1;

    if (!thr || !out) return -1;
    budget = pz_sys_mem_budget(thr);
    st = (utility_xz_enc_t *)calloc(1U, sizeof(utility_xz_enc_t));
    chunk = (unsigned char *)malloc(PZ_SYS_CHUNK_SZ);
    if (!st || !chunk) {
        free(st);
        free(chunk);
        thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION;
        return -1;
    }

    utility_xz_enc_init(st);
    perlz_strbuf_init(&sb);

    for (;;) {
        size_t consumed = 0U, produced = 0U;
        const unsigned char *in_ptr = (pos < len && data) ? (const unsigned char *)(data + pos) : NULL;
        size_t in_rem = (pos < len) ? (len - pos) : 0U;
        xrc = utility_xz_enc_step(st, in_ptr, in_rem, &consumed,
                                  chunk, PZ_SYS_CHUNK_SZ, &produced, 1);
        pos += consumed;
        if (produced > 0U) {
            if (perlz_strbuf_append(&sb, (const char *)chunk, produced, budget) != 0) {
                thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                goto done;
            }
        }
        if (xrc == UTILITY_XZ_STREAM_END) break;
        if (xrc < 0) { thr->fault = UTILITY_ERROR; goto done; }
        if (consumed == 0U && produced == 0U) { thr->fault = UTILITY_ERROR; goto done; }
    }

    rc = perlz_val_str_owned(thr, sb.data ? sb.data : "", sb.len, out);
done:
    perlz_strbuf_free(&sb);
    free(chunk);
    free(st);
    return rc;
}

int perlz_sys_xz_dec(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out) {
    utility_xz_dec_t *st;
    unsigned char *chunk;
    perlz_strbuf_t sb;
    size_t pos = 0U;
    size_t budget;
    utility_xz_status_t xrc;
    int rc = -1;

    if (!thr || !out) return -1;
    budget = pz_sys_mem_budget(thr);
    st = (utility_xz_dec_t *)calloc(1U, sizeof(utility_xz_dec_t));
    chunk = (unsigned char *)malloc(PZ_SYS_CHUNK_SZ);
    if (!st || !chunk) {
        free(st);
        free(chunk);
        thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION;
        return -1;
    }

    utility_xz_dec_init(st, (uint64_t)(budget > 0U ? budget : 65536U));
    perlz_strbuf_init(&sb);

    for (;;) {
        size_t consumed = 0U, produced = 0U;
        const unsigned char *in_ptr = (pos < len && data) ? (const unsigned char *)(data + pos) : NULL;
        size_t in_rem = (pos < len) ? (len - pos) : 0U;
        xrc = utility_xz_dec_step(st, in_ptr, in_rem, &consumed,
                                  chunk, PZ_SYS_CHUNK_SZ, &produced, 1);
        pos += consumed;
        if (produced > 0U) {
            if (perlz_strbuf_append(&sb, (const char *)chunk, produced, budget) != 0) {
                thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                goto done;
            }
        }
        if (xrc == UTILITY_XZ_STREAM_END) break;
        if (xrc < 0) { thr->fault = UTILITY_ERROR_INVALID_INPUT; goto done; }
        if (consumed == 0U && produced == 0U) { thr->fault = UTILITY_ERROR_INVALID_INPUT; goto done; }
    }

    rc = perlz_val_str_owned(thr, sb.data ? sb.data : "", sb.len, out);
done:
    utility_xz_dec_destroy(st);
    perlz_strbuf_free(&sb);
    free(chunk);
    free(st);
    return rc;
}

/* --- 4. ZSTD Encode & Decode (RFC 8878 — Heap-Allocated State) --- */
int perlz_sys_zstd_enc(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out) {
    utility_zstd_enc_t *st;
    unsigned char *chunk;
    perlz_strbuf_t sb;
    size_t pos = 0U;
    size_t budget;
    utility_zstd_status_t zrc;
    int rc = -1;

    if (!thr || !out) return -1;
    budget = pz_sys_mem_budget(thr);
    st = (utility_zstd_enc_t *)calloc(1U, sizeof(utility_zstd_enc_t));
    chunk = (unsigned char *)malloc(PZ_SYS_CHUNK_SZ);
    if (!st || !chunk) {
        free(st);
        free(chunk);
        thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION;
        return -1;
    }

    utility_zstd_enc_init(st);
    perlz_strbuf_init(&sb);

    for (;;) {
        size_t consumed = 0U, produced = 0U;
        const unsigned char *in_ptr = (pos < len && data) ? (const unsigned char *)(data + pos) : NULL;
        size_t in_rem = (pos < len) ? (len - pos) : 0U;
        zrc = utility_zstd_enc_step(st, in_ptr, in_rem, &consumed,
                                    chunk, PZ_SYS_CHUNK_SZ, &produced, 1);
        pos += consumed;
        if (produced > 0U) {
            if (perlz_strbuf_append(&sb, (const char *)chunk, produced, budget) != 0) {
                thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                goto done;
            }
        }
        if (zrc == UTILITY_ZSTD_STREAM_END) break;
        if (zrc < 0) { thr->fault = UTILITY_ERROR; goto done; }
        if (consumed == 0U && produced == 0U) { thr->fault = UTILITY_ERROR; goto done; }
    }

    rc = perlz_val_str_owned(thr, sb.data ? sb.data : "", sb.len, out);
done:
    perlz_strbuf_free(&sb);
    free(chunk);
    free(st);
    return rc;
}

int perlz_sys_zstd_dec(perlz_thr_t *thr, const char *data, size_t len, perlz_val_t *out) {
    utility_zstd_dec_t *st;
    unsigned char *chunk;
    perlz_strbuf_t sb;
    size_t pos = 0U;
    size_t budget;
    utility_zstd_status_t zrc;
    int rc = -1;

    if (!thr || !out) return -1;
    budget = pz_sys_mem_budget(thr);
    st = (utility_zstd_dec_t *)calloc(1U, sizeof(utility_zstd_dec_t));
    chunk = (unsigned char *)malloc(PZ_SYS_CHUNK_SZ);
    if (!st || !chunk) {
        free(st);
        free(chunk);
        thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION;
        return -1;
    }

    utility_zstd_dec_init(st, (uint64_t)(budget > 0U ? budget : 65536U));
    perlz_strbuf_init(&sb);

    for (;;) {
        size_t consumed = 0U, produced = 0U;
        const unsigned char *in_ptr = (pos < len && data) ? (const unsigned char *)(data + pos) : NULL;
        size_t in_rem = (pos < len) ? (len - pos) : 0U;
        zrc = utility_zstd_dec_step(st, in_ptr, in_rem, &consumed,
                                    chunk, PZ_SYS_CHUNK_SZ, &produced, 1);
        pos += consumed;
        if (produced > 0U) {
            if (perlz_strbuf_append(&sb, (const char *)chunk, produced, budget) != 0) {
                thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
                goto done;
            }
        }
        if (zrc == UTILITY_ZSTD_STREAM_END) break;
        if (zrc < 0) { thr->fault = UTILITY_ERROR_INVALID_INPUT; goto done; }
        if (consumed == 0U && produced == 0U) { thr->fault = UTILITY_ERROR_INVALID_INPUT; goto done; }
    }

    rc = perlz_val_str_owned(thr, sb.data ? sb.data : "", sb.len, out);
done:
    utility_zstd_dec_destroy(st);
    perlz_strbuf_free(&sb);
    free(chunk);
    free(st);
    return rc;
}

/* --- 5. Unified Diff (Two Distinct Non-Aliasing Arenas) --- */
int perlz_sys_diff_unified(
    perlz_thr_t *thr,
    const char *old_s, size_t old_len,
    const char *new_s, size_t new_len,
    perlz_val_t *out
) {
    utility_arena_t scratch_a, out_a;
    utility_diff_opts_t opts;
    utility_diff_stats_t stats;
    utility_slice_t sl_old, sl_new, sl_diff;
    utility_diag_t diag;
    size_t cap;
    utility_error_t drc;
    int rc = -1;

    if (!thr || !out) return -1;
    cap = pz_sys_mem_budget(thr);
    if (cap < 4096U) { thr->fault = UTILITY_ERR_SEC_BOMB_CAP; return -1; }
    if (cap > 16U * 1024U * 1024U) cap = 16U * 1024U * 1024U;

    if (perlz_arena_init_heap_safe(&scratch_a, 4096U, cap) != UTILITY_SUCCESS) {
        thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION;
        return -1;
    }
    if (perlz_arena_init_heap_safe(&out_a, 4096U, cap) != UTILITY_SUCCESS) {
        utility_arena_destroy(&scratch_a);
        thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION;
        return -1;
    }

    utility_diff_opts_defaults(&opts);
    sl_old.data = old_s ? old_s : "";
    sl_old.len = old_len;
    sl_new.data = new_s ? new_s : "";
    sl_new.len = new_len;
    sl_diff.data = NULL;
    sl_diff.len = 0U;
    memset(&stats, 0, sizeof(stats));
    memset(&diag, 0, sizeof(diag));

    drc = utility_diff_unified(sl_old, sl_new, &opts, &scratch_a, &out_a, &sl_diff, &stats, &diag);
    if (drc != UTILITY_SUCCESS) {
        thr->fault = drc;
    } else {
        rc = perlz_val_str_owned(thr, sl_diff.data ? sl_diff.data : "", sl_diff.len, out);
    }

    utility_arena_destroy(&out_a);
    utility_arena_destroy(&scratch_a);
    return rc;
}

/* --- 6. HTTP/HTTPS GET (ALLOW_NET Gated, TLS 1.3 + ML-KEM-768, Metered) --- */
typedef struct {
    perlz_strbuf_t sb;
    size_t         max_bytes;
    int            orig_is_https;
    int            downgrade_blocked;
    int            bomb_hit;
} pz_http_ctx_t;

static long pz_http_body_sink(const void *buf, size_t len, void *ctx) {
    pz_http_ctx_t *hc = (pz_http_ctx_t *)ctx;
    if (!hc) return (long)UTILITY_ERROR_INVALID_INPUT;
    if (!buf && len == 0U) return 0L; /* EOF flush */
    if (perlz_strbuf_append(&hc->sb, (const char *)buf, len, hc->max_bytes) != 0) {
        hc->bomb_hit = 1;
        return (long)UTILITY_ERR_SEC_BOMB_CAP;
    }
    return (long)len;
}

static int pz_http_header_cb(const char *name, const char *value, void *ctx) {
    pz_http_ctx_t *hc = (pz_http_ctx_t *)ctx;
    if (!hc || !name || !value) return 0;
    /* Block silent HTTPS -> HTTP downgrade redirects */
    if (hc->orig_is_https && utility_http_ascii_ieq(name, "Location")) {
        if (strncmp(value, "http://", 7U) == 0 || strncmp(value, "HTTP://", 7U) == 0) {
            hc->downgrade_blocked = 1;
            return -1;
        }
    }
    return 0;
}

static int pz_url_validate(const char *url, size_t len, int *out_is_https) {
    size_t i;
    if (!url || len < 8U || len > 4096U) return -1;
    for (i = 0U; i < len; i++) {
        unsigned char c = (unsigned char)url[i];
        if (c < 0x21U || c == 0x7FU) return -1; /* rejects NUL, CR, LF, spaces, ctl */
    }
    if (len >= 8U && memcmp(url, "https://", 8U) == 0) {
        *out_is_https = 1;
        return 0;
    }
    if (len >= 7U && memcmp(url, "http://", 7U) == 0) {
        *out_is_https = 0;
        return 0;
    }
    return -1;
}

int perlz_sys_http_get(perlz_thr_t *thr, const char *url, size_t url_len, perlz_val_t *out) {
    char *url_copy = NULL;
    utility_net_session_t *sess = NULL;
    pz_http_ctx_t *hc = NULL;
    utility_net_req_t req;
    utility_net_resp_t resp;
    int is_https = 0;
    utility_error_t nrc;
    int rc = -1;

    if (!thr || !out) return -1;
    if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_NET) == 0U) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        thr->abi_fault_override = PERLZ_ERR_PERM;
        return -1;
    }
    if (pz_url_validate(url, url_len, &is_https) != 0) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        return -1;
    }

    url_copy = (char *)malloc(url_len + 1U);
    hc = (pz_http_ctx_t *)calloc(1U, sizeof(pz_http_ctx_t));
    if (!url_copy || !hc) {
        free(url_copy);
        free(hc);
        thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION;
        return -1;
    }
    memcpy(url_copy, url, url_len);
    url_copy[url_len] = '\0';

    perlz_strbuf_init(&hc->sb);
    hc->max_bytes = pz_sys_mem_budget(thr);
    hc->orig_is_https = is_https;

    sess = utility_net_session_create(NULL, UTILITY_PROTO_HTTP1_1);
    if (!sess) {
        thr->fault = UTILITY_ERROR_MEMORY_ALLOCATION;
        goto done;
    }
    /* Per-session TLS 1.3 driver binding (zero global mutation, TSan-safe) */
    utility_net_session_set_tls_driver(sess, &g_utility_tls13_driver);

    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.method = "GET";
    req.url = url_copy;
    req.max_redirects = 5;
    req.connect_timeout_ms = 5000;
    req.io_timeout_ms = 5000;
    req.body_sink = pz_http_body_sink;
    req.body_sink_ctx = hc;
    req.header_cb = pz_http_header_cb;
    req.header_cb_ctx = hc;

    nrc = utility_net_execute(sess, &req, &resp);
    if (hc->bomb_hit) {
        thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
        goto done;
    }
    if (hc->downgrade_blocked) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        goto done;
    }
    if (nrc != UTILITY_SUCCESS) {
        thr->fault = nrc;
        goto done;
    }

    rc = perlz_val_str_owned(thr, hc->sb.data ? hc->sb.data : "", hc->sb.len, out);
done:
    if (sess) utility_net_session_destroy(sess);
    if (hc) {
        perlz_strbuf_free(&hc->sb);
        free(hc);
    }
    free(url_copy);
    return rc;
}
