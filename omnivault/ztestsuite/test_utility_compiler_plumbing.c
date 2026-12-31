/******************************************************************************
- Filename:    test_utility_compiler_plumbing.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Gen 2b Compiler Plumbing Verification Suite:
               - utility_intern (10,000+ inserts, collisions, seed table, caps)
               - utility_symtab (depth 0..64, shadowing, pop restore, namespaces,
                 duplicate rejection, C89 typedef shadowing scenario)
               - utility_diag   (multi-file #include chains, utility_diag_t
                 ingest bridge, deterministic formatting, max_diags cap)
               Plain-text PASS/FAIL output (strict ANSI C89, zero external deps).
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "utility_interner.h"
#include "utility_symbol_table.h"
#include "utility_diagnostic.h"
#include "utility_scanner.h"

static int g_pass = 0;
static int g_fail = 0;

static void check(int cond, const char *name)
{
    if (cond) {
        g_pass++;
        printf("[PASS] %s\n", name);
    } else {
        g_fail++;
        printf("[FAIL] %s\n", name);
    }
}

static void test_intern_basics_and_10k(void)
{
    utility_intern_t intern;
    utility_sym_id_t id_a = UTILITY_SYM_INVALID;
    utility_sym_id_t id_b = UTILITY_SYM_INVALID;
    utility_sym_id_t id_empty1 = UTILITY_SYM_INVALID;
    utility_sym_id_t id_empty2 = UTILITY_SYM_INVALID;
    utility_sym_id_t kw_ids[6];
    const char *keywords[6] = {
        "int", "struct", "typedef", "return", "while", "static"
    };
    utility_slice_t sl;
    const char *cstr;
    unsigned long i;
    int all_unique = 1;
    int all_match = 1;
    utility_sym_id_t *ids = NULL;

    check(utility_intern_init(&intern, 0U, 0U) == UTILITY_SUCCESS,
          "intern: init default");

    check(utility_intern_seed_table(&intern, keywords, 6U, kw_ids) == UTILITY_SUCCESS,
          "intern: seed_table 6 C89 keywords");
    check(kw_ids[0] != UTILITY_SYM_INVALID && kw_ids[2] != UTILITY_SYM_INVALID &&
          kw_ids[0] != kw_ids[2],
          "intern: seeded keyword IDs valid and distinct");

    check(utility_intern_cstr(&intern, "typedef", &id_a) == UTILITY_SUCCESS &&
          id_a == kw_ids[2],
          "intern: cstr deduplicates against seeded keyword");

    check(utility_intern_find_cstr(&intern, "struct", &id_b) == 1 &&
          id_b == kw_ids[1],
          "intern: find_cstr hits existing keyword");
    check(utility_intern_find_cstr(&intern, "nonexistent_kw", &id_b) == 0,
          "intern: find_cstr misses absent symbol");

    cstr = utility_intern_cstr_by_id(&intern, kw_ids[2]);
    check(cstr != NULL && strcmp(cstr, "typedef") == 0,
          "intern: cstr_by_id returns NUL-terminated string");
    check(utility_intern_get(&intern, kw_ids[2], &sl) == UTILITY_SUCCESS &&
          sl.len == 7U && memcmp(sl.data, "typedef", 7U) == 0,
          "intern: get returns exact slice");
    check(utility_intern_cstr_by_id(&intern, UTILITY_SYM_INVALID) == NULL,
          "intern: cstr_by_id rejects UTILITY_SYM_INVALID");

    /* Empty slice canonical deduplication */
    check(utility_intern_slice(&intern, utility_slice_empty(), &id_empty1) == UTILITY_SUCCESS &&
          id_empty1 != UTILITY_SYM_INVALID,
          "intern: empty slice {NULL,0} gets non-zero ID");
    check(utility_intern_cstr(&intern, "", &id_empty2) == UTILITY_SUCCESS &&
          id_empty2 == id_empty1,
          "intern: empty cstr deduplicates to same canonical ID");

    /* 10,000+ inserts + collision/lookup identity verification */
    ids = (utility_sym_id_t *)calloc(10240U, sizeof(utility_sym_id_t));
    check(ids != NULL, "intern: allocate 10240 ID tracking array");
    if (ids != NULL) {
        for (i = 0UL; i < 10240UL; i++) {
            char buf[32];
            sprintf(buf, "sym_%05lu", i);
            if (utility_intern_cstr(&intern, buf, &ids[i]) != UTILITY_SUCCESS ||
                ids[i] == UTILITY_SYM_INVALID) {
                all_unique = 0;
                break;
            }
        }
        for (i = 0UL; i < 10240UL && all_unique; i++) {
            char buf[32];
            utility_sym_id_t probe = UTILITY_SYM_INVALID;
            const char *resolved;
            sprintf(buf, "sym_%05lu", i);
            if (!utility_intern_find_cstr(&intern, buf, &probe) || probe != ids[i]) {
                all_match = 0;
                break;
            }
            resolved = utility_intern_cstr_by_id(&intern, probe);
            if (resolved == NULL || strcmp(resolved, buf) != 0) {
                all_match = 0;
                break;
            }
        }
        free(ids);
    }
    check(all_unique && all_match,
          "intern: 10,240 inserts + round-trip lookup & cstr_by_id identity");

    /* Fail-closed max_entries cap via utility_intern_put_capped */
    {
        size_t cur_cnt = utility_intern_count(&intern);
        utility_sym_id_t cap_id = UTILITY_SYM_INVALID;
        /* Existing symbol still succeeds at cap */
        check(utility_intern_put_capped(&intern, utility_slice_from_cstr("typedef"),
                                        cur_cnt, &cap_id, NULL) == UTILITY_SUCCESS &&
              cap_id == kw_ids[2],
              "intern: put_capped allows existing symbol at cap");
        /* New symbol fails closed with UTILITY_ERROR_SIZE_LIMIT */
        check(utility_intern_put_capped(&intern, utility_slice_from_cstr("brand_new_over_cap"),
                                        cur_cnt, &cap_id, NULL) == UTILITY_ERROR_SIZE_LIMIT &&
              cap_id == UTILITY_SYM_INVALID,
              "intern: put_capped fails closed on new symbol at max_entries");
    }

    utility_intern_destroy(&intern);
}

