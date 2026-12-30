/******************************************************************************
- Filename:    test_phase4a_gen2.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Phase [4a] Strict ANSI C89 Unit & Adversarial
               Test Suite for utility_regex (Pike VM Leftmost-First Priority,
               Captures, BRE-to-ERE, ReDoS Bomb Caps, Character Classes).
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <string.h>

#include "utility_portable.h"
#include "utility_slice.h"
#include "utility_arena.h"
#include "utility_regex.h"

static unsigned long g_checks = 0UL;
static unsigned long g_failed = 0UL;

#define CHECK(cond) do { \
    g_checks += 1UL; \
    if (!(cond)) { \
        g_failed += 1UL; \
        fprintf(stderr, "FAIL [line %d]: %s\n", __LINE__, #cond); \
    } \
} while (0)

static int run_search(
    const char *pat,
    utility_u32_t flags,
    const char *text,
    size_t start_off,
    int anchored,
    int *out_matched,
    utility_regex_match_t *out_match
) {
    utility_arena_t pat_arena;
    utility_arena_t scratch;
    utility_regex_t re;
    utility_regex_ctx_t ctx;
    utility_diag_t diag;
    utility_error_t err;

    if (utility_arena_init_heap(&pat_arena, 8192U, 4U * 1024U * 1024U) != UTILITY_SUCCESS) {
        return 0;
    }
    if (utility_arena_init_heap(&scratch, 16384U, 4U * 1024U * 1024U) != UTILITY_SUCCESS) {
        utility_arena_destroy(&pat_arena);
        return 0;
    }

    err = utility_regex_compile(&re, utility_slice_from_cstr(pat), flags, &pat_arena, &diag);
    if (err != UTILITY_SUCCESS) {
        utility_arena_destroy(&scratch);
        utility_arena_destroy(&pat_arena);
        return 0;
    }
    err = utility_regex_ctx_init(&ctx, &re, &scratch, 0U);
    if (err != UTILITY_SUCCESS) {
        utility_arena_destroy(&scratch);
        utility_arena_destroy(&pat_arena);
        return 0;
    }
    if (anchored != 0) {
        err = utility_regex_match_anchored(&re, &ctx, utility_slice_from_cstr(text),
                                           start_off, out_matched, out_match, &diag);
    } else {
        err = utility_regex_search(&re, &ctx, utility_slice_from_cstr(text),
                                   start_off, out_matched, out_match, &diag);
    }

    utility_arena_destroy(&scratch);
    utility_arena_destroy(&pat_arena);
    return (err == UTILITY_SUCCESS) ? 1 : 0;
}

static void test_leftmost_first_and_eof_epsilon(void) {
    int matched = 0;
    utility_regex_match_t m;

    /* Leftmost-first: earlier start position beats later start, even if later matches sooner */
    CHECK(run_search("ab|b", UTILITY_REGEX_NONE, "ab", 0U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "ab"));

    /* Higher-priority thread continues after lower-priority branch hits OP_MATCH */
    CHECK(run_search("xab|a", UTILITY_REGEX_NONE, "xab", 0U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "xab"));

    /* Alternation leftmost priority: a|ab on "ab" picks "a" (Perl/Pike VM leftmost-first) */
    CHECK(run_search("a|ab", UTILITY_REGEX_NONE, "ab", 0U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "a"));

    /* Backtrack-free NFA explores both branches when continuation requires it */
    CHECK(run_search("(a|ab)c", UTILITY_REGEX_NONE, "abc", 0U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "abc"));
    CHECK(m.present[1] == 1U && utility_slice_eq_cstr(m.groups[1], "ab"));

    /* Greedy repetition */
    CHECK(run_search("a+", UTILITY_REGEX_NONE, "xxaaaayy", 0U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "aaaa"));

    /* Zero-length epsilon matches at start_offset == input.len */
    CHECK(run_search("^$", UTILITY_REGEX_NONE, "", 0U, 0, &matched, &m));
    CHECK(matched == 1 && m.groups[0].len == 0U);

    CHECK(run_search("$", UTILITY_REGEX_NONE, "abc", 3U, 0, &matched, &m));
    CHECK(matched == 1 && m.groups[0].len == 0U);

    CHECK(run_search("a*", UTILITY_REGEX_NONE, "abc", 3U, 0, &matched, &m));
    CHECK(matched == 1 && m.groups[0].len == 0U);

    CHECK(run_search("\\b", UTILITY_REGEX_NONE, "abc", 3U, 0, &matched, &m));
    CHECK(matched == 1 && m.groups[0].len == 0U);
}

