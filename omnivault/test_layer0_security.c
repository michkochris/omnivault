/******************************************************************************
- Filename:    test_layer0_security.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-25
- Description: Strict ANSI C89 Layer 0 Adversarial Security Test Harness
               (SEC-01 through SEC-06):
               - SEC-01: Constant-time ct_memcmp & volatile zeroize
               - SEC-02: Checked integer overflow guards (u64 & size_t)
               - SEC-03: Path traversal, NUL injection & symlink-swap rejection
               - SEC-04: Codec bomb caps (DEFLATE / XZ / ZSTD)
               - SEC-05: HTTP framing caps & UTILITY_STATE_FAULT terminal latch
               - SEC-06: Kernel SO_PEERCRED credential extraction
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_security.h"
#include "utility_state.h"
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* File-scope C89 static assertion */
UTILITY_STATIC_ASSERT(UTILITY_SEC_MAX_SYMLINKS >= 512U, test_symlink_cap);

enum {
    ST_INIT = 0,
    ST_HEADERS = 1,
    ST_BODY = 2,
    ST_DONE = 3
};

enum {
    EV_START = 10,
    EV_HDR_OK = 11,
    EV_BODY_OK = 12,
    EV_HOSTILE = 99
};

static const utility_sm_rule_t g_test_rules[] = {
    { ST_INIT,    EV_START,   ST_HEADERS, NULL },
    { ST_HEADERS, EV_HDR_OK,  ST_BODY,    NULL },
    { ST_BODY,    EV_BODY_OK, ST_DONE,    NULL }
};