static void test_symtab_scopes_and_c89_typedef(void)
{
    utility_arena_t arena;
    utility_intern_t intern;
    utility_symtab_t st;
    utility_diag_bag_t bag;
    utility_sym_id_t sym_foo = UTILITY_SYM_INVALID;
    utility_sym_id_t sym_bar = UTILITY_SYM_INVALID;
    utility_sym_id_t file_main = UTILITY_SYM_INVALID;
    utility_sym_entry_t e;
    utility_sym_entry_t out;
    utility_u32_t d;
    int depth_ok = 1;

    check(utility_arena_init_heap(&arena, 65536U, 4U * 1024U * 1024U) == UTILITY_SUCCESS,
          "symtab: init heap arena");
    check(utility_intern_init(&intern, 0U, 0U) == UTILITY_SUCCESS,
          "symtab: init interner");
    check(utility_symtab_init(&st, &arena, 64U, 2048U) == UTILITY_SUCCESS,
          "symtab: init max_depth=64 max_symbols=2048");
    check(utility_diag_bag_init(&bag, &arena, &intern, 16U) == UTILITY_SUCCESS,
          "symtab: init diag bag");

    (void)utility_intern_cstr(&intern, "foo", &sym_foo);
    (void)utility_intern_cstr(&intern, "bar", &sym_bar);
    (void)utility_intern_cstr(&intern, "test.c", &file_main);

    /* Cannot pop global scope 0 */
    check(utility_symtab_pop_scope(&st) == UTILITY_ERROR_INVALID_INPUT,
          "symtab: pop_scope on depth 0 fails closed");

    /* Reject UTILITY_SYM_INVALID */
    memset(&e, 0, sizeof(e));
    e.sym_id = UTILITY_SYM_INVALID;
    check(utility_symtab_define(&st, &e) == UTILITY_ERROR_INVALID_INPUT,
          "symtab: define rejects UTILITY_SYM_INVALID");

    /* C89 typedef shadowing scenario:
     * Global scope 0: typedef int foo; (ns=ORDINARY, kind=1 TYPEDEF)
     *                 struct foo { ... }; (ns=TAG, kind=2 STRUCT)
     */
    memset(&e, 0, sizeof(e));
    e.sym_id  = sym_foo;
    e.ns      = UTILITY_SYM_NS_ORDINARY;
    e.kind    = 1U; /* TYPEDEF */
    e.type_id = 10U;
    e.line    = 1U;
    e.col     = 13U;
    e.aux_u64 = 1001UL;
    check(utility_symtab_define(&st, &e) == UTILITY_SUCCESS,
          "symtab: define global typedef foo (ORDINARY)");

    /* Same name in TAG namespace MUST coexist cleanly */
    e.ns      = UTILITY_SYM_NS_TAG;
    e.kind    = 2U; /* STRUCT */
    e.type_id = 20U;
    e.line    = 2U;
    e.aux_u64 = 2002UL;
    check(utility_symtab_define(&st, &e) == UTILITY_SUCCESS,
          "symtab: define global struct foo (TAG namespace isolated)");

    check(utility_symtab_lookup(&st, sym_foo, UTILITY_SYM_NS_ORDINARY, &out) == 1 &&
          out.kind == 1U && out.scope_depth == 0U && out.aux_u64 == 1001UL,
          "symtab: lookup foo (ORDINARY) returns TYPEDEF");
    check(utility_symtab_lookup(&st, sym_foo, UTILITY_SYM_NS_TAG, &out) == 1 &&
          out.kind == 2U && out.scope_depth == 0U && out.aux_u64 == 2002UL,
          "symtab: lookup foo (TAG) returns STRUCT");

    /* Inner block scope 1: int foo = 1; shadows typedef foo */
    check(utility_symtab_push_scope(&st) == UTILITY_SUCCESS &&
          utility_symtab_depth(&st) == 1U,
          "symtab: push inner block scope (depth 1)");

    /* lookup_current must miss global foo before shadowing */
    check(utility_symtab_lookup_current(&st, sym_foo, UTILITY_SYM_NS_ORDINARY, &out) == 0,
          "symtab: lookup_current misses outer-scope foo");

    memset(&e, 0, sizeof(e));
    e.sym_id  = sym_foo;
    e.ns      = UTILITY_SYM_NS_ORDINARY;
    e.kind    = 3U; /* VAR */
    e.type_id = 10U;
    e.line    = 5U;
    e.col     = 9U;
    e.aux_u64 = 3003UL;
    check(utility_symtab_define(&st, &e) == UTILITY_SUCCESS,
          "symtab: inner int foo shadows global typedef foo");

    check(utility_symtab_lookup(&st, sym_foo, UTILITY_SYM_NS_ORDINARY, &out) == 1 &&
          out.kind == 3U && out.scope_depth == 1U && out.aux_u64 == 3003UL,
          "symtab: lookup foo in inner scope resolves to VAR");
    check(utility_symtab_lookup_current(&st, sym_foo, UTILITY_SYM_NS_ORDINARY, &out) == 1 &&
          out.kind == 3U,
          "symtab: lookup_current hits shadowed foo in depth 1");

    /* Duplicate declaration in SAME scope -> rejected + emits diag with exact file:line:col */
    e.line = 6U;
    e.col  = 9U;
    if (utility_symtab_define(&st, &e) == UTILITY_ERROR_INVALID_INPUT) {
        utility_u32_t didx = UTILITY_DIAG_NO_PARENT;
        char fbuf[256];
        size_t flen = 0U;
        check(1, "symtab: duplicate foo in same scope rejected");
        check(utility_diag_bag_emit(&bag, UTILITY_DIAG_SEV_ERROR, 1U, file_main,
                                    6U, 9U, 3U, UTILITY_DIAG_NO_PARENT,
                                    "redefinition of 'foo' in same scope", &didx) == UTILITY_SUCCESS,
              "symtab+diag: emit duplicate-decl diagnostic");
        check(utility_diag_bag_format_line(&bag, didx, fbuf, sizeof(fbuf), &flen) == UTILITY_SUCCESS &&
              strcmp(fbuf, "test.c:6:9: error[E0001]: redefinition of 'foo' in same scope") == 0,
              "symtab+diag: deterministic plain-text file:line:col format");
    } else {
        check(0, "symtab: duplicate foo in same scope rejected");
    }

    /* Pop inner scope -> global typedef foo MUST be restored */
    check(utility_symtab_pop_scope(&st) == UTILITY_SUCCESS &&
          utility_symtab_depth(&st) == 0U,
          "symtab: pop inner block scope back to depth 0");
    check(utility_symtab_lookup(&st, sym_foo, UTILITY_SYM_NS_ORDINARY, &out) == 1 &&
          out.kind == 1U && out.scope_depth == 0U && out.aux_u64 == 1001UL,
          "symtab: global typedef foo restored cleanly after pop");

    /* Deep nesting 0..64 + max_depth cap + full unwind */
    for (d = 1U; d <= 64U; d++) {
        if (utility_symtab_push_scope(&st) != UTILITY_SUCCESS) {
            depth_ok = 0;
            break;
        }
        memset(&e, 0, sizeof(e));
        e.sym_id  = sym_bar;
        e.ns      = UTILITY_SYM_NS_ORDINARY;
        e.kind    = (utility_u16_t)d;
        e.aux_u64 = (utility_u64_t)d;
        if (utility_symtab_define(&st, &e) != UTILITY_SUCCESS) {
            depth_ok = 0;
            break;
        }
    }
    check(depth_ok && utility_symtab_depth(&st) == 64U,
          "symtab: push & shadow across depths 1..64");
    check(utility_symtab_push_scope(&st) == UTILITY_ERROR_BUFFER_OVERFLOW,
          "symtab: push beyond max_depth (64) fails closed");

    for (d = 64U; d >= 1U && depth_ok; d--) {
        if (!utility_symtab_lookup(&st, sym_bar, UTILITY_SYM_NS_ORDINARY, &out) ||
            out.scope_depth != d || out.aux_u64 != (utility_u64_t)d) {
            depth_ok = 0;
            break;
        }
        if (utility_symtab_pop_scope(&st) != UTILITY_SUCCESS) {
            depth_ok = 0;
            break;
        }
    }
    check(depth_ok && utility_symtab_depth(&st) == 0U &&
          utility_symtab_lookup(&st, sym_bar, UTILITY_SYM_NS_ORDINARY, &out) == 0,
          "symtab: unwind depths 64..0 restores every level & clears bar");

    utility_intern_destroy(&intern);
    utility_arena_destroy(&arena);
}