static void test_assertions_full_buffer_and_anchored(void) {
    int matched = 0;
    utility_regex_match_t m;

    /* ^ evaluates against full input buffer (pos == 0), NOT start_offset */
    CHECK(run_search("^bc", UTILITY_REGEX_NONE, "abc", 1U, 0, &matched, &m));
    CHECK(matched == 0);

    /* MULTILINE ^ matches immediately after '\n' even when start_offset > 0 */
    CHECK(run_search("^bar$", UTILITY_REGEX_MULTILINE, "foo\nbar\nbaz", 2U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "bar"));

    /* \b evaluates against full input buffer (input.data[pos - 1]) */
    CHECK(run_search("\\bbc", UTILITY_REGEX_NONE, "abc", 1U, 0, &matched, &m));
    CHECK(matched == 0);
    CHECK(run_search("\\Bbc", UTILITY_REGEX_NONE, "abc", 1U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "bc"));

    /* match_anchored is start-anchored at start_offset (not full-span unless $) */
    CHECK(run_search("bc", UTILITY_REGEX_NONE, "abcd", 1U, 1, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "bc"));
    CHECK(run_search("cd", UTILITY_REGEX_NONE, "abcd", 1U, 1, &matched, &m));
    CHECK(matched == 0);
}

static void test_captures_limits_and_nosub(void) {
    utility_arena_t pat_arena;
    utility_arena_t scratch;
    utility_regex_t re;
    utility_regex_ctx_t ctx;
    utility_regex_match_t m;
    utility_diag_t diag;
    int matched = 0;

    CHECK(utility_arena_init_heap(&pat_arena, 8192U, 4U * 1024U * 1024U) == UTILITY_SUCCESS);
    CHECK(utility_arena_init_heap(&scratch, 16384U, 4U * 1024U * 1024U) == UTILITY_SUCCESS);

    /* Optional group & non-capturing group */
    CHECK(run_search("(?:foo)-(a)?-(b+)", UTILITY_REGEX_NONE, "foo--bbb", 0U, 0, &matched, &m));
    CHECK(matched == 1 && m.group_count == 3U);
    CHECK(m.present[0] == 1U && utility_slice_eq_cstr(m.groups[0], "foo--bbb"));
    CHECK(m.present[1] == 0U && m.groups[1].data == NULL && m.groups[1].len == 0U);
    CHECK(m.present[2] == 1U && utility_slice_eq_cstr(m.groups[2], "bbb"));

    /* Exactly 15 capturing groups ($0..$15) MUST succeed */
    CHECK(utility_regex_compile(&re,
        utility_slice_from_cstr("(a)(b)(c)(d)(e)(f)(g)(h)(i)(j)(k)(l)(m)(n)(o)"),
        UTILITY_REGEX_NONE, &pat_arena, &diag) == UTILITY_SUCCESS);
    CHECK(re.capture_count == 15U && re.slot_count == 32U);
    CHECK(utility_regex_ctx_init(&ctx, &re, &scratch, 0U) == UTILITY_SUCCESS);
    CHECK(utility_regex_search(&re, &ctx, utility_slice_from_cstr("abcdefghijklmno"),
                               0U, &matched, &m, &diag) == UTILITY_SUCCESS);
    CHECK(matched == 1 && m.group_count == 16U);
    CHECK(m.present[15] == 1U && utility_slice_eq_cstr(m.groups[15], "o"));

    /* 16th capturing group MUST fail with UTILITY_ERR_SEC_BOMB_CAP */
    CHECK(utility_regex_compile(&re,
        utility_slice_from_cstr("(a)(b)(c)(d)(e)(f)(g)(h)(i)(j)(k)(l)(m)(n)(o)(p)"),
        UTILITY_REGEX_NONE, &pat_arena, &diag) == UTILITY_ERR_SEC_BOMB_CAP);
    CHECK(diag.code == UTILITY_ERR_SEC_BOMB_CAP);

    /* NOSUB sets slot_count == 0 and matches cleanly */
    CHECK(utility_regex_compile(&re, utility_slice_from_cstr("(foo)(bar)"),
                                UTILITY_REGEX_NOSUB, &pat_arena, &diag) == UTILITY_SUCCESS);
    CHECK(re.slot_count == 0U);
    CHECK(utility_regex_ctx_init(&ctx, &re, &scratch, 0U) == UTILITY_SUCCESS);
    CHECK(utility_regex_search(&re, &ctx, utility_slice_from_cstr("xxfoobar"),
                               0U, &matched, NULL, &diag) == UTILITY_SUCCESS);
    CHECK(matched == 1);

    /* start_offset > input.len rejected cleanly */
    CHECK(utility_regex_search(&re, &ctx, utility_slice_from_cstr("abc"),
                               4U, &matched, NULL, &diag) == UTILITY_ERROR_INVALID_INPUT);
    CHECK(utility_regex_match_anchored(&re, &ctx, utility_slice_from_cstr("abc"),
                                       4U, &matched, NULL, &diag) == UTILITY_ERROR_INVALID_INPUT);

    utility_arena_destroy(&scratch);
    utility_arena_destroy(&pat_arena);
}

