/******************************************************************************
- Filename:    ztestsuite/test_cdef_extbuild.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Phase 2 Verification Suite for Layer 0 Runtime `ffi.cdef`
               Layout & Bounds-Checked Packing Engine (`utility_cdef_ffi`)
               and `perlz` Tier 3 XS `FFI::C89` Bridge (`perlz_cdef_ffi`).
               Covers: [CDEF-01..06].
               Pure ANSI C89, zero libffi, zero libdl, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#include "utility_cdef_ffi.h"
#include "perlz_api_abi.h"
#include "perlz_internal.h"
#include "perlz_xs_interface.h"
#include "perlz_cdef_ffi.h"

static int g_pass = 0;
static int g_fail = 0;

static void check_cond(int cond, const char *gate, const char *msg) {
    if (cond) {
        g_pass++;
        printf("[PASS] %s: %s\n", gate, msg);
    } else {
        g_fail++;
        printf("[FAIL] %s: %s\n", gate, msg);
    }
}

/* Host C89 reference structs for exact LP64 sizeof/offsetof parity */
struct ref_inner {
    unsigned short tag;
    unsigned int   seq;
};

struct ref_packet {
    unsigned char    magic[8];
    struct ref_inner hdr;
    unsigned int     ver : 4;
    unsigned int     pri : 4;
    unsigned int     flags : 8;
    double           weight;
    long             ts;
};

union ref_val {
    unsigned int u32;
    float        f32;
    unsigned char raw[4];
};