static void test_diag_multifile_and_caps(void)
{
    utility_arena_t arena;
    utility_intern_t intern;
    utility_diag_bag_t bag;
    utility_sym_id_t f_main = UTILITY_SYM_INVALID;
    utility_sym_id_t f_hdr  = UTILITY_SYM_INVALID;
    utility_u32_t idx_inc = UTILITY_DIAG_NO_PARENT;
    utility_u32_t idx_err = UTILITY_DIAG_NO_PARENT;
    utility_u32_t idx_ing = UTILITY_DIAG_NO_PARENT;
    utility_diag_item_t item;
    utility_diag_t legacy_diag;
    char line_buf[256];
    size_t len = 0U;
    utility_u32_t i;

    check(utility_arena_init_heap(&arena, 32768U, 1024U * 1024U) == UTILITY_SUCCESS,
          "diag: init arena");
    check(utility_intern_init(&intern, 0U, 0U) == UTILITY_SUCCESS,
          "diag: init interner");
    check(utility_diag_bag_init(&bag, &arena, &intern, 4U) == UTILITY_SUCCESS,
          "diag: init bag max_diags=4");

    (void)utility_intern_cstr(&intern, "main.c", &f_main);
    (void)utility_intern_cstr(&intern, "include/types.h", &f_hdr);

    check(utility_diag_bag_has_errors(&bag) == 0,
          "diag: fresh bag has_errors == 0");

    /* Parent #include provenance frame (NOTE) -> child ERROR */
    check(utility_diag_bag_emit(&bag, UTILITY_DIAG_SEV_NOTE, 0U, f_main,
                                12U, 1U, 18U, UTILITY_DIAG_NO_PARENT,
                                "in file included from here", &idx_inc) == UTILITY_SUCCESS &&
          idx_inc == 0U,
          "diag: emit parent #include note frame");
    check(utility_diag_bag_has_errors(&bag) == 0,
          "diag: NOTE does not set has_errors");

    check(utility_diag_bag_emit(&bag, UTILITY_DIAG_SEV_ERROR, 42U, f_hdr,
                                88U, 15U, 4U, idx_inc,
                                "unknown type name 'u128'", &idx_err) == UTILITY_SUCCESS &&
          idx_err == 1U,
          "diag: emit child error pointing to parent frame");
    check(utility_diag_bag_has_errors(&bag) == 1,
          "diag: ERROR sets has_errors == 1");
    check(utility_diag_bag_get(&bag, idx_err, &item) == UTILITY_SUCCESS &&
          item.parent_idx == idx_inc && item.file_id == f_hdr,
          "diag: parent_idx provenance chain preserved");

    check(utility_diag_bag_format_line(&bag, idx_err, line_buf, sizeof(line_buf), &len) == UTILITY_SUCCESS &&
          strcmp(line_buf, "include/types.h:88:15: error[E0042]: unknown type name 'u128'") == 0,
          "diag: format_line produces exact plain-text diagnostic");

    /* Bridge from utility_slice.h utility_diag_t */
    utility_diag_clear(&legacy_diag);
    utility_diag_set(&legacy_diag, UTILITY_ERROR_INVALID_INPUT, 19U, 7U, 210U,
                     "unterminated character constant");
    check(utility_diag_bag_ingest_diag(&bag, UTILITY_DIAG_SEV_WARN, f_main,
                                       UTILITY_DIAG_NO_PARENT, &legacy_diag, &idx_ing) == UTILITY_SUCCESS &&
          idx_ing == 2U,
          "diag: ingest utility_diag_t bridge succeeds");
    check(utility_diag_bag_format_line(&bag, idx_ing, line_buf, sizeof(line_buf), &len) == UTILITY_SUCCESS &&
          strcmp(line_buf, "main.c:19:7: warning[W0006]: unterminated character constant") == 0,
          "diag: ingested utility_diag_t formats deterministically");

    /* Fill remaining slot (idx 3) and then trigger 5 suppressed overflows */
    check(utility_diag_bag_emit(&bag, UTILITY_DIAG_SEV_FATAL, 99U, f_main,
                                100U, 1U, 1U, UTILITY_DIAG_NO_PARENT,
                                "too many errors", NULL) == UTILITY_SUCCESS,
          "diag: 4th diagnostic fills max_diags=4");

    for (i = 0U; i < 5U; i++) {
        utility_error_t rc = utility_diag_bag_emit(
            &bag, UTILITY_DIAG_SEV_ERROR, 100U + i, f_main,
            200U + i, 1U, 1U, UTILITY_DIAG_NO_PARENT, "cascading error", NULL
        );
        if (rc != UTILITY_ERROR_SIZE_LIMIT) {
            check(0, "diag: overflow past max_diags fails closed");
            break;
        }
    }
    check(utility_diag_bag_suppressed(&bag) == 5U &&
          utility_diag_bag_count(&bag, UTILITY_DIAG_SEV_NOTE) == 4U &&
          utility_diag_bag_count(&bag, UTILITY_DIAG_SEV_ERROR) == 2U,
          "diag: max_diags truncation + suppressed_count == 5 verified");

    utility_intern_destroy(&intern);
    utility_arena_destroy(&arena);
}

