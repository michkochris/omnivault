/******************************************************************************
- Filename:    test_rpm_v6.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-25
- Description: Strict ANSI C89 Phase 2 RPM v6 Verification Harness:
               1. Dual-signature coexistence: Tag 278 (RPMSIGTAG_OPENPGP)
                  tracked alongside legacy Tag 268 (RPMSIGTAG_RSA)
               2. 64 KB keyring/signature buffer: synthetic 45 KB hybrid
                  OpenPGP v6 packet accepted without truncation or overflow
               3. Header-only payload digest: RPMTAG_PAYLOADSHA256 (5092) &
                  RPMTAG_PAYLOADSHA256ALT (5097) pass intact (incl. uppercase
                  case-insensitive hex) and reject 1-byte corrupted payload
               4. Strict ascending header tag order: out-of-order tag rejected
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_tri_pkg.h"
#include "utility_digestion.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void put_be32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)((v >> 24) & 0xFFU);
    p[1] = (unsigned char)((v >> 16) & 0xFFU);
    p[2] = (unsigned char)((v >> 8)  & 0xFFU);
    p[3] = (unsigned char)(v & 0xFFU);
}

typedef struct {
    uint32_t tag;
    uint32_t type;
    uint32_t count;
    const unsigned char *data;
    uint32_t data_len;
} test_hdr_entry_t;

static int write_rpm_header_block(
    FILE *fp,
    const test_hdr_entry_t *entries,
    uint32_t nindex,
    int pad_to_8
) {
    unsigned char intro[16];
    unsigned char *idx_buf;
    unsigned char *store_buf;
    uint32_t store_size = 0;
    uint32_t i;
    uint32_t cur_off = 0;

    for (i = 0; i < nindex; i++) {
        store_size += entries[i].data_len;
    }

    idx_buf = (unsigned char *)calloc((size_t)nindex, 16U);
    store_buf = (unsigned char *)calloc(store_size > 0U ? (size_t)store_size : 1U, 1U);
    if (!idx_buf || !store_buf) {
        free(idx_buf);
        free(store_buf);
        return -1;
    }

    for (i = 0; i < nindex; i++) {
        put_be32(idx_buf + i * 16U + 0U, entries[i].tag);
        put_be32(idx_buf + i * 16U + 4U, entries[i].type);
        put_be32(idx_buf + i * 16U + 8U, cur_off);
        put_be32(idx_buf + i * 16U + 12U, entries[i].count);
        if (entries[i].data_len > 0U) {
            memcpy(store_buf + cur_off, entries[i].data, entries[i].data_len);
            cur_off += entries[i].data_len;
        }
    }

    intro[0] = 0x8EU;
    intro[1] = 0xADU;
    intro[2] = 0xE8U;
    intro[3] = 0x01U;
    memset(intro + 4, 0, 4);
    put_be32(intro + 8, nindex);
    put_be32(intro + 12, store_size);

    if (fwrite(intro, 1U, 16U, fp) != 16U ||
        (nindex > 0U && fwrite(idx_buf, 1U, (size_t)nindex * 16U, fp) != (size_t)nindex * 16U) ||
        (store_size > 0U && fwrite(store_buf, 1U, store_size, fp) != store_size)) {
        free(idx_buf);
        free(store_buf);
        return -1;
    }

    if (pad_to_8) {
        uint32_t raw_body = nindex * 16U + store_size;
        uint32_t pad = (8U - (raw_body & 7U)) & 7U;
        unsigned char zeros[8];
        memset(zeros, 0, sizeof(zeros));
        if (pad > 0U && fwrite(zeros, 1U, pad, fp) != pad) {
            free(idx_buf);
            free(store_buf);
            return -1;
        }
    }

    free(idx_buf);
    free(store_buf);
    return 0;
}

static int build_synthetic_rpm(
    const char *path,
    const test_hdr_entry_t *sig_entries,
    uint32_t sig_count,
    const test_hdr_entry_t *hdr_entries,
    uint32_t hdr_count,
    const unsigned char *payload,
    size_t payload_len
) {
    unsigned char lead[96];
    FILE *fp;

    memset(lead, 0, sizeof(lead));
    lead[0] = 0xEDU;
    lead[1] = 0xABU;
    lead[2] = 0xEEU;
    lead[3] = 0xDBU;
    lead[4] = 0x06U; /* RPM v6 major */

    fp = fopen(path, "wb");
    if (!fp) return -1;

    if (fwrite(lead, 1U, sizeof(lead), fp) != sizeof(lead)) {
        fclose(fp);
        return -1;
    }
    if (write_rpm_header_block(fp, sig_entries, sig_count, 1) != 0) {
        fclose(fp);
        return -1;
    }
    if (write_rpm_header_block(fp, hdr_entries, hdr_count, 0) != 0) {
        fclose(fp);
        return -1;
    }
    if (payload && payload_len > 0U && fwrite(payload, 1U, payload_len, fp) != payload_len) {
        fclose(fp);
        return -1;
    }
    fclose(fp);
    return 0;
}