int main(void) {
    int failed = 0;

    /* SEC-01: ct_memcmp & volatile zeroize */
    {
        unsigned char a[32];
        unsigned char b[32];
        unsigned char c[32];
        size_t i;
        int all_zero = 1;

        for (i = 0U; i < sizeof(a); i++) {
            a[i] = (unsigned char)(0xA0U + i);
            b[i] = a[i];
            c[i] = a[i];
        }
        c[31] ^= 0x01U;

        utility_sec_zeroize(b, sizeof(b));
        for (i = 0U; i < sizeof(b); i++) {
            if (b[i] != 0U) {
                all_zero = 0;
            }
        }

        if (utility_sec_ct_memcmp(a, a, sizeof(a)) == 0 &&
            utility_sec_ct_memcmp(a, c, sizeof(a)) != 0 &&
            all_zero == 1) {
            printf("[SEC-01]  ct_memcmp & volatile zeroize               : PASS\n");
        } else {
            printf("[SEC-01]  ct_memcmp & volatile zeroize               : FAIL\n");
            failed++;
        }
    }

    /* SEC-02: Checked integer overflow guards */
    {
        uint64_t max64 = UTILITY_U64_C(0xFFFFFFFFUL, 0xFFFFFFFFUL);
        uint64_t out64 = 0U;
        size_t outsz = 0U;
        int ok = 1;

        if (utility_sec_add_u64(max64, 1U, &out64) != UTILITY_ERR_SEC_OVERFLOW) ok = 0;
        if (utility_sec_mul_u64(max64, 2U, &out64) != UTILITY_ERR_SEC_OVERFLOW) ok = 0;
        if (utility_sec_add_u64(100U, 200U, &out64) != UTILITY_SUCCESS || out64 != 300U) ok = 0;
        if (utility_sec_mul_u64(16U, 4096U, &out64) != UTILITY_SUCCESS || out64 != 65536U) ok = 0;
        if (utility_sec_add_size(SIZE_MAX, 1U, &outsz) != UTILITY_ERR_SEC_OVERFLOW) ok = 0;
        if (utility_sec_mul_size(SIZE_MAX / 2U + 2U, 2U, &outsz) != UTILITY_ERR_SEC_OVERFLOW) ok = 0;

        if (ok) {
            printf("[SEC-02]  Checked integer overflow guards            : PASS\n");
        } else {
            printf("[SEC-02]  Checked integer overflow guards            : FAIL\n");
            failed++;
        }
    }

    /* SEC-03: Path traversal, NUL injection & mid-archive symlink-swap rejection */
    {
        static utility_sec_symlink_table_t tbl;
        const char nul_path[] = { 'u', 's', 'r', '\0', 'b', 'i', 'n' };
        int ok = 1;

        utility_sec_symlink_init(&tbl);
        if (utility_sec_path_check("usr/bin/arch-utils", 18U) != UTILITY_SUCCESS) ok = 0;
        if (utility_sec_path_check("../etc/shadow", 13U) != UTILITY_ERR_SEC_TRAVERSAL) ok = 0;
        if (utility_sec_path_check("usr/../../etc/passwd", 20U) != UTILITY_ERR_SEC_TRAVERSAL) ok = 0;
        if (utility_sec_path_check("/etc/passwd", 11U) != UTILITY_ERR_SEC_TRAVERSAL) ok = 0;
        if (utility_sec_path_check(nul_path, sizeof(nul_path)) != UTILITY_ERR_SEC_TRAVERSAL) ok = 0;

        /* Escaping symlink target rejected immediately */
        if (utility_sec_symlink_record(&tbl, "usr/escape", "/etc") != UTILITY_ERR_SEC_SYMLINK_ESCAPE) ok = 0;
        if (utility_sec_symlink_record(&tbl, "usr/escape2", "../../etc") != UTILITY_ERR_SEC_TRAVERSAL &&
            utility_sec_symlink_record(&tbl, "usr/escape2", "../../etc") != UTILITY_ERR_SEC_SYMLINK_ESCAPE) ok = 0;

        /* Benign relative symlink recorded, then mid-archive write THROUGH symlink prefix rejected */
        if (utility_sec_symlink_record(&tbl, "usr/local/linkdir", "realdir") != UTILITY_SUCCESS) ok = 0;
        if (utility_sec_symlink_check_entry(&tbl, "usr/local/linkdir/payload") != UTILITY_ERR_SEC_SYMLINK_ESCAPE) ok = 0;
        if (utility_sec_symlink_check_entry(&tbl, "usr/local/other/payload") != UTILITY_SUCCESS) ok = 0;

        if (ok) {
            printf("[SEC-03]  Path traversal & symlink-swap rejection    : PASS\n");
        } else {
            printf("[SEC-03]  Path traversal & symlink-swap rejection    : FAIL\n");
            failed++;
        }
    }

    /* SEC-04: Codec bomb caps (DEFLATE / XZ / ZSTD) */
    {
        utility_sec_codec_cap_t cap;
        int ok = 1;

        utility_sec_codec_cap_defaults(&cap);
        /* Normal expansion passes */
        if (utility_sec_codec_check(&cap, 1024UL * 1024UL, 8UL * 1024UL * 1024UL, 8UL * 1024UL * 1024UL) != UTILITY_SUCCESS) ok = 0;
        /* Bomb ratio (> 200:1 on > 1 MiB output) rejected */
        if (utility_sec_codec_check(&cap, 4096UL, 16UL * 1024UL * 1024UL, 32768UL) != UTILITY_ERR_SEC_BOMB_CAP) ok = 0;
        /* Bomb output cap (> 256 MiB) rejected */
        if (utility_sec_codec_check(&cap, 64UL * 1024UL * 1024UL, 512UL * 1024UL * 1024UL, 8UL * 1024UL * 1024UL) != UTILITY_ERR_SEC_BOMB_CAP) ok = 0;
        /* Bomb sliding window (> 64 MiB) rejected */
        if (utility_sec_codec_check(&cap, 1024UL, 4096UL, 128UL * 1024UL * 1024UL) != UTILITY_ERR_SEC_BOMB_CAP) ok = 0;

        if (ok) {
            printf("[SEC-04]  Codec bomb caps (DEFLATE / XZ / ZSTD)      : PASS\n");
        } else {
            printf("[SEC-04]  Codec bomb caps (DEFLATE / XZ / ZSTD)      : FAIL\n");
            failed++;
        }
    }

    /* SEC-05: HTTP framing caps & UTILITY_STATE_FAULT terminal latch */
    {
        utility_sec_http_limits_t lim;
        utility_sm_t sm;
        int ok = 1;

        utility_sec_http_limits_defaults(&lim);
        if (utility_sec_http_check_line(&lim, 128U) != UTILITY_SUCCESS) ok = 0;
        if (utility_sec_http_check_line(&lim, 65536U) != UTILITY_ERR_SEC_BOMB_CAP) ok = 0;
        if (utility_sec_http_check_chunk(&lim, UTILITY_U64_C(1UL, 0UL)) != UTILITY_ERR_SEC_BOMB_CAP) ok = 0;
        if (utility_sec_http_check_redirect(&lim, 6U) != UTILITY_ERR_SEC_BOMB_CAP) ok = 0;

        utility_sm_init(&sm, ST_INIT, g_test_rules, sizeof(g_test_rules) / sizeof(g_test_rules[0]), NULL, NULL);
        if (utility_sm_step_strict(&sm, EV_START) != UTILITY_SUCCESS) ok = 0;
        /* Hostile out-of-order event must latch UTILITY_STATE_FAULT */
        if (utility_sm_step_strict(&sm, EV_HOSTILE) != UTILITY_ERR_SEC_FAULT_STATE) ok = 0;
        if (!utility_sm_is_faulted(&sm)) ok = 0;
        /* Once latched, even valid transitions and force_state MUST fail */
        if (utility_sm_step(&sm, EV_HDR_OK) != UTILITY_ERR_SEC_FAULT_STATE) ok = 0;
        if (utility_sm_force_state(&sm, ST_DONE, EV_BODY_OK) != UTILITY_ERR_SEC_FAULT_STATE) ok = 0;
        /* Only explicit reset clears fault */
        utility_sm_reset(&sm, ST_INIT);
        if (utility_sm_is_faulted(&sm)) ok = 0;

        if (ok) {
            printf("[SEC-05]  HTTP/TLS STATE_FAULT terminal latch        : PASS\n");
        } else {
            printf("[SEC-05]  HTTP/TLS STATE_FAULT terminal latch        : FAIL\n");
            failed++;
        }
    }

    /* SEC-06: SO_PEERCRED kernel credential extractor */
    {
        int sv[2];
        utility_sec_peercred_t cred;
        int ok = 0;

        sv[0] = -1;
        sv[1] = -1;
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0) {
            if (utility_sec_get_peercred(sv[0], &cred) == UTILITY_SUCCESS &&
                cred.pid == (int32_t)getpid() &&
                cred.uid == (uint32_t)getuid() &&
                cred.gid == (uint32_t)getgid()) {
                ok = 1;
            }
            close(sv[0]);
            close(sv[1]);
        }
        /* Invalid fd must return UTILITY_ERR_SEC_PEERCRED */
        if (utility_sec_get_peercred(-1, &cred) != UTILITY_ERR_SEC_PEERCRED) {
            ok = 0;
        }

        if (ok) {
            printf("[SEC-06]  SO_PEERCRED kernel credential extractor    : PASS\n");
        } else {
            printf("[SEC-06]  SO_PEERCRED kernel credential extractor    : FAIL\n");
            failed++;
        }
    }

    return (failed == 0) ? 0 : 1;
}