static void test_scan_cursor_and_escapes(void)
{
    utility_arena_t arena;
    utility_scan_t sc;
    utility_scan_mark_t mk;
    utility_slice_t sl;
    unsigned char ch = 0U;

    check(utility_arena_init_heap(&arena, 16384U, 262144U) == UTILITY_SUCCESS,
          "scan: init arena");

    /* Line/col tracking across LF & CRLF + O(1) mark/reset */
    check(utility_scan_init(&sc, utility_slice_from_cstr("ab\ncd\r\nef")) == UTILITY_SUCCESS &&
          sc.line == 1U && sc.col == 1U,
          "scan: init sets line=1 col=1");
    check(utility_scan_match_cstr(&sc, "ab") == 1 && sc.line == 1U && sc.col == 3U,
          "scan: match_cstr advances col cleanly");
    mk = utility_scan_mark(&sc);
    check(utility_scan_next(&sc, &ch) == 1 && ch == (unsigned char)'\n' &&
          sc.line == 2U && sc.col == 1U,
          "scan: LF advances line=2 col=1");
    check(utility_scan_match_cstr(&sc, "cd\r\n") == 1 && sc.line == 3U && sc.col == 1U,
          "scan: CRLF counts as single newline (line=3 col=1)");
    check(utility_scan_peek_at(&sc, 1U, &ch) == 1 && ch == (unsigned char)'f',
          "scan: peek_at(1) reads 'f'");
    utility_scan_reset(&sc, mk);
    check(sc.pos == 2U && sc.line == 1U && sc.col == 3U,
          "scan: mark/reset restores pos/line/col in O(1)");

    /* Backslash line continuation + double-quoted escape decoding (with embedded NUL) */
    check(utility_scan_init(&sc, utility_slice_from_cstr(
            "\"hi\\n\\t\\$\\x41\\102\\0\\\nend\" rest")) == UTILITY_SUCCESS,
          "scan: init quoted escape input");
    check(utility_scan_match_byte(&sc, (unsigned char)'"') == 1,
          "scan: consume opening quote");
    check(utility_scan_decode_quoted(&sc, &arena, (unsigned char)'"',
                                     UTILITY_SCAN_ESC_ALL, &sl) == UTILITY_SUCCESS &&
          sl.len == 11U &&
          memcmp(sl.data, "hi\n\t$AB\0end", 11U) == 0 &&
          sl.data[11] == '\0',
          "scan: decode_quoted handles \\n \\t \\$ \\x41 \\102 \\0 and \\\\\\n");
    check(utility_scan_skip_hspace(&sc) == 1U &&
          utility_scan_match_cstr(&sc, "rest") == 1 &&
          utility_scan_eof(&sc) == 1,
          "scan: cursor positioned cleanly after closing quote");

    /* Single-quoted raw POSIX mode (esc_flags == 0) */
    check(utility_scan_init(&sc, utility_slice_from_cstr("'raw\\n$x'")) == UTILITY_SUCCESS &&
          utility_scan_match_byte(&sc, (unsigned char)'\'') == 1 &&
          utility_scan_decode_quoted(&sc, &arena, (unsigned char)'\'', 0U, &sl) == UTILITY_SUCCESS &&
          sl.len == 7U && strcmp(sl.data, "raw\\n$x") == 0,
          "scan: raw single-quoted mode preserves backslashes and $");

    /* Unterminated quoted string fails closed & rewinds cursor */
    check(utility_scan_init(&sc, utility_slice_from_cstr("\"unterminated")) == UTILITY_SUCCESS &&
          utility_scan_match_byte(&sc, (unsigned char)'"') == 1 &&
          utility_scan_decode_quoted(&sc, &arena, (unsigned char)'"',
                                     UTILITY_SCAN_ESC_ALL, &sl) == UTILITY_ERR_TRUNCATED &&
          sc.pos == 1U,
          "scan: unterminated quoted string fails closed and rewinds");

    /* Strict unknown escape rejection */
    check(utility_scan_init(&sc, utility_slice_from_cstr("q")) == UTILITY_SUCCESS &&
          utility_scan_decode_escape(&sc, UTILITY_SCAN_ESC_BASIC | UTILITY_SCAN_ESC_STRICT,
                                     &ch) == UTILITY_ERROR_INVALID_INPUT,
          "scan: strict mode rejects unknown escape \\q");

    utility_arena_destroy(&arena);
}

int main(void)
{
    printf("=== Layer 0 Gen 2b Compiler Plumbing Verification Suite ===\n");
    test_intern_basics_and_10k();
    test_symtab_scopes_and_c89_typedef();
    test_diag_multifile_and_caps();
    test_scan_cursor_and_escapes();
    printf("===========================================================\n");
    printf("TOTAL: %d PASS, %d FAIL\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