static void test_cdef_01_04_and_06(void) {
    static const char cdef_p1[] =
        "enum PktCode { PKT_OK = 0, PKT_ERR = 42, PKT_MAX = 99 };\n"
        "struct ref_inner {\n"
        "    unsigned short tag;\n"
        "    unsigned int seq;\n"
        "};\n"
        "typedef struct ref_packet {\n"
        "    unsigned char magic[8];\n"
        "    struct ref_inner hdr;\n"
        "    unsigned int ver : 4;\n"
        "    unsigned int pri : 4;\n"
        "    unsigned int flags : 8;\n"
        "    double weight;\n"
        "    long ts;\n"
        "} packet_t;\n";
    static const char cdef_p2[] =
        "union ref_val {\n"
        "    unsigned int u32;\n"
        "    float f32;\n"
        "    unsigned char raw[4];\n"
        "};\n"
        "int sample_add(int a, int b);\n"
        "double sample_fma(double a, double b, double c);\n"
        "int sample_printf(const char *fmt, ...);\n"
        "struct ref_inner sample_byval(struct ref_inner x);\n";

    char cdef_src[1024];
    utility_cdef_registry_t reg;
    char err_buf[256];
    const utility_cdef_struct_t *st_pkt;
    const utility_cdef_struct_t *st_uni;
    const utility_cdef_field_t *f_magic;
    const utility_cdef_field_t *f_tag;
    const utility_cdef_field_t *f_seq;
    const utility_cdef_field_t *f_ver;
    const utility_cdef_field_t *f_pri;
    const utility_cdef_field_t *f_flags;
    const utility_cdef_field_t *f_weight;
    const utility_cdef_field_t *f_ts;
    utility_i64_t ev = 0;
    unsigned char buf[128];
    utility_cdef_val_t v, outv;
    unsigned char raw_in[8];
    unsigned char raw_out[8];
    size_t written = 0U;

    strcpy(cdef_src, cdef_p1);
    strcat(cdef_src, cdef_p2);

    memset(&reg, 0, sizeof(reg));
    check_cond(utility_cdef_init(&reg) == UTILITY_SUCCESS, "[CDEF-01]", "cdef_init");
    check_cond(utility_cdef_compile(&reg, cdef_src, strlen(cdef_src), err_buf, sizeof(err_buf)) == UTILITY_SUCCESS,
               "[CDEF-01]", "cdef_compile structs + union + bitfields + enum + prototypes");

    st_pkt = utility_cdef_find_struct(&reg, "packet_t");
    st_uni = utility_cdef_find_struct(&reg, "ref_val");
    check_cond(st_pkt != NULL && (size_t)st_pkt->size == sizeof(struct ref_packet),
               "[CDEF-01]", "LP64 sizeof(packet_t) matches host C89 sizeof(struct ref_packet)");
    check_cond(st_uni != NULL && st_uni->kind == UTILITY_CDEF_RECORD_UNION && (size_t)st_uni->size == sizeof(union ref_val),
               "[CDEF-01]", "LP64 sizeof(union ref_val) matches host C89");

    f_magic  = utility_cdef_find_field(&reg, st_pkt, "magic");
    f_tag    = utility_cdef_find_field(&reg, st_pkt, "hdr.tag");
    f_seq    = utility_cdef_find_field(&reg, st_pkt, "hdr.seq");
    f_ver    = utility_cdef_find_field(&reg, st_pkt, "ver");
    f_pri    = utility_cdef_find_field(&reg, st_pkt, "pri");
    f_flags  = utility_cdef_find_field(&reg, st_pkt, "flags");
    f_weight = utility_cdef_find_field(&reg, st_pkt, "weight");
    f_ts     = utility_cdef_find_field(&reg, st_pkt, "ts");

    check_cond(f_magic && (size_t)f_magic->offset == offsetof(struct ref_packet, magic) &&
               f_tag && (size_t)f_tag->offset == offsetof(struct ref_packet, hdr) + offsetof(struct ref_inner, tag) &&
               f_seq && (size_t)f_seq->offset == offsetof(struct ref_packet, hdr) + offsetof(struct ref_inner, seq) &&
               f_weight && (size_t)f_weight->offset == offsetof(struct ref_packet, weight) &&
               f_ts && (size_t)f_ts->offset == offsetof(struct ref_packet, ts),
               "[CDEF-01]", "nested + top-level offsetof exact LP64 parity");

    check_cond(utility_cdef_find_enum(&reg, "PKT_ERR", &ev) && ev == 42 &&
               utility_cdef_find_enum(&reg, "PKT_MAX", &ev) && ev == 99,
               "[CDEF-01]", "enum constants harvested accurately");

    /* [CDEF-02] Pack & unpack fields including bitfields and embedded-NUL bytes */
    memset(buf, 0, sizeof(buf));
    raw_in[0] = 'O'; raw_in[1] = 'M'; raw_in[2] = '\0'; raw_in[3] = 'N';
    raw_in[4] = 'I'; raw_in[5] = '\0'; raw_in[6] = 'X'; raw_in[7] = 'Y';
    check_cond(utility_cdef_write_bytes(f_magic, buf, (size_t)st_pkt->size, raw_in, 8U) == UTILITY_SUCCESS,
               "[CDEF-02]", "write embedded-NUL char[8] field");
    check_cond(utility_cdef_read_bytes(f_magic, buf, (size_t)st_pkt->size, raw_out, 8U, &written) == UTILITY_SUCCESS &&
               written == 8U && memcmp(raw_in, raw_out, 8U) == 0,
               "[CDEF-02]", "read embedded-NUL char[8] byte-exact");

    memset(&v, 0, sizeof(v)); v.kind = UTILITY_GLUE_VAL_U16; v.u.u64 = 0x1234U;
    (void)utility_cdef_write_field(f_tag, buf, (size_t)st_pkt->size, &v);
    memset(&v, 0, sizeof(v)); v.kind = UTILITY_GLUE_VAL_U32; v.u.u64 = 0xCAFEBABEU;
    (void)utility_cdef_write_field(f_seq, buf, (size_t)st_pkt->size, &v);
    memset(&v, 0, sizeof(v)); v.kind = UTILITY_GLUE_VAL_U32; v.u.u64 = 9U;
    (void)utility_cdef_write_field(f_ver, buf, (size_t)st_pkt->size, &v);
    memset(&v, 0, sizeof(v)); v.kind = UTILITY_GLUE_VAL_U32; v.u.u64 = 5U;
    (void)utility_cdef_write_field(f_pri, buf, (size_t)st_pkt->size, &v);
    memset(&v, 0, sizeof(v)); v.kind = UTILITY_GLUE_VAL_U32; v.u.u64 = 0xA5U;
    (void)utility_cdef_write_field(f_flags, buf, (size_t)st_pkt->size, &v);
    memset(&v, 0, sizeof(v)); v.kind = UTILITY_GLUE_VAL_F64; v.u.f64 = 3.25;
    (void)utility_cdef_write_field(f_weight, buf, (size_t)st_pkt->size, &v);
    memset(&v, 0, sizeof(v)); v.kind = UTILITY_GLUE_VAL_I64; v.u.i64 = -987654321L;
    (void)utility_cdef_write_field(f_ts, buf, (size_t)st_pkt->size, &v);

    /* Cross-verify by memcpy into real host struct ref_packet! */
    {
        struct ref_packet host_pkt;
        memcpy(&host_pkt, buf, sizeof(host_pkt));
        check_cond(host_pkt.hdr.tag == 0x1234U && host_pkt.hdr.seq == 0xCAFEBABEU &&
                   host_pkt.ver == 9U && host_pkt.pri == 5U && host_pkt.flags == 0xA5U &&
                   host_pkt.weight == 3.25 && host_pkt.ts == -987654321L,
                   "[CDEF-02]", "packed buffer matches real C89 struct ref_packet layout bit-for-bit!");
    }

    /* Read back via utility_cdef_read_field */
    check_cond(utility_cdef_read_field(f_ver, buf, (size_t)st_pkt->size, &outv) == UTILITY_SUCCESS && outv.u.u64 == 9U &&
               utility_cdef_read_field(f_pri, buf, (size_t)st_pkt->size, &outv) == UTILITY_SUCCESS && outv.u.u64 == 5U &&
               utility_cdef_read_field(f_flags, buf, (size_t)st_pkt->size, &outv) == UTILITY_SUCCESS && outv.u.u64 == 0xA5U &&
               utility_cdef_read_field(f_ts, buf, (size_t)st_pkt->size, &outv) == UTILITY_SUCCESS && outv.u.i64 == -987654321L,
               "[CDEF-02]", "read_field bitfields & i64 round-trip exact");

    /* [CDEF-03] OOB truncated buffer rejection */
    check_cond(utility_cdef_read_field(f_ts, buf, 4U, &outv) == UTILITY_ERROR_BUFFER_OVERFLOW &&
               utility_cdef_write_field(f_weight, buf, 8U, &v) == UTILITY_ERROR_BUFFER_OVERFLOW &&
               utility_cdef_write_bytes(f_magic, buf, 4U, raw_in, 8U) == UTILITY_ERROR_BUFFER_OVERFLOW,
               "[CDEF-03]", "OOB reads/writes strictly rejected with UTILITY_ERROR_BUFFER_OVERFLOW");

    /* [CDEF-06] Prototype harvesting */
    {
        const utility_cdef_func_t *f1 = utility_cdef_find_func(&reg, "sample_add");
        const utility_cdef_func_t *f2 = utility_cdef_find_func(&reg, "sample_fma");
        const utility_cdef_func_t *f3 = utility_cdef_find_func(&reg, "sample_printf");
        const utility_cdef_func_t *f4 = utility_cdef_find_func(&reg, "sample_byval");
        check_cond(f1 != NULL && f1->param_count == 2U && f1->ret_kind == UTILITY_GLUE_VAL_I32 && !f1->is_variadic &&
                   f2 != NULL && f2->param_count == 3U && f2->ret_kind == UTILITY_GLUE_VAL_F64 &&
                   f3 != NULL && f3->is_variadic == 1 &&
                   f4 != NULL && f4->has_struct_by_value == 1,
                   "[CDEF-06]", "C89 function prototypes harvested (scalar, f64, variadic, struct-by-value)");
    }

    /* [CDEF-04] Malformed C89 rejected cleanly */
    {
        utility_cdef_registry_t bad;
        static const char bad_src[] = "struct Broken { int ;;; $$$ };";
        memset(&bad, 0, sizeof(bad));
        (void)utility_cdef_init(&bad);
        err_buf[0] = '\0';
        check_cond(utility_cdef_compile(&bad, bad_src, strlen(bad_src), err_buf, sizeof(err_buf)) != UTILITY_SUCCESS &&
                   err_buf[0] != '\0',
                   "[CDEF-04]", "malformed C89 cdef rejected cleanly with diagnostic");
        utility_cdef_destroy(&bad);
    }

    utility_cdef_destroy(&reg);
}

