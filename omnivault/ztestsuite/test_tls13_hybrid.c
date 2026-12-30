/******************************************************************************
- Filename:    test_tls13_hybrid.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-23
- Description: Pure ANSI C89 Verification Suite for Layer 0 Post-Quantum Hybrid
               TLS 1.3 (FIPS 202 Keccak-f[1600], FIPS 203 ML-KEM-768 KATs,
               RFC 10024 ClientHello/HRR wire audit, and live TLS 1.3 probe).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_portable.h"
#include "utility_keccak.h"
#include "utility_mlkem768.h"
#include "utility_tls13_hybrid.h"

#include <sys/socket.h>
#include <sys/time.h>
#include <netdb.h>
#include <arpa/inet.h>

static int g_pass = 0;
static int g_fail = 0;

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static int hex_decode(const char *hex, unsigned char *out, size_t out_len) {
    size_t i;
    if (strlen(hex) != out_len * 2U) {
        return -1;
    }
    for (i = 0U; i < out_len; i++) {
        int hi = hex_nibble(hex[2U * i]);
        int lo = hex_nibble(hex[2U * i + 1U]);
        if (hi < 0 || lo < 0) {
            return -1;
        }
        out[i] = (unsigned char)((hi << 4) | lo);
    }
    return 0;
}

static void print_hex(const unsigned char *buf, size_t len) {
    size_t i;
    for (i = 0U; i < len; i++) {
        printf("%02x", (unsigned int)buf[i]);
    }
}

static void check_bytes(const char *name, const unsigned char *got, const char *expected_hex, size_t len) {
    unsigned char exp_buf[64];
    if (len > sizeof(exp_buf) || hex_decode(expected_hex, exp_buf, len) != 0) {
        printf("  [FAIL] %s (invalid test vector)\n", name);
        g_fail++;
        return;
    }
    if (memcmp(got, exp_buf, len) == 0) {
        printf("  [PASS] %s\n", name);
        g_pass++;
    } else {
        printf("  [FAIL] %s\n    got: ", name);
        print_hex(got, len);
        printf("\n    exp: %s\n", expected_hex);
        g_fail++;
    }
}

static void check_cond(const char *name, int cond) {
    if (cond) {
        printf("  [PASS] %s\n", name);
        g_pass++;
    } else {
        printf("  [FAIL] %s\n", name);
        g_fail++;
    }
}

/* ============================================================================
 * Suite 1 & 2: FIPS 202 Keccak-f[1600] KATs, pos == rate-1, & Incremental XOF
 * ========================================================================== */