static void compute_sha256_hex(const unsigned char *data, size_t len, char out_hex[65], int upper) {
    utility_sha256_ctx_t ctx;
    unsigned char digest[32];
    size_t i;

    utility_sha256_init(&ctx);
    utility_sha256_update(&ctx, data, len);
    utility_sha256_final(&ctx, digest);
    utility_digest_to_hex(digest, sizeof(digest), out_hex);
    if (upper) {
        for (i = 0; i < 64U; i++) {
            out_hex[i] = (char)toupper((unsigned char)out_hex[i]);
        }
    }
}

int main(void) {
    const unsigned char raw_cpio_payload[] = "07070100000000000000000000000000000000000000010000000000000000000000000000000000000000000000000000000b00000000TRAILER!!!\0\0\0\0";
    size_t payload_len = sizeof(raw_cpio_payload) - 1U;
    char tmp_path[256];
    int failed = 0;

    sprintf(tmp_path, "/tmp/test_rpm_v6_%lu.rpm", (unsigned long)getpid());

    /* TEST 1: Dual-signature coexistence (Tag 278 RPMSIGTAG_OPENPGP + Tag 268 RPMSIGTAG_RSA) */
    {
        unsigned char rsa_sig[256];
        const char openpgp_v6_pkt[] = "mQGNBF6v6gABDAC0OpenPGPv6HybridSigPacket0123456789ABCDEF";
        test_hdr_entry_t sigs[2];
        test_hdr_entry_t hdrs[6];
        utility_rpm_sig_info_t info;
        utility_error_t rc;

        memset(rsa_sig, 0x5A, sizeof(rsa_sig));
        sigs[0].tag = 268U; sigs[0].type = 7U; sigs[0].count = (uint32_t)sizeof(rsa_sig);
        sigs[0].data = rsa_sig; sigs[0].data_len = (uint32_t)sizeof(rsa_sig);
        sigs[1].tag = 278U; sigs[1].type = 8U; sigs[1].count = 1U;
        sigs[1].data = (const unsigned char *)openpgp_v6_pkt;
        sigs[1].data_len = (uint32_t)sizeof(openpgp_v6_pkt);

        hdrs[0].tag = 1000U; hdrs[0].type = 6U; hdrs[0].count = 1U; hdrs[0].data = (const unsigned char *)"rpmv6-dual"; hdrs[0].data_len = 11U;
        hdrs[1].tag = 1001U; hdrs[1].type = 6U; hdrs[1].count = 1U; hdrs[1].data = (const unsigned char *)"1.0"; hdrs[1].data_len = 4U;
        hdrs[2].tag = 1002U; hdrs[2].type = 6U; hdrs[2].count = 1U; hdrs[2].data = (const unsigned char *)"1.fc43"; hdrs[2].data_len = 7U;
        hdrs[3].tag = 1022U; hdrs[3].type = 6U; hdrs[3].count = 1U; hdrs[3].data = (const unsigned char *)"noarch"; hdrs[3].data_len = 7U;
        hdrs[4].tag = 1124U; hdrs[4].type = 6U; hdrs[4].count = 1U; hdrs[4].data = (const unsigned char *)"cpio"; hdrs[4].data_len = 5U;
        hdrs[5].tag = 1125U; hdrs[5].type = 6U; hdrs[5].count = 1U; hdrs[5].data = (const unsigned char *)"raw"; hdrs[5].data_len = 4U;

        if (build_synthetic_rpm(tmp_path, sigs, 2U, hdrs, 6U, raw_cpio_payload, payload_len) != 0) {
            printf("[RPM-V6]  Tag 278 + Tag 268 coexistence             : FAIL (build)\n");
            failed++;
        } else {
            rc = utility_tri_pkg_rpm_inspect_ex(tmp_path, &info, 0);
            if (rc == UTILITY_SUCCESS &&
                info.has_openpgp_v6_sig == 1 &&
                info.openpgp_sig_count == 1U &&
                info.openpgp_sig_bytes == (uint32_t)(sizeof(openpgp_v6_pkt) - 1U) &&
                info.has_legacy_rsa_sig == 1 &&
                info.legacy_rsa_sig_bytes == (uint32_t)sizeof(rsa_sig) &&
                info.has_pgp_sig == 1) {
                printf("[RPM-V6]  Tag 278 + Tag 268 coexistence             : PASS\n");
            } else {
                printf("[RPM-V6]  Tag 278 + Tag 268 coexistence             : FAIL (rc=%d v6=%d rsa=%d)\n",
                       (int)rc, info.has_openpgp_v6_sig, info.has_legacy_rsa_sig);
                failed++;
            }
        }
    }

    /* TEST 2: 64 KB buffer handling synthetic 45 KB hybrid ML-DSA-87 + Ed448 OpenPGP packet */
    {
        const uint32_t pkt_len = 45U * 1024U;
        unsigned char *big_pkt = (unsigned char *)malloc((size_t)pkt_len + 1U);
        test_hdr_entry_t sigs[1];
        test_hdr_entry_t hdrs[6];
        utility_rpm_sig_info_t info;
        utility_error_t rc;

        if (!big_pkt) {
            printf("[RPM-V6]  64KB buffer (45KB hybrid OpenPGP packet)  : FAIL (oom)\n");
            failed++;
        } else {
            memset(big_pkt, 'A', pkt_len);
            big_pkt[pkt_len] = '\0';

            sigs[0].tag = 278U; sigs[0].type = 8U; sigs[0].count = 1U;
            sigs[0].data = big_pkt; sigs[0].data_len = pkt_len + 1U;

            hdrs[0].tag = 1000U; hdrs[0].type = 6U; hdrs[0].count = 1U; hdrs[0].data = (const unsigned char *)"rpmv6-45kb"; hdrs[0].data_len = 11U;
            hdrs[1].tag = 1001U; hdrs[1].type = 6U; hdrs[1].count = 1U; hdrs[1].data = (const unsigned char *)"2.0"; hdrs[1].data_len = 4U;
            hdrs[2].tag = 1002U; hdrs[2].type = 6U; hdrs[2].count = 1U; hdrs[2].data = (const unsigned char *)"1.fc43"; hdrs[2].data_len = 7U;
            hdrs[3].tag = 1022U; hdrs[3].type = 6U; hdrs[3].count = 1U; hdrs[3].data = (const unsigned char *)"noarch"; hdrs[3].data_len = 7U;
            hdrs[4].tag = 1124U; hdrs[4].type = 6U; hdrs[4].count = 1U; hdrs[4].data = (const unsigned char *)"cpio"; hdrs[4].data_len = 5U;
            hdrs[5].tag = 1125U; hdrs[5].type = 6U; hdrs[5].count = 1U; hdrs[5].data = (const unsigned char *)"raw"; hdrs[5].data_len = 4U;

            if (build_synthetic_rpm(tmp_path, sigs, 1U, hdrs, 6U, raw_cpio_payload, payload_len) != 0) {
                printf("[RPM-V6]  64KB buffer (45KB hybrid OpenPGP packet)  : FAIL (build)\n");
                failed++;
            } else {
                rc = utility_tri_pkg_rpm_inspect_ex(tmp_path, &info, 0);
                if (rc == UTILITY_SUCCESS &&
                    info.has_openpgp_v6_sig == 1 &&
                    info.openpgp_sig_bytes == pkt_len) {
                    printf("[RPM-V6]  64KB buffer (45KB hybrid OpenPGP packet)  : PASS\n");
                } else {
                    printf("[RPM-V6]  64KB buffer (45KB hybrid OpenPGP packet)  : FAIL (rc=%d bytes=%lu)\n",
                           (int)rc, (unsigned long)info.openpgp_sig_bytes);
                    failed++;
                }
            }
            free(big_pkt);
        }
    }

    /* TEST 3: Header-only PAYLOADSHA256 (5092) + ALT (5097) intact (case-insensitive) & 1-byte corrupt reject */
    {
        char sha_upper[65];
        char sha_lower[65];
        unsigned char corrupt_payload[256];
        test_hdr_entry_t sigs[1];
        test_hdr_entry_t hdrs[8];
        unsigned char dummy_sig[16];
        utility_rpm_sig_info_t info;
        utility_error_t rc_ok;
        utility_error_t rc_bad;

        memset(dummy_sig, 0x11, sizeof(dummy_sig));
        compute_sha256_hex(raw_cpio_payload, payload_len, sha_upper, 1);
        compute_sha256_hex(raw_cpio_payload, payload_len, sha_lower, 0);

        sigs[0].tag = 268U; sigs[0].type = 7U; sigs[0].count = (uint32_t)sizeof(dummy_sig);
        sigs[0].data = dummy_sig; sigs[0].data_len = (uint32_t)sizeof(dummy_sig);

        hdrs[0].tag = 1000U; hdrs[0].type = 6U; hdrs[0].count = 1U; hdrs[0].data = (const unsigned char *)"rpmv6-sha"; hdrs[0].data_len = 10U;
        hdrs[1].tag = 1001U; hdrs[1].type = 6U; hdrs[1].count = 1U; hdrs[1].data = (const unsigned char *)"3.0"; hdrs[1].data_len = 4U;
        hdrs[2].tag = 1002U; hdrs[2].type = 6U; hdrs[2].count = 1U; hdrs[2].data = (const unsigned char *)"1.fc43"; hdrs[2].data_len = 7U;
        hdrs[3].tag = 1022U; hdrs[3].type = 6U; hdrs[3].count = 1U; hdrs[3].data = (const unsigned char *)"noarch"; hdrs[3].data_len = 7U;
        hdrs[4].tag = 1124U; hdrs[4].type = 6U; hdrs[4].count = 1U; hdrs[4].data = (const unsigned char *)"cpio"; hdrs[4].data_len = 5U;
        hdrs[5].tag = 1125U; hdrs[5].type = 6U; hdrs[5].count = 1U; hdrs[5].data = (const unsigned char *)"raw"; hdrs[5].data_len = 4U;
        /* Uppercase in 5092 + lowercase in 5097 to verify case-insensitive hex handling */
        hdrs[6].tag = 5092U; hdrs[6].type = 6U; hdrs[6].count = 1U; hdrs[6].data = (const unsigned char *)sha_upper; hdrs[6].data_len = 65U;
        hdrs[7].tag = 5097U; hdrs[7].type = 6U; hdrs[7].count = 1U; hdrs[7].data = (const unsigned char *)sha_lower; hdrs[7].data_len = 65U;

        if (build_synthetic_rpm(tmp_path, sigs, 1U, hdrs, 8U, raw_cpio_payload, payload_len) != 0) {
            printf("[RPM-V6]  PAYLOADSHA256 intact / corrupt-reject     : FAIL (build ok)\n");
            failed++;
        } else {
            rc_ok = utility_tri_pkg_rpm_inspect_ex(tmp_path, &info, 1);
            memcpy(corrupt_payload, raw_cpio_payload, payload_len);
            corrupt_payload[payload_len - 5U] ^= 0x01U; /* Flip 1 bit */
            if (build_synthetic_rpm(tmp_path, sigs, 1U, hdrs, 8U, corrupt_payload, payload_len) != 0) {
                printf("[RPM-V6]  PAYLOADSHA256 intact / corrupt-reject     : FAIL (build bad)\n");
                failed++;
            } else {
                rc_bad = utility_tri_pkg_rpm_inspect_ex(tmp_path, &info, 1);
                if (rc_ok == UTILITY_SUCCESS && rc_bad == UTILITY_ERR_CHECKSUM) {
                    printf("[RPM-V6]  PAYLOADSHA256 intact / corrupt-reject     : PASS\n");
                } else {
                    printf("[RPM-V6]  PAYLOADSHA256 intact / corrupt-reject     : FAIL (ok=%d bad=%d)\n",
                           (int)rc_ok, (int)rc_bad);
                    failed++;
                }
            }
        }
    }

    /* TEST 4: Strict ascending header tag enforcement (reject out-of-order index) */
    {
        unsigned char dummy_sig[16];
        test_hdr_entry_t sigs[1];
        test_hdr_entry_t hdrs[4];
        utility_rpm_sig_info_t info;
        utility_error_t rc;

        memset(dummy_sig, 0x22, sizeof(dummy_sig));
        sigs[0].tag = 268U; sigs[0].type = 7U; sigs[0].count = (uint32_t)sizeof(dummy_sig);
        sigs[0].data = dummy_sig; sigs[0].data_len = (uint32_t)sizeof(dummy_sig);

        /* Intentionally out-of-order: 1000, 1022, 1001, 1125 */
        hdrs[0].tag = 1000U; hdrs[0].type = 6U; hdrs[0].count = 1U; hdrs[0].data = (const unsigned char *)"rpmv6-badorder"; hdrs[0].data_len = 15U;
        hdrs[1].tag = 1022U; hdrs[1].type = 6U; hdrs[1].count = 1U; hdrs[1].data = (const unsigned char *)"noarch"; hdrs[1].data_len = 7U;
        hdrs[2].tag = 1001U; hdrs[2].type = 6U; hdrs[2].count = 1U; hdrs[2].data = (const unsigned char *)"1.0"; hdrs[2].data_len = 4U;
        hdrs[3].tag = 1125U; hdrs[3].type = 6U; hdrs[3].count = 1U; hdrs[3].data = (const unsigned char *)"raw"; hdrs[3].data_len = 4U;

        if (build_synthetic_rpm(tmp_path, sigs, 1U, hdrs, 4U, raw_cpio_payload, payload_len) != 0) {
            printf("[RPM-V6]  Strict ascending header tag check         : FAIL (build)\n");
            failed++;
        } else {
            rc = utility_tri_pkg_rpm_inspect_ex(tmp_path, &info, 0);
            if (rc == UTILITY_ERR_PROTOCOL) {
                printf("[RPM-V6]  Strict ascending header tag check         : PASS\n");
            } else {
                printf("[RPM-V6]  Strict ascending header tag check         : FAIL (rc=%d expected=%d)\n",
                       (int)rc, (int)UTILITY_ERR_PROTOCOL);
                failed++;
            }
        }
    }

    (void)unlink(tmp_path);
    return (failed == 0) ? 0 : 1;
}