static void test_classes_quantifiers_and_redos_bombs(void) {
    utility_arena_t pat_arena;
    utility_arena_t scratch;
    utility_regex_t re;
    utility_regex_ctx_t ctx;
    utility_regex_match_t m;
    utility_diag_t diag;
    int matched = 0;

    CHECK(utility_arena_init_heap(&pat_arena, 8192U, 4U * 1024U * 1024U) == UTILITY_SUCCESS);
    CHECK(utility_arena_init_heap(&scratch, 16384U, 4U * 1024U * 1024U) == UTILITY_SUCCESS);

    /* Leading ], leading/trailing -, ICASE full-range folding [Y-b], [^a] matching '\n' */
    CHECK(run_search("[]a]+", UTILITY_REGEX_NONE, "x]a]y", 0U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "]a]"));

    CHECK(run_search("[^]a]+", UTILITY_REGEX_NONE, "]aXYZ]", 0U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "XYZ"));

    CHECK(run_search("[-a]+", UTILITY_REGEX_NONE, "x-a-y", 0U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "-a-"));

    CHECK(run_search("[a-]+", UTILITY_REGEX_NONE, "x-a-y", 0U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "-a-"));

    /* [Y-b] under ICASE covers Y, Z, [, \, ], ^, _, `, a, b AND folds y, z, A, B */
    CHECK(run_search("^[Y-b]+$", UTILITY_REGEX_ICASE, "yzAB", 0U, 0, &matched, &m));
    CHECK(matched == 1);

    /* [^a] MUST match '\n' even with DOTALL off; '.' MUST NOT match '\n' without DOTALL */
    CHECK(run_search("[^a]", UTILITY_REGEX_NONE, "\n", 0U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "\n"));
    CHECK(run_search(".", UTILITY_REGEX_NONE, "\n", 0U, 0, &matched, &m));
    CHECK(matched == 0);
    CHECK(run_search(".", UTILITY_REGEX_DOTALL, "\n", 0U, 0, &matched, &m));
    CHECK(matched == 1);

    /* Reversed range [z-a] and shorthand-in-range [\d-a] / [a-\d] rejected */
    CHECK(utility_regex_compile(&re, utility_slice_from_cstr("[z-a]"), 0U, &pat_arena, &diag) == UTILITY_ERROR_INVALID_INPUT);
    CHECK(utility_regex_compile(&re, utility_slice_from_cstr("[\\d-a]"), 0U, &pat_arena, &diag) == UTILITY_ERROR_INVALID_INPUT);
    CHECK(utility_regex_compile(&re, utility_slice_from_cstr("[a-\\d]"), 0U, &pat_arena, &diag) == UTILITY_ERROR_INVALID_INPUT);

    /* High-bit bytes (0x80..0xFF) in class bitmap */
    {
        char hi[3];
        utility_slice_t hi_s;
        hi[0] = (char)0xC3;
        hi[1] = (char)0xA9;
        hi[2] = '\0';
        CHECK(utility_slice_from_parts(hi, 2U, &hi_s) == UTILITY_SUCCESS);
        CHECK(utility_regex_compile(&re, utility_slice_from_cstr("[^a-z]+"), 0U, &pat_arena, &diag) == UTILITY_SUCCESS);
        CHECK(utility_regex_ctx_init(&ctx, &re, &scratch, 0U) == UTILITY_SUCCESS);
        CHECK(utility_regex_search(&re, &ctx, hi_s, 0U, &matched, &m, &diag) == UTILITY_SUCCESS);
        CHECK(matched == 1 && m.groups[0].len == 2U);
    }

    /* {m,n} exact, range, {0}/{0,0}, n < m rejection, decimal overflow */
    CHECK(run_search("^a{2,4}$", UTILITY_REGEX_NONE, "aaa", 0U, 0, &matched, &m));
    CHECK(matched == 1);
    CHECK(run_search("^a{2,4}$", UTILITY_REGEX_NONE, "a", 0U, 0, &matched, &m));
    CHECK(matched == 0);
    CHECK(run_search("^(a){0}b$", UTILITY_REGEX_NONE, "b", 0U, 0, &matched, &m));
    CHECK(matched == 1 && m.present[1] == 0U);
    CHECK(run_search("^x(a){0,0}y$", UTILITY_REGEX_NONE, "xy", 0U, 0, &matched, &m));
    CHECK(matched == 1 && m.present[1] == 0U);

    CHECK(utility_regex_compile(&re, utility_slice_from_cstr("a{5,2}"), 0U, &pat_arena, &diag) == UTILITY_ERROR_INVALID_INPUT);
    CHECK(utility_regex_compile(&re, utility_slice_from_cstr("a{99999999999999999999}"), 0U, &pat_arena, &diag) == UTILITY_ERR_SEC_BOMB_CAP);

    /* Nested {m,n} multiplicative bomb MUST trigger UTILITY_ERR_SEC_BOMB_CAP */
    CHECK(utility_regex_compile(&re, utility_slice_from_cstr("((a{1,100}){1,100}){1,100}"),
                                0U, &pat_arena, &diag) == UTILITY_ERR_SEC_BOMB_CAP);

    /* Nullable inner loop (a*){0,100} and (a*)* MUST complete without spinning */
    CHECK(run_search("(a*){0,100}b", UTILITY_REGEX_NONE, "aaaaaab", 0U, 0, &matched, &m));
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "aaaaaab"));
    CHECK(run_search("(a*)*b", UTILITY_REGEX_NONE, "aaaaaaaaaaaaaaa", 0U, 0, &matched, &m));
    CHECK(matched == 0);

    /* Literal-prefix hint: unconditional only, respects ICASE */
    CHECK(utility_regex_compile(&re, utility_slice_from_cstr("foo"), 0U, &pat_arena, &diag) == UTILITY_SUCCESS);
    CHECK(re.has_prefix == 1U && re.prefix_byte == (unsigned char)'f');
    CHECK(utility_regex_compile(&re, utility_slice_from_cstr("foo|bar"), 0U, &pat_arena, &diag) == UTILITY_SUCCESS);
    CHECK(re.has_prefix == 0U);
    CHECK(utility_regex_compile(&re, utility_slice_from_cstr("a?foo"), 0U, &pat_arena, &diag) == UTILITY_SUCCESS);
    CHECK(re.has_prefix == 0U);
    CHECK(utility_regex_compile(&re, utility_slice_from_cstr("Foo"), UTILITY_REGEX_ICASE, &pat_arena, &diag) == UTILITY_SUCCESS);
    CHECK(re.has_prefix == 1U && re.prefix_icase == 1U);
    CHECK(utility_regex_ctx_init(&ctx, &re, &scratch, 0U) == UTILITY_SUCCESS);
    CHECK(utility_regex_search(&re, &ctx, utility_slice_from_cstr("xxxFOOyyy"), 0U, &matched, &m, &diag) == UTILITY_SUCCESS);
    CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "FOO"));

    /* Step budget cap enforcement */
    CHECK(utility_regex_compile(&re, utility_slice_from_cstr("(a|b)+c"), 0U, &pat_arena, &diag) == UTILITY_SUCCESS);
    CHECK(utility_regex_ctx_init(&ctx, &re, &scratch, 5U) == UTILITY_SUCCESS);
    CHECK(utility_regex_search(&re, &ctx, utility_slice_from_cstr("abababababab"),
                               0U, &matched, &m, &diag) == UTILITY_ERR_SEC_BOMB_CAP);

    utility_arena_destroy(&scratch);
    utility_arena_destroy(&pat_arena);
}