static void test_fips202_keccak(void) {
    unsigned char out32[32];
    unsigned char out64[64];
    unsigned char fill[200];
    unsigned char xof_oneshot[504];
    unsigned char xof_chunked[504];
    utility_keccak_ctx_t ctx;
    size_t i;

    printf("\n[Suite 1] FIPS 202 Keccak-f[1600] KATs & pos == rate-1 Boundaries\n");
    memset(fill, 'A', sizeof(fill));

    utility_sha3_256((const unsigned char *)"", 0U, out32);
    check_bytes("SHA3-256(\"\")", out32,
        "a7ffc6f8bf1ed76651c14756a061d662f580ff4de43b49fa82d80a4b80f8434a", 32U);

    utility_sha3_256((const unsigned char *)"abc", 3U, out32);
    check_bytes("SHA3-256(\"abc\")", out32,
        "3a985da74fe225b2045c172d6bd390bd855f086e3e9d525b46bfe24511431532", 32U);

    utility_sha3_256(fill, 135U, out32);
    check_bytes("SHA3-256(135*'A') [pos == rate-1 ^= 0x86]", out32,
        "fb26b42ffe085f98796486a734c0639a8935a7845268ac2be76b6655d86d1d65", 32U);

    utility_sha3_256(fill, 136U, out32);
    check_bytes("SHA3-256(136*'A') [exact rate boundary]", out32,
        "79844415e23c145454710f8945be68d63311a9636e38258e400317794ee1b694", 32U);

    utility_sha3_512((const unsigned char *)"", 0U, out64);
    check_bytes("SHA3-512(\"\")", out64,
        "a69f73cca23a9ac5c8b567dc185a756e97c982164fe25859e0d1dcc1475c80a6"
        "15b2123af1f5f94c11e3e9402c3ac558f500199d95b6d3e301758586281dcd26", 64U);

    utility_sha3_512((const unsigned char *)"abc", 3U, out64);
    check_bytes("SHA3-512(\"abc\")", out64,
        "b751850b1a57168a5693cd924b6b096e08f621827444f70d884f5d0240d2712e"
        "10e116e9192af3c91a7ec57647e3934057340b4cf408d5a56592f8274eec53f0", 64U);

    utility_sha3_512(fill, 71U, out64);
    check_bytes("SHA3-512(71*'A') [pos == rate-1 ^= 0x86]", out64,
        "e9e7f1016227a4d58c3a2c597adc2f58de10b6e78f17ff079624fede5eb8341b"
        "f0ebeda4f8296d5a070751ab3b7ffa48d35950f793e21f9c16c095b3b354da5e", 64U);

    utility_shake128((const unsigned char *)"", 0U, out32, 32U);
    check_bytes("SHAKE-128(\"\", 32)", out32,
        "7f9c2ba4e88f827d616045507605853ed73b8093f6efbc88eb1a6eacfa66ef26", 32U);

    utility_shake128(fill, 167U, out32, 32U);
    check_bytes("SHAKE-128(167*'A', 32) [pos == rate-1 ^= 0x9F]", out32,
        "c9397bec1bf0c5cd659e62b20ea71524f539555f50ea8f9465b0fab401d9bce6", 32U);

    utility_shake256((const unsigned char *)"", 0U, out32, 32U);
    check_bytes("SHAKE-256(\"\", 32)", out32,
        "46b9dd2b0ba88d13233b3feb743eeb243fcd52ea62b81b82b50c27646ed5762f", 32U);

    utility_shake256(fill, 135U, out32, 32U);
    check_bytes("SHAKE-256(135*'A', 32) [pos == rate-1 ^= 0x9F]", out32,
        "a9fa2cdfbc5f74e049c2111143e35c69152266c4d66a56fa5164ea640c34b5f2", 32U);

    /* Suite 2: Incremental 3-byte SHAKE-128 squeeze continuity across 3 full 168-byte blocks */
    utility_shake128(fill, 34U, xof_oneshot, sizeof(xof_oneshot));
    utility_shake128_init(&ctx);
    utility_shake128_absorb(&ctx, fill, 17U);
    utility_shake128_absorb(&ctx, fill + 17U, 17U);
    utility_shake128_finalize(&ctx);
    for (i = 0U; i < sizeof(xof_chunked); i += 3U) {
        utility_shake128_squeeze(&ctx, xof_chunked + i, 3U);
    }
    check_cond("SHAKE-128 168x3-byte incremental squeeze == 504-byte one-shot",
               memcmp(xof_oneshot, xof_chunked, sizeof(xof_oneshot)) == 0);
}

/* ============================================================================
 * Suite 3 & 4: NIST FIPS 203 ML-KEM-768 Math, ACVP KATs, & Security Bounds
 * ========================================================================== */

