/******************************************************************************
- Filename:    test_phase1_gen2.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Phase [1] Adversarial & Unit Test Suite:
               - utility_portable.h (pure C89 fixed-width types, align, macros)
               - utility_slice.h/.c (utility_diag_t, UBSan-safe slice ops)
               - utility_arena.h/.c (fixed/heap arenas, marks, bomb caps, intern)
               Plain-text output only (zero JSON, zero ANSI escapes).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_security.h"
#include "utility_slice.h"
#include "utility_arena.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        g_checks += 1;                                                        \
        if (!(cond)) {                                                        \
            g_failures += 1;                                                  \
            fprintf(stderr, "[FAIL] %s (line %d)\n", (msg), __LINE__);        \
        }                                                                     \
    } while (0)

static void test_portable_c89(void)
{
    utility_u64_t v64;
    utility_u32_t hi;
    utility_u32_t lo;

    CHECK(CHAR_BIT == 8, "CHAR_BIT must be 8");
    CHECK(sizeof(utility_u8_t) == 1U, "sizeof(utility_u8_t) == 1");
    CHECK(sizeof(utility_i8_t) == 1U, "sizeof(utility_i8_t) == 1");
    CHECK(sizeof(utility_u16_t) == 2U, "sizeof(utility_u16_t) == 2");
    CHECK(sizeof(utility_i16_t) == 2U, "sizeof(utility_i16_t) == 2");
    CHECK(sizeof(utility_u32_t) == 4U, "sizeof(utility_u32_t) == 4");
    CHECK(sizeof(utility_i32_t) == 4U, "sizeof(utility_i32_t) == 4");
    CHECK(sizeof(utility_u64_t) == 8U, "sizeof(utility_u64_t) == 8");
    CHECK(sizeof(utility_i64_t) == 8U, "sizeof(utility_i64_t) == 8");
    CHECK(sizeof(size_t) >= sizeof(void *), "size_t holds void*");
    CHECK(UTILITY_DEFAULT_ALIGN >= sizeof(void *), "default align >= ptr size");
    CHECK((UTILITY_DEFAULT_ALIGN & (UTILITY_DEFAULT_ALIGN - 1U)) == 0U,
          "default align is power of two");

    v64 = UTILITY_U64_C(0xcbf29ce4UL, 0x84222325UL);
    hi = (utility_u32_t)(v64 >> 32);
    lo = (utility_u32_t)(v64 & (utility_u64_t)0xFFFFFFFFUL);
    CHECK(hi == 0xcbf29ce4UL, "UTILITY_U64_C upper 32 bits exact");
    CHECK(lo == 0x84222325UL, "UTILITY_U64_C lower 32 bits exact");
}

static void test_diagnostics(void)
{
    utility_diag_t diag;
    static const char k_msg[] = "unexpected token";

    utility_diag_clear(NULL);
    utility_diag_set(NULL, UTILITY_ERROR_INVALID_INPUT, 1U, 1U, 0U, k_msg);

    utility_diag_set(&diag, UTILITY_ERROR_INVALID_INPUT, 12U, 34U, 567U, k_msg);
    CHECK(diag.code == UTILITY_ERROR_INVALID_INPUT, "diag.code set");
    CHECK(diag.line == 12U, "diag.line set");
    CHECK(diag.col == 34U, "diag.col set");
    CHECK(diag.offset == 567U, "diag.offset set");
    CHECK(diag.msg == k_msg, "diag.msg preserves static literal pointer");

    utility_diag_clear(&diag);
    CHECK(diag.code == UTILITY_SUCCESS, "diag_clear resets code");
    CHECK(diag.line == 0U && diag.col == 0U && diag.offset == 0U,
          "diag_clear resets coordinates");
    CHECK(diag.msg == NULL, "diag_clear resets msg");
}

static void test_slices_and_ubsan_traps(void)
{
    utility_slice_t empty_null;
    utility_slice_t empty_ptr;
    utility_slice_t invalid_slice;
    utility_slice_t s;
    utility_slice_t sub;
    utility_slice_t left;
    utility_slice_t right;
    utility_slice_t cur;
    size_t idx;
    char cbuf[8];
    char raw_ws[10];
    char nul_data[7];
    char nul_needle[3];
    utility_error_t rc;

    empty_null = utility_slice_empty();
    empty_ptr  = utility_slice_from_cstr("");
    invalid_slice.data = NULL;
    invalid_slice.len  = 5U;

    CHECK(utility_slice_is_valid(empty_null) == 1, "{NULL, 0} is valid");
    CHECK(utility_slice_is_valid(empty_ptr) == 1, "{\"\", 0} is valid");
    CHECK(utility_slice_is_valid(invalid_slice) == 0, "{NULL, 5} is invalid");

    rc = utility_slice_from_parts(NULL, 5U, &s);
    CHECK(rc == UTILITY_ERROR_INVALID_INPUT, "from_parts rejects {NULL, >0}");
    rc = utility_slice_from_parts(NULL, 0U, &s);
    CHECK(rc == UTILITY_SUCCESS && s.data == NULL && s.len == 0U,
          "from_parts accepts {NULL, 0}");
    rc = utility_slice_from_parts("abc", 3U, NULL);
    CHECK(rc == UTILITY_ERROR_NULL_POINTER, "from_parts rejects NULL out");

    /* UBSan zero-length / NULL guards */
    CHECK(utility_slice_eq(empty_null, empty_ptr) == 1, "{NULL,0} == {\"\",0}");
    CHECK(utility_slice_eq(empty_null, invalid_slice) == 0, "invalid eq -> 0");
    CHECK(utility_slice_eq_cstr(empty_null, "") == 1, "{NULL,0} eq_cstr \"\"");
    CHECK(utility_slice_eq_cstr(empty_null, NULL) == 0, "eq_cstr NULL -> 0");
    CHECK(utility_slice_cmp(empty_null, empty_ptr) == 0, "cmp empty == 0");
    CHECK(utility_slice_starts_with(empty_null, empty_ptr) == 1, "starts_with empty");
    CHECK(utility_slice_ends_with(empty_null, empty_ptr) == 1, "ends_with empty");
    CHECK(utility_slice_find_byte(empty_null, (unsigned char)'a', &idx) == 0,
          "find_byte on {NULL,0} returns 0 without memchr UB");

    /* NULL + 0 guard in sub() */
    rc = utility_slice_sub(empty_null, 0U, 0U, &sub);
    CHECK(rc == UTILITY_SUCCESS && sub.data == NULL && sub.len == 0U,
          "sub({NULL,0}, 0, 0) avoids NULL+0 UB");

    /* Overflow-safe bounds in sub() */
    s = utility_slice_from_cstr("abcdef");
    rc = utility_slice_sub(s, SIZE_MAX, 1U, &sub);
    CHECK(rc == UTILITY_ERROR_INVALID_SIZE, "sub rejects start=SIZE_MAX");
    rc = utility_slice_sub(s, 2U, SIZE_MAX, &sub);
    CHECK(rc == UTILITY_ERROR_INVALID_SIZE, "sub rejects len=SIZE_MAX");
    rc = utility_slice_sub(s, 2U, 3U, &sub);
    CHECK(rc == UTILITY_SUCCESS && utility_slice_eq_cstr(sub, "cde"),
          "sub extracts middle slice");

    /* find_slice bounds & embedded NUL safety */
    CHECK(utility_slice_find_slice(utility_slice_from_cstr("ab"),
                                   utility_slice_from_cstr("abcd"), &idx) == 0,
          "find_slice handles needle.len > haystack.len without underflow");
    idx = 99U;
    CHECK(utility_slice_find_slice(empty_null, empty_ptr, &idx) == 1 && idx == 0U,
          "find_slice empty needle returns 0");

    nul_data[0] = 'x';
    nul_data[1] = '\0';
    nul_data[2] = 'y';
    nul_data[3] = '\0';
    nul_data[4] = 'z';
    nul_data[5] = '!';
    nul_data[6] = '\0';
    nul_needle[0] = '\0';
    nul_needle[1] = 'z';
    nul_needle[2] = '!';
    CHECK(utility_slice_from_parts(nul_data, 6U, &s) == UTILITY_SUCCESS, "nul slice");
    CHECK(utility_slice_from_parts(nul_needle, 3U, &sub) == UTILITY_SUCCESS, "nul needle");
    CHECK(utility_slice_find_slice(s, sub, &idx) == 1 && idx == 3U,
          "find_slice matches embedded NUL bytes");

    /* Locale-independent ASCII trim + high-bit 0x80..0xFF safety */
    raw_ws[0] = ' ';
    raw_ws[1] = '\t';
    raw_ws[2] = '\v';
    raw_ws[3] = '\f';
    raw_ws[4] = (char)(unsigned char)0x80U;
    raw_ws[5] = (char)(unsigned char)0xA0U;
    raw_ws[6] = (char)(unsigned char)0xFFU;
    raw_ws[7] = '\r';
    raw_ws[8] = '\n';
    raw_ws[9] = ' ';
    CHECK(utility_slice_from_parts(raw_ws, 10U, &s) == UTILITY_SUCCESS, "ws slice");
    sub = utility_slice_trim(s);
    CHECK(sub.len == 3U &&
          (unsigned char)sub.data[0] == 0x80U &&
          (unsigned char)sub.data[1] == 0xA0U &&
          (unsigned char)sub.data[2] == 0xFFU,
          "trim strips only ASCII whitespace and preserves 0x80..0xFF");

    sub = utility_slice_trim(utility_slice_from_cstr(" \t\r\n\v\f "));
    CHECK(sub.len == 0U && sub.data == NULL, "trim all-ws returns empty");

    /* Alias-safe split_once (left_out / right_out aliasing input variable) */
    cur = utility_slice_from_cstr("alpha:beta:gamma");
    CHECK(utility_slice_split_once(cur, (unsigned char)':', &left, &cur) == 1,
          "aliased split_once step 1");
    CHECK(utility_slice_eq_cstr(left, "alpha"), "split_once token 1");
    CHECK(utility_slice_split_once(cur, (unsigned char)':', &left, &cur) == 1,
          "aliased split_once step 2");
    CHECK(utility_slice_eq_cstr(left, "beta"), "split_once token 2");
    CHECK(utility_slice_split_once(cur, (unsigned char)':', &cur, &right) == 0,
          "aliased split_once final (no delim)");
    CHECK(utility_slice_eq_cstr(cur, "gamma") && right.len == 0U,
          "split_once final token");

    /* copy_to_cstr bounds & fail-closed NUL termination */
    rc = utility_slice_copy_to_cstr(utility_slice_from_cstr("1234567"), cbuf, sizeof(cbuf));
    CHECK(rc == UTILITY_SUCCESS && strcmp(cbuf, "1234567") == 0, "copy_to_cstr exact fit");
    rc = utility_slice_copy_to_cstr(utility_slice_from_cstr("12345678"), cbuf, sizeof(cbuf));
    CHECK(rc == UTILITY_ERROR_BUFFER_OVERFLOW && cbuf[0] == '\0',
          "copy_to_cstr overflow fails closed");
    rc = utility_slice_copy_to_cstr(empty_null, cbuf, sizeof(cbuf));
    CHECK(rc == UTILITY_SUCCESS && cbuf[0] == '\0', "copy_to_cstr {NULL,0} -> empty cstr");
}