/* [CDEF-05] Live perlz VM executing FFI::C89.pm over perlz_cdef_ffi XS */
static void test_cdef_05_perlz_ffi_c89(void) {
    static const char pl_p1[] =
        "use FFI::C89 qw(cdef_compile cdef_destroy cdef_sizeof cdef_offsetof cdef_enum_val "
        "cdef_new_buf cdef_pack_int cdef_pack_f64 cdef_pack_bytes cdef_unpack_i64 cdef_unpack_f64 cdef_unpack_bytes);\n"
        "my $r = cdef_compile('enum K { K_MAGIC = 77 }; struct H { char tag[4]; unsigned short fl; int val; double sc; };');\n"
        "my $sz = cdef_sizeof($r, 'H');\n"
        "my $off = cdef_offsetof($r, 'H', 'sc');\n"
        "my $ev = cdef_enum_val($r, 'K_MAGIC');\n";
    static const char pl_p2[] =
        "my $b = cdef_new_buf($r, 'H');\n"
        "$b = cdef_pack_bytes($r, $b, 'H', 'tag', \"A\\0B\\0\");\n"
        "$b = cdef_pack_int($r, $b, 'H', 'fl', 515);\n"
        "$b = cdef_pack_int($r, $b, 'H', 'val', -42);\n"
        "$b = cdef_pack_f64($r, $b, 'H', 'sc', 6.5);\n"
        "my $t = cdef_unpack_bytes($r, $b, 'H', 'tag');\n"
        "my $fl = cdef_unpack_i64($r, $b, 'H', 'fl');\n"
        "my $vl = cdef_unpack_i64($r, $b, 'H', 'val');\n"
        "my $sc = cdef_unpack_f64($r, $b, 'H', 'sc');\n"
        "cdef_destroy($r);\n"
        "say $sz, ':', $off, ':', $ev, ':', length($t), ':', $fl, ':', $vl, ':', $sc;\n";

    char pl_src[1536];
    perlz_cfg_t cfg;
    perlz_prog_t *prog = NULL;
    perlz_result_t res;
    const char *inc_dirs[1];
    char *out_buf = NULL;
    size_t out_len = 0U;

    strcpy(pl_src, pl_p1);
    strcat(pl_src, pl_p2);

    inc_dirs[0] = "lib/perlz";
    perlz_cfg_init(&cfg);
    cfg.flags |= PERLZ_CFG_FLAG_ALLOW_IO;
    cfg.inc_dirs = inc_dirs;
    cfg.inc_dir_count = 1U;

    memset(&res, 0, sizeof(res));
    check_cond(perlz_compile(&cfg, pl_src, strlen(pl_src), &prog, &res) == PERLZ_OK,
               "[CDEF-05]", "perlz compiled script using FFI::C89.pm");
    if (!prog) return;

    check_cond(perlz_prog_register_xs_module(prog, &perlz_xs_mod_FFIC89_desc_v1) == PERLZ_OK,
               "[CDEF-05]", "registered perlz_xs_mod_FFIC89_desc_v1");

    check_cond(perlz_run_to_buffer(prog, &cfg, &out_buf, &out_len, stderr, &res) == PERLZ_OK,
               "[CDEF-05]", "perlz VM executed FFI::C89 pack/unpack cleanly");

    /* Expected: sizeof(struct H)=24 (tag[4]@0, fl@4, val@8, pad 4, sc@16), off=16, ev=77, len=4, fl=515, vl=-42, sc=6.5 */
    check_cond(out_buf != NULL && strcmp(out_buf, "24:16:77:4:515:-42:6.5\n") == 0,
               "[CDEF-05]", "perlz FFI::C89 exact output 24:16:77:4:515:-42:6.5");
    perlz_free(out_buf);
    perlz_prog_destroy(prog);
}

int main(void) {
    printf("=== Phase 2 Verification Suite: Runtime ffi.cdef + FFI::C89 ===\n");
    test_cdef_01_04_and_06();
    test_cdef_05_perlz_ffi_c89();
    printf("=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