static void run_mlkem_kat(
    const char *label,
    const unsigned char d[32],
    const unsigned char z[32],
    const unsigned char m[32],
    const char *exp_ek_sha3,
    const char *exp_dk_sha3,
    const char *exp_ct_sha3,
    const char *exp_ss_hex,
    const char *exp_kbar_flip0_hex
) {
    unsigned char ek[UTILITY_MLKEM768_EK_BYTES];
    unsigned char dk[UTILITY_MLKEM768_DK_BYTES];
    unsigned char ct[UTILITY_MLKEM768_CT_BYTES];
    unsigned char ss_enc[UTILITY_MLKEM768_SS_BYTES];
    unsigned char ss_dec[UTILITY_MLKEM768_SS_BYTES];
    unsigned char ss_bad[UTILITY_MLKEM768_SS_BYTES];
    unsigned char digest[32];
    char msg[128];

    sprintf(msg, "%s keygen_internal returns 0", label);
    check_cond(msg, utility_mlkem768_keygen_internal(ek, dk, d, z) == 0);

    utility_sha3_256(ek, sizeof(ek), digest);
    sprintf(msg, "%s SHA3-256(ek[1184])", label);
    check_bytes(msg, digest, exp_ek_sha3, 32U);

    utility_sha3_256(dk, sizeof(dk), digest);
    sprintf(msg, "%s SHA3-256(dk[2400])", label);
    check_bytes(msg, digest, exp_dk_sha3, 32U);

    sprintf(msg, "%s encaps_internal returns 0", label);
    check_cond(msg, utility_mlkem768_encaps_internal(ct, ss_enc, ek, m) == 0);

    utility_sha3_256(ct, sizeof(ct), digest);
    sprintf(msg, "%s SHA3-256(ct[1088])", label);
    check_bytes(msg, digest, exp_ct_sha3, 32U);

    sprintf(msg, "%s encaps shared secret (32B)", label);
    check_bytes(msg, ss_enc, exp_ss_hex, 32U);

    sprintf(msg, "%s decaps returns 0", label);
    check_cond(msg, utility_mlkem768_decaps(ss_dec, ct, dk) == 0);

    sprintf(msg, "%s decaps shared secret == encaps shared secret", label);
    check_bytes(msg, ss_dec, exp_ss_hex, 32U);

    /* Implicit rejection check: flip bit 0 of ciphertext -> must yield exact J(z || ct') */
    ct[0] ^= 0x01U;
    sprintf(msg, "%s decaps(corrupted ct) returns 0 (implicit rejection)", label);
    check_cond(msg, utility_mlkem768_decaps(ss_bad, ct, dk) == 0);

    sprintf(msg, "%s decaps(corrupted ct) == J(z || ct')", label);
    check_bytes(msg, ss_bad, exp_kbar_flip0_hex, 32U);
}

static void test_fips203_mlkem768(void) {
    unsigned char d[32];
    unsigned char z[32];
    unsigned char m[32];
    unsigned char ek[UTILITY_MLKEM768_EK_BYTES];
    unsigned char dk[UTILITY_MLKEM768_DK_BYTES];
    unsigned char ct[UTILITY_MLKEM768_CT_BYTES];
    unsigned char ss[UTILITY_MLKEM768_SS_BYTES];
    unsigned int i;

    printf("\n[Suite 2] NIST FIPS 203 ML-KEM-768 Math, ACVP KATs & Security Checks\n");

    check_cond("utility_mlkem768_selftest_math() (Compress_d[0..3328] & NTT identity)",
               utility_mlkem768_selftest_math() == 0);

    /* Vector 0: all-zero (d, z, m) */
    memset(d, 0, sizeof(d));
    memset(z, 0, sizeof(z));
    memset(m, 0, sizeof(m));
    run_mlkem_kat(
        "ML-KEM-768 VEC0_ZERO",
        d, z, m,
        "07f81a8b0e266a3ee92d3a63cdae5cff921905544c9dd797a849e1d054180eca",
        "b476cca5af51be72dd16e096491931b4c7c2236772d3a091d6cff0287e83c70b",
        "458a9896b26a4cba613b45288e09d89f688d69f181d4f11e3c486057fb3066ac",
        "b4d29cd55bab43e16554b74b9098cdfce583996c968bcd2cfd1ad9455e351fbf",
        "48bd302115c9ec6fbf24885b7e3d1bbbd2c8f57072d1f0e2479828451742fd55"
    );

    /* Vector 1: sequential (d=0..31, z=32..63, m=64..95) */
    for (i = 0U; i < 32U; i++) {
        d[i] = (unsigned char)i;
        z[i] = (unsigned char)(32U + i);
        m[i] = (unsigned char)(64U + i);
    }
    run_mlkem_kat(
        "ML-KEM-768 VEC1_SEQ",
        d, z, m,
        "a24e16d8f8f9383a95b77050f4d9fd2f5733eec1d63ef3c23ebf9918173669a7",
        "1149f17c3c4ac6ab1e3e2d9d8bd0171355ac0fa31bb8855c48ceade874c0864b",
        "b4cfbd24cef67afd3764276c6980e0f88f8e9ca57f59b7f12fe1a9c1e72f4710",
        "9cddd089ffe70e3996e76f7c8d06746df34d07e8657bc0fcf2bb0e1c3084aea1",
        "dcfc80c6db46ff7028e3a4398651c063ae7a42c107a6dc8cb07141861698ab92"
    );

    /* Security Check 1: Malformed ek with 12-bit coefficient = 3329 (0x0D01) MUST be rejected */
    (void)utility_mlkem768_keygen_internal(ek, dk, d, z);
    ek[0] = 0x01U;
    ek[1] = (unsigned char)((ek[1] & 0xF0U) | 0x0DU); /* t0 = 0x0D01 = 3329 == q */
    check_cond("FIPS 203 §7.2 rejects ek with coefficient >= 3329",
               utility_mlkem768_encaps_internal(ct, ss, ek, m) == -1);

    /* Security Check 2: Corrupted dk hash H(ek) MUST be rejected by decaps */
    (void)utility_mlkem768_keygen_internal(ek, dk, d, z);
    (void)utility_mlkem768_encaps_internal(ct, ss, ek, m);
    dk[1152U + 1184U] ^= 0x80U; /* flip bit inside H(ek) */
    check_cond("FIPS 203 §7.3 rejects dk with corrupted H(ek)",
               utility_mlkem768_decaps(ss, ct, dk) == -1);
}