static void test_arena_fixed_and_heap(void)
{
    char unaligned_storage[256];
    utility_arena_t fixed_arena;
    utility_arena_t tiny_fixed;
    utility_arena_t heap_arena;
    utility_arena_t other_arena;
    utility_arena_t cap_arena;
    utility_arena_mark_t m0;
    utility_arena_mark_t m1;
    utility_arena_mark_t m2;
    utility_arena_mark_t m3;
    utility_arena_mark_t foreign_mark;
    utility_arena_mark_t inner_same;
    utility_slice_t src_nul;
    utility_slice_t dup_out;
    char nul_src_buf[5];
    void *p1;
    void *p2;
    void *p3;
    void *p_zero;
    size_t used_before;
    size_t used_m1;
    size_t cap_m2;
    size_t tot_m2;
    int i;
    int hit_cap;
    utility_error_t rc;

    /* 1. Unaligned fixed buffer must align start cursor up without UBSan fault */
    rc = utility_arena_init_fixed(&fixed_arena, &unaligned_storage[1], sizeof(unaligned_storage) - 1U);
    CHECK(rc == UTILITY_SUCCESS, "init_fixed on unaligned &buf[1]");
    rc = utility_arena_alloc(&fixed_arena, 16U, &p1);
    CHECK(rc == UTILITY_SUCCESS && p1 != NULL, "first alloc from unaligned fixed buffer");
    CHECK(((size_t)p1 % UTILITY_DEFAULT_ALIGN) == 0U, "first alloc is aligned to DEFAULT_ALIGN");
    memset(p1, 0xA5, 16U);

    /* Tiny unaligned buffer where cap < pad must NOT underflow */
    rc = utility_arena_init_fixed(&tiny_fixed, &unaligned_storage[1], 1U);
    CHECK(rc == UTILITY_SUCCESS, "init_fixed with cap < pad succeeds safely");
    rc = utility_arena_alloc(&tiny_fixed, 0U, &p_zero);
    CHECK(rc == UTILITY_SUCCESS && p_zero != NULL &&
          ((size_t)p_zero % UTILITY_DEFAULT_ALIGN) == 0U,
          "size==0 on 0-usable fixed arena returns valid aligned non-NULL");
    rc = utility_arena_alloc(&tiny_fixed, 1U, &p2);
    CHECK(rc == UTILITY_ERROR_BUFFER_OVERFLOW && p2 == NULL,
          "size==1 on 0-usable fixed arena returns BUFFER_OVERFLOW");

    /* 2. Invalid alignment & overflow traps must not mutate used_bytes */
    used_before = utility_arena_used_bytes(&fixed_arena);
    CHECK(utility_arena_alloc_align(&fixed_arena, 8U, 0U, &p2) == UTILITY_ERROR_INVALID_INPUT,
          "align==0 rejected");
    CHECK(utility_arena_alloc_align(&fixed_arena, 8U, 3U, &p2) == UTILITY_ERROR_INVALID_INPUT,
          "non-power-of-two align==3 rejected");
    CHECK(utility_arena_alloc_align(&fixed_arena, SIZE_MAX, 16U, &p2) == UTILITY_ERR_SEC_OVERFLOW,
          "pad+SIZE_MAX rejected as SEC_OVERFLOW");
    CHECK(utility_arena_calloc(&fixed_arena, (SIZE_MAX / 2U) + 2U, 2U, &p2) == UTILITY_ERR_SEC_OVERFLOW,
          "calloc mul overflow rejected");
    CHECK(utility_arena_used_bytes(&fixed_arena) == used_before,
          "failed allocs do not mutate used_bytes");

    /* 3. dup_slice preserves src.len and writes trailing NUL (including embedded NUL & empty) */
    nul_src_buf[0] = 'a';
    nul_src_buf[1] = 'b';
    nul_src_buf[2] = '\0';
    nul_src_buf[3] = 'c';
    nul_src_buf[4] = 'd';
    CHECK(utility_slice_from_parts(nul_src_buf, 5U, &src_nul) == UTILITY_SUCCESS, "nul src");
    rc = utility_arena_dup_slice(&fixed_arena, src_nul, &dup_out);
    CHECK(rc == UTILITY_SUCCESS && dup_out.len == 5U && dup_out.data != NULL &&
          dup_out.data[5] == '\0' && memcmp(dup_out.data, nul_src_buf, 5U) == 0,
          "dup_slice preserves embedded NUL and appends trailing NUL");

    rc = utility_arena_dup_slice(&fixed_arena, utility_slice_empty(), &dup_out);
    CHECK(rc == UTILITY_SUCCESS && dup_out.len == 0U && dup_out.data != NULL &&
          dup_out.data[0] == '\0',
          "dup_slice on {NULL,0} yields valid NUL-terminated 0-len slice");

    utility_arena_destroy(&fixed_arena);
    utility_arena_destroy(&tiny_fixed);

    /* 4. Heap arena: high alignment, multi-block mark/reset_to, stale & foreign marks */
    CHECK(utility_arena_init_heap(&heap_arena, 128U, 65536U) == UTILITY_SUCCESS, "init_heap");
    CHECK(utility_arena_init_heap(&other_arena, 128U, 65536U) == UTILITY_SUCCESS, "init other");
    foreign_mark = utility_arena_mark(&other_arena);

    /* size == 0 on lazy empty heap arena */
    rc = utility_arena_alloc_align(&heap_arena, 0U, UTILITY_DEFAULT_ALIGN, &p_zero);
    CHECK(rc == UTILITY_SUCCESS && p_zero != NULL &&
          ((size_t)p_zero % UTILITY_DEFAULT_ALIGN) == 0U,
          "size==0 on empty heap arena returns valid aligned non-NULL");

    m0 = utility_arena_mark(&heap_arena);
    CHECK(utility_arena_alloc_align(&heap_arena, 64U, 64U, &p1) == UTILITY_SUCCESS &&
          ((size_t)p1 % 64U) == 0U, "64-byte aligned alloc in block 1");
    m1 = utility_arena_mark(&heap_arena);
    used_m1 = utility_arena_used_bytes(&heap_arena);

    /* Force block 2 and block 3 */
    CHECK(utility_arena_alloc_align(&heap_arena, 200U, 16U, &p2) == UTILITY_SUCCESS, "block 2");
    m2 = utility_arena_mark(&heap_arena);
    cap_m2 = utility_arena_capacity_bytes(&heap_arena);
    tot_m2 = utility_arena_total_allocated_bytes(&heap_arena);

    CHECK(utility_arena_alloc_align(&heap_arena, 600U, 32U, &p3) == UTILITY_SUCCESS &&
          ((size_t)p3 % 32U) == 0U, "block 3 with 32-byte align");
    m3 = utility_arena_mark(&heap_arena);
    CHECK(utility_arena_capacity_bytes(&heap_arena) > cap_m2, "block 3 increased capacity");

    /* Foreign mark must fail without mutating state */
    CHECK(utility_arena_reset_to(&heap_arena, foreign_mark) == UTILITY_ERROR_INVALID_INPUT,
          "foreign mark rejected");

    /* Rewind to m2 frees block 3 and restores exact accounting */
    CHECK(utility_arena_reset_to(&heap_arena, m2) == UTILITY_SUCCESS, "reset_to m2");
    CHECK(utility_arena_capacity_bytes(&heap_arena) == cap_m2 &&
          utility_arena_total_allocated_bytes(&heap_arena) == tot_m2,
          "reset_to m2 exact capacity & total_allocated");

    /* Stale mark m3 (from freed block 3) must be rejected */
    CHECK(utility_arena_reset_to(&heap_arena, m3) == UTILITY_ERROR_INVALID_INPUT,
          "stale freed-block mark m3 rejected");

    /* Rewind to m1 frees block 2 */
    CHECK(utility_arena_reset_to(&heap_arena, m1) == UTILITY_SUCCESS, "reset_to m1");
    CHECK(utility_arena_used_bytes(&heap_arena) == used_m1, "reset_to m1 exact used_bytes");
    CHECK(utility_arena_reset_to(&heap_arena, m2) == UTILITY_ERROR_INVALID_INPUT,
          "stale mark m2 rejected after rewind to m1");

    /* Same-block stale inner mark check */
    CHECK(utility_arena_alloc(&heap_arena, 16U, &p2) == UTILITY_SUCCESS, "same-block alloc");
    inner_same = utility_arena_mark(&heap_arena);
    CHECK(utility_arena_reset_to(&heap_arena, m1) == UTILITY_SUCCESS, "rewind past inner_same");
    CHECK(utility_arena_reset_to(&heap_arena, inner_same) == UTILITY_ERROR_INVALID_INPUT,
          "stale same-block inner mark rejected");

    /* Rewind to m0 frees all blocks */
    CHECK(utility_arena_reset_to(&heap_arena, m0) == UTILITY_SUCCESS, "reset_to m0");
    CHECK(utility_arena_used_bytes(&heap_arena) == 0U &&
          utility_arena_capacity_bytes(&heap_arena) == 0U &&
          utility_arena_total_allocated_bytes(&heap_arena) == 0U,
          "reset_to m0 leaves zero allocated bytes");

    /* utility_arena_reset bumps generation and invalidates m0 */
    utility_arena_reset(&heap_arena);
    CHECK(utility_arena_reset_to(&heap_arena, m0) == UTILITY_ERROR_INVALID_INPUT,
          "utility_arena_reset invalidates pre-reset marks");

    utility_arena_destroy(&heap_arena);
    utility_arena_destroy(&other_arena);

    /* 5. Bomb cap enforces block-header overhead so tiny allocs cannot bypass cap */
    CHECK(utility_arena_init_heap(&cap_arena, 32U, 512U) == UTILITY_SUCCESS, "init bomb-cap arena");
    hit_cap = 0;
    for (i = 0; i < 64; ++i) {
        rc = utility_arena_alloc(&cap_arena, 24U, &p1);
        CHECK(utility_arena_total_allocated_bytes(&cap_arena) <= 512U,
              "total_allocated_bytes (including headers) never exceeds max_bytes_cap");
        if (rc == UTILITY_ERR_SEC_BOMB_CAP) {
            hit_cap = 1;
            break;
        }
        CHECK(rc == UTILITY_SUCCESS, "alloc before cap succeeds");
    }
    CHECK(hit_cap == 1, "bomb cap triggered deterministically with header accounting");
    utility_arena_destroy(&cap_arena);
}