static void test_bre_to_ere_and_find_literal(void) {
    utility_arena_t arena;
    utility_slice_t ere;
    utility_slice_t lit;
    utility_diag_t diag;
    int found = 0;

    CHECK(utility_arena_init_heap(&arena, 4096U, 1024U * 1024U) == UTILITY_SUCCESS);

    /* BRE: \(foo\)\+\|bar(lit)[a+?]\\(x) -> (foo)+|bar\(lit\)[a+?]\\\(x\) */
    CHECK(utility_regex_bre_to_ere(
        utility_slice_from_cstr("\\(foo\\)\\+\\|bar(lit)[a+?]\\\\(x)"),
        &arena, &ere, &diag) == UTILITY_SUCCESS);
    CHECK(utility_slice_eq_cstr(ere, "(foo)+|bar\\(lit\\)[a+?]\\\\\\(x\\)"));

    /* Compile translated ERE and match literal "(lit)" */
    {
        int matched = 0;
        utility_regex_match_t m;
        CHECK(run_search("(foo)+|bar\\(lit\\)", UTILITY_REGEX_NONE, "bar(lit)", 0U, 0, &matched, &m));
        CHECK(matched == 1 && utility_slice_eq_cstr(m.groups[0], "bar(lit)"));
    }

    /* find_literal: exact, ICASE, empty needle, NULL empty haystack, start_offset > len */
    CHECK(utility_regex_find_literal(utility_slice_from_cstr("Hello World"),
                                     utility_slice_from_cstr("world"),
                                     UTILITY_REGEX_NONE, 0U, &found, &lit) == UTILITY_SUCCESS);
    CHECK(found == 0);

    CHECK(utility_regex_find_literal(utility_slice_from_cstr("Hello World"),
                                     utility_slice_from_cstr("world"),
                                     UTILITY_REGEX_ICASE, 0U, &found, &lit) == UTILITY_SUCCESS);
    CHECK(found == 1 && utility_slice_eq_cstr(lit, "World"));

    CHECK(utility_regex_find_literal(utility_slice_from_cstr("abc"),
                                     utility_slice_empty(),
                                     UTILITY_REGEX_NONE, 2U, &found, &lit) == UTILITY_SUCCESS);
    CHECK(found == 1 && lit.len == 0U);

    CHECK(utility_regex_find_literal(utility_slice_empty(),
                                     utility_slice_empty(),
                                     UTILITY_REGEX_NONE, 0U, &found, &lit) == UTILITY_SUCCESS);
    CHECK(found == 1 && lit.data == NULL && lit.len == 0U);

    CHECK(utility_regex_find_literal(utility_slice_from_cstr("abc"),
                                     utility_slice_from_cstr("a"),
                                     UTILITY_REGEX_NONE, 4U, &found, &lit) == UTILITY_ERROR_INVALID_INPUT);

    utility_arena_destroy(&arena);
}

int main(void) {
    test_leftmost_first_and_eof_epsilon();
    test_assertions_full_buffer_and_anchored();
    test_captures_limits_and_nosub();
    test_classes_quantifiers_and_redos_bombs();
    test_bre_to_ere_and_find_literal();

    printf("PHASE 4a GEN 2 CHECKS: %lu/%lu PASSED\n", g_checks - g_failed, g_checks);
    return (g_failed == 0UL) ? 0 : 1;
}