/* ============================================================================
 * Suite 3: RFC 10024 ClientHello & HRR CH2 Wire-Format Verification
 * ========================================================================== */

static void test_rfc10024_client_hello_wire(void) {
    unsigned char rand32[32];
    unsigned char sid32[32];
    unsigned char ek[UTILITY_MLKEM768_EK_BYTES];
    unsigned char xpub[32];
    unsigned char cookie[16];
    unsigned char ch[4096];
    size_t ch_len;
    size_t pos;
    size_t ext_end;
    int found_groups = 0;
    int found_keyshare = 0;
    int found_cookie = 0;
    size_t i;

    printf("\n[Suite 3] RFC 10024 ClientHello & HRR CH2 Wire-Format Audit\n");

    for (i = 0U; i < 32U; i++) {
        rand32[i] = (unsigned char)(0xA0U + i);
        sid32[i]  = (unsigned char)(0xB0U + i);
        xpub[i]   = (unsigned char)(0xC0U + i);
    }
    for (i = 0U; i < sizeof(ek); i++) {
        ek[i] = (unsigned char)(i & 0xFFU);
    }
    for (i = 0U; i < sizeof(cookie); i++) {
        cookie[i] = (unsigned char)(0x50U + i);
    }

    /* 1. Dual-offer ClientHello (0x11EC + 0x001D) */
    ch_len = utility_tls13_hybrid_format_client_hello(
        ch, sizeof(ch), "fedoraproject.org", rand32, sid32, ek, xpub, 0U, NULL, 0U
    );
    check_cond("Dual-offer ClientHello builds cleanly (>1350 B, <4096 B)",
               ch_len > 1350U && ch_len < sizeof(ch));
    check_cond("Driver name identifies hybrid C89 driver",
               strcmp(g_utility_tls13_driver.name, "arch-utils-tls13-hybrid-c89") == 0);

    /* Walk ClientHello extensions to audit RFC 10024 byte-exact layout */
    pos = 4U + 2U + 32U; /* hs_hdr + legacy_ver + random */
    pos += 1U + (size_t)ch[pos]; /* session_id */
    pos += 2U + (((size_t)ch[pos] << 8) | (size_t)ch[pos + 1]); /* cipher_suites */
    pos += 1U + (size_t)ch[pos]; /* compression_methods */
    ext_end = pos + 2U + (((size_t)ch[pos] << 8) | (size_t)ch[pos + 1]);
    pos += 2U;
    check_cond("ClientHello extensions end matches total handshake length", ext_end == ch_len);

    while (pos + 4U <= ext_end) {
        uint16_t etype = (uint16_t)(((uint16_t)ch[pos] << 8) | (uint16_t)ch[pos + 1]);
        size_t elen = ((size_t)ch[pos + 2] << 8) | (size_t)ch[pos + 3];
        pos += 4U;

        if (etype == 0x000AU && elen == 6U) {
            uint16_t g0 = (uint16_t)(((uint16_t)ch[pos + 2] << 8) | (uint16_t)ch[pos + 3]);
            uint16_t g1 = (uint16_t)(((uint16_t)ch[pos + 4] << 8) | (uint16_t)ch[pos + 5]);
            found_groups = (g0 == 0x11ECU && g1 == 0x001DU);
        } else if (etype == 0x0033U) {
            size_t list_len = ((size_t)ch[pos] << 8) | (size_t)ch[pos + 1];
            uint16_t k0_grp = (uint16_t)(((uint16_t)ch[pos + 2] << 8) | (uint16_t)ch[pos + 3]);
            uint16_t k0_len = (uint16_t)(((uint16_t)ch[pos + 4] << 8) | (uint16_t)ch[pos + 5]);
            size_t k1_off = pos + 6U + 1216U;
            uint16_t k1_grp = (uint16_t)(((uint16_t)ch[k1_off] << 8) | (uint16_t)ch[k1_off + 1]);
            uint16_t k1_len = (uint16_t)(((uint16_t)ch[k1_off + 2] << 8) | (uint16_t)ch[k1_off + 3]);
            int ek_first = (memcmp(ch + pos + 6U, ek, UTILITY_MLKEM768_EK_BYTES) == 0);
            int xpub_second = (memcmp(ch + pos + 6U + UTILITY_MLKEM768_EK_BYTES, xpub, 32U) == 0);
            int xpub_fallback = (memcmp(ch + k1_off + 4U, xpub, 32U) == 0);
            found_keyshare = (list_len == 1256U && k0_grp == 0x11ECU && k0_len == 1216U &&
                              k1_grp == 0x001DU && k1_len == 32U &&
                              ek_first && xpub_second && xpub_fallback);
        }
        pos += elen;
    }
    check_cond("supported_groups (0x000A) offers [0x11EC, 0x001D]", found_groups);
    check_cond("key_share (0x0033) RFC 10024 layout: [0x11EC: ek||x25519 (1216B), 0x001D: x25519 (32B)]",
               found_keyshare);

    /* 2. HRR ClientHello2 (single 0x001D group + cookie 0x002C) */
    ch_len = utility_tls13_hybrid_format_client_hello(
        ch, sizeof(ch), "fedoraproject.org", rand32, sid32, ek, xpub,
        UTILITY_TLS_GROUP_X25519, cookie, sizeof(cookie)
    );
    check_cond("HRR ClientHello2 (0x001D + cookie) builds cleanly", ch_len > 150U && ch_len < 400U);

    pos = 4U + 2U + 32U;
    pos += 1U + (size_t)ch[pos];
    pos += 2U + (((size_t)ch[pos] << 8) | (size_t)ch[pos + 1]);
    pos += 1U + (size_t)ch[pos];
    ext_end = pos + 2U + (((size_t)ch[pos] << 8) | (size_t)ch[pos + 1]);
    pos += 2U;
    found_keyshare = 0;
    while (pos + 4U <= ext_end) {
        uint16_t etype = (uint16_t)(((uint16_t)ch[pos] << 8) | (uint16_t)ch[pos + 1]);
        size_t elen = ((size_t)ch[pos + 2] << 8) | (size_t)ch[pos + 3];
        pos += 4U;
        if (etype == 0x0033U && elen == 38U) {
            uint16_t g = (uint16_t)(((uint16_t)ch[pos + 2] << 8) | (uint16_t)ch[pos + 3]);
            found_keyshare = (g == 0x001DU);
        } else if (etype == 0x002CU && elen == sizeof(cookie) + 2U) {
            found_cookie = (memcmp(ch + pos + 2U, cookie, sizeof(cookie)) == 0);
        }
        pos += elen;
    }
    check_cond("HRR ClientHello2 sends only requested 0x001D key_share", found_keyshare);
    check_cond("HRR ClientHello2 echoes exact cookie extension (0x002C)", found_cookie);
}