static void test_interner_monotonic_and_stress(void)
{
    utility_intern_t intern;
    utility_intern_t cap_intern;
    utility_arena_t scratch;
    utility_sym_id_t id_empty_null;
    utility_sym_id_t id_empty_ptr;
    utility_sym_id_t id_a;
    utility_sym_id_t id_b;
    utility_sym_id_t id_c;
    utility_sym_id_t id_lookup;
    utility_slice_t sl_empty_null;
    utility_slice_t sl_empty_ptr;
    utility_slice_t sl_out;
    utility_slice_t saved_slices[128];
    utility_sym_id_t saved_ids[128];
    char key_buf[64];
    char nul_k1[5];
    char nul_k2[5];
    utility_slice_t s1;
    utility_slice_t s2;
    utility_slice_t scratch_copy;
    size_t i;
    size_t before_count;
    int hit_cap;
    utility_error_t rc;

    CHECK(utility_intern_init(&intern, 0U, 0U) == UTILITY_SUCCESS, "intern_init default");

    /* 1. Canonical empty-slice deduplication ({NULL, 0} == {"", 0} -> same non-zero ID) */
    rc = utility_intern_put(&intern, utility_slice_empty(), &id_empty_null, &sl_empty_null);
    CHECK(rc == UTILITY_SUCCESS && id_empty_null != UTILITY_SYM_INVALID &&
          sl_empty_null.len == 0U && sl_empty_null.data != NULL && sl_empty_null.data[0] == '\0',
          "intern {NULL,0} yields valid non-zero ID and NUL-terminated 0-len slice");

    rc = utility_intern_put(&intern, utility_slice_from_cstr(""), &id_empty_ptr, &sl_empty_ptr);
    CHECK(rc == UTILITY_SUCCESS && id_empty_ptr == id_empty_null &&
          sl_empty_ptr.data == sl_empty_null.data && utility_intern_count(&intern) == 1U,
          "intern {\"\",0} deduplicates to exact same ID and slice as {NULL,0}");

    CHECK(utility_intern_find(&intern, utility_slice_empty(), &id_lookup, NULL) == 1 &&
          id_lookup == id_empty_null, "intern_find locates {NULL,0}");
    CHECK(utility_intern_find(&intern, utility_slice_from_cstr(""), &id_lookup, NULL) == 1 &&
          id_lookup == id_empty_null, "intern_find locates {\"\",0}");

    /* Invalid slice rejected */
    s1.data = NULL;
    s1.len = 3U;
    CHECK(utility_intern_put(&intern, s1, &id_a, NULL) == UTILITY_ERROR_INVALID_INPUT,
          "intern_put rejects invalid {NULL, >0} slice");

    /* 2. Embedded NUL distinction */
    nul_k1[0] = 'f'; nul_k1[1] = 'o'; nul_k1[2] = 'o'; nul_k1[3] = '\0'; nul_k1[4] = '1';
    nul_k2[0] = 'f'; nul_k2[1] = 'o'; nul_k2[2] = 'o'; nul_k2[3] = '\0'; nul_k2[4] = '2';
    CHECK(utility_slice_from_parts(nul_k1, 5U, &s1) == UTILITY_SUCCESS, "nul_k1");
    CHECK(utility_slice_from_parts(nul_k2, 5U, &s2) == UTILITY_SUCCESS, "nul_k2");

    CHECK(utility_intern_put(&intern, s1, &id_a, NULL) == UTILITY_SUCCESS, "intern foo\\01");
    CHECK(utility_intern_put(&intern, s2, &id_b, NULL) == UTILITY_SUCCESS, "intern foo\\02");
    CHECK(utility_intern_put(&intern, utility_slice_from_cstr("foo"), &id_c, NULL) == UTILITY_SUCCESS,
          "intern foo");
    CHECK(id_a != id_b && id_b != id_c && id_a != id_c,
          "embedded NUL slices get distinct IDs");
    CHECK(utility_intern_get_by_id(&intern, id_b, &sl_out) == UTILITY_SUCCESS &&
          sl_out.len == 5U && sl_out.data[4] == '2' && sl_out.data[5] == '\0',
          "get_by_id restores exact embedded NUL slice + trailing NUL");

    /* Invalid IDs rejected */
    CHECK(utility_intern_get_by_id(&intern, UTILITY_SYM_INVALID, &sl_out) == UTILITY_ERROR_INVALID_INPUT,
          "get_by_id rejects ID 0");
    CHECK(utility_intern_get_by_id(&intern, (utility_sym_id_t)9999U, &sl_out) == UTILITY_ERROR_INVALID_INPUT,
          "get_by_id rejects out-of-range ID");

    /* 3. Scratch-arena isolation: resetting scratch never invalidates interned slices */
    CHECK(utility_arena_init_heap(&scratch, 256U, 4096U) == UTILITY_SUCCESS, "init scratch");
    CHECK(utility_arena_dup_slice(&scratch, utility_slice_from_cstr("ephemeral_token"), &scratch_copy) == UTILITY_SUCCESS,
          "dup into scratch");
    CHECK(utility_intern_put(&intern, scratch_copy, &id_a, &sl_out) == UTILITY_SUCCESS,
          "intern from scratch");
    utility_arena_reset(&scratch);
    utility_arena_destroy(&scratch);
    CHECK(utility_slice_eq_cstr(sl_out, "ephemeral_token") && sl_out.data[sl_out.len] == '\0',
          "interned slice survives scratch arena destroy");

    /* 4. Stress 2,500 keys across multiple hash & dense array resizes; verify pointer stability */
    for (i = 0U; i < 2500U; ++i) {
        sprintf(key_buf, "sym_gen2_phase1_key_%05lu", (unsigned long)i);
        rc = utility_intern_put(&intern, utility_slice_from_cstr(key_buf), &id_a, &sl_out);
        CHECK(rc == UTILITY_SUCCESS && id_a != UTILITY_SYM_INVALID, "stress intern_put");
        if (i < 128U) {
            saved_ids[i] = id_a;
            saved_slices[i] = sl_out;
        }
    }

    /* Re-verify first 128 saved slice pointers AFTER 2,500 inserts & rehashes (ASan checks UAF) */
    for (i = 0U; i < 128U; ++i) {
        sprintf(key_buf, "sym_gen2_phase1_key_%05lu", (unsigned long)i);
        CHECK(utility_slice_eq_cstr(saved_slices[i], key_buf),
              "saved utility_slice_t remains valid across resizes");
        CHECK(utility_intern_find(&intern, utility_slice_from_cstr(key_buf), &id_lookup, &sl_out) == 1 &&
              id_lookup == saved_ids[i] && sl_out.data == saved_slices[i].data,
              "find matches original ID and monotonic sym_arena address");
    }

    /* Re-inserting all 2,500 keys must not change count */
    before_count = utility_intern_count(&intern);
    for (i = 0U; i < 2500U; ++i) {
        sprintf(key_buf, "sym_gen2_phase1_key_%05lu", (unsigned long)i);
        CHECK(utility_intern_put(&intern, utility_slice_from_cstr(key_buf), &id_a, NULL) == UTILITY_SUCCESS,
              "re-intern existing key");
    }
    CHECK(utility_intern_count(&intern) == before_count, "re-interning preserves exact count");

    utility_intern_destroy(&intern);

    /* 5. Bomb-cap atomicity on interner sym_arena */
    CHECK(utility_intern_init(&cap_intern, 16U, 512U) == UTILITY_SUCCESS, "init capped interner");
    hit_cap = 0;
    for (i = 0U; i < 200U; ++i) {
        before_count = utility_intern_count(&cap_intern);
        sprintf(key_buf, "cap_probe_payload_string_%04lu", (unsigned long)i);
        rc = utility_intern_put(&cap_intern, utility_slice_from_cstr(key_buf), &id_a, NULL);
        if (rc == UTILITY_ERR_SEC_BOMB_CAP) {
            CHECK(utility_intern_count(&cap_intern) == before_count,
                  "bomb cap leaves interner count untouched");
            hit_cap = 1;
            break;
        }
        CHECK(rc == UTILITY_SUCCESS, "capped intern_put before cap");
    }
    CHECK(hit_cap == 1, "capped interner hit bomb cap cleanly");
    CHECK(utility_intern_find(&cap_intern, utility_slice_from_cstr("cap_probe_payload_string_0000"),
                              &id_lookup, NULL) == 1,
          "earlier symbols intact after bomb-cap rejection");
    utility_intern_destroy(&cap_intern);
}

int main(void)
{
    test_portable_c89();
    test_diagnostics();
    test_slices_and_ubsan_traps();
    test_arena_fixed_and_heap();
    test_interner_monotonic_and_stress();

    if (g_failures != 0) {
        printf("PHASE1_GEN2_TESTS: FAIL (%d/%d checks failed)\n", g_failures, g_checks);
        return 1;
    }
    printf("PHASE1_GEN2_TESTS: PASS (%d/%d checks passed)\n", g_checks, g_checks);
    return 0;
}