/* ============================================================================
 * Suite 4: Optional Live / Local TCP TLS 1.3 Handshake Probe
 * ========================================================================== */

static int run_live_connect(const char *host, const char *port, const char *sni) {
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    struct addrinfo *ai;
    int sock = -1;
    void *tls_ctx = NULL;
    utility_proto_t alpn = UTILITY_PROTO_AUTO;
    utility_error_t rc;
    char req[512];
    char resp[512];
    int would_block = 0;
    long n;
    uint16_t grp;
    uint16_t cs;
    int hrr;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(host, port, &hints, &res) != 0 || !res) {
        fprintf(stderr, "[ERROR] getaddrinfo(%s:%s) failed\n", host, port);
        return 1;
    }

    for (ai = res; ai != NULL; ai = ai->ai_next) {
        sock = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock < 0) {
            continue;
        }
        if (connect(sock, ai->ai_addr, ai->ai_addrlen) == 0) {
            break;
        }
        close(sock);
        sock = -1;
    }
    freeaddrinfo(res);

    if (sock < 0) {
        fprintf(stderr, "[ERROR] TCP connect to %s:%s failed\n", host, port);
        return 1;
    }

    {
        struct timeval tv;
        tv.tv_sec = 10;
        tv.tv_usec = 0;
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    }

    rc = g_utility_tls13_driver.connect(sock, sni ? sni : host, UTILITY_PROTO_HTTP1_1, 15000, &tls_ctx, &alpn);
    if (rc != UTILITY_SUCCESS || !tls_ctx) {
        fprintf(stderr, "[FAIL] TLS 1.3 handshake to %s:%s failed (rc=%d)\n", host, port, (int)rc);
        close(sock);
        return 1;
    }

    grp = utility_tls13_hybrid_last_group();
    cs  = utility_tls13_hybrid_last_cipher();
    hrr = utility_tls13_hybrid_last_hrr();

    printf("[PASS] TLS 1.3 Handshake OK (%s:%s)\n", host, port);
    printf("       Driver : %s\n", g_utility_tls13_driver.name);
    printf("       Group  : 0x%04X (%s)\n", (unsigned int)grp,
           (grp == UTILITY_TLS_GROUP_X25519MLKEM768) ? "X25519MLKEM768 [POST-QUANTUM HYBRID]"
                                                     : "x25519 [CLASSICAL FALLBACK]");
    printf("       Cipher : 0x%04X (%s)\n", (unsigned int)cs,
           (cs == 0x1303U) ? "TLS_CHACHA20_POLY1305_SHA256" : "TLS_AES_128_GCM_SHA256");
    printf("       HRR    : %s\n", hrr ? "yes" : "no");
    fflush(stdout);

    sprintf(req, "GET / HTTP/1.1\r\nHost: %.200s\r\nUser-Agent: omnivault-pqc-test/1.0\r\nConnection: close\r\n\r\n",
            sni ? sni : host);
    n = g_utility_tls13_driver.write(tls_ctx, req, strlen(req), &would_block);
    if (n > 0) {
        memset(resp, 0, sizeof(resp));
        n = g_utility_tls13_driver.read(tls_ctx, resp, sizeof(resp) - 1U, &would_block);
        if (n > 0) {
            char *eol = strchr(resp, '\r');
            if (!eol) eol = strchr(resp, '\n');
            if (eol) *eol = '\0';
            printf("       HTTP   : %s\n", resp);
        }
    }

    g_utility_tls13_driver.close(tls_ctx);
    close(sock);
    return 0;
}

int main(int argc, char **argv) {
    if (argc >= 4 && strcmp(argv[1], "--connect") == 0) {
        const char *sni = (argc >= 5) ? argv[4] : argv[2];
        return run_live_connect(argv[2], argv[3], sni);
    }

    printf("======================================================================\n");
    printf("  OMNIVAULT LAYER 0 HYBRID PQC TLS 1.3 VERIFICATION SUITE (C89)\n");
    printf("  FIPS 202 (Keccak-f[1600]) + FIPS 203 (ML-KEM-768) + RFC 10024\n");
    printf("======================================================================\n");

    test_fips202_keccak();
    test_fips203_mlkem768();
    test_rfc10024_client_hello_wire();

    printf("\n======================================================================\n");
    printf("  SUMMARY: %d passed, %d failed\n", g_pass, g_fail);
    printf("======================================================================\n");
    return (g_fail == 0) ? 0 : 1;
}
