/******************************************************************************
- Filename:    test_phase2_gen2.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Phase [2] Strict ANSI C89 Unit & Adversarial
               Test Suite for utility_lexer (All 7 Modes, Non-Swallowing Peek,
               Runtime Delimiters, Bomb Caps, Interner Error Propagation).
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <string.h>

#include "utility_portable.h"
#include "utility_slice.h"
#include "utility_arena.h"
#include "utility_lexer.h"

static unsigned long g_checks = 0UL;
static unsigned long g_failed = 0UL;

#define CHECK(cond) do { \
    g_checks += 1UL; \
    if (!(cond)) { \
        g_failed += 1UL; \
        fprintf(stderr, "FAIL [line %d]: %s\n", __LINE__, #cond); \
    } \
} while (0)

static void test_null_and_invalid_guards(void) {
    utility_lexer_t lex;
    utility_lexer_cfg_t cfg;
    utility_token_t tok;
    utility_diag_t diag;
    utility_slice_t bad_slice;
    utility_slice_t empty_s;
    utility_slice_t q_open;

    bad_slice.data = NULL;
    bad_slice.len = 4U;
    empty_s = utility_slice_empty();
    q_open = utility_slice_from_cstr("[");

    CHECK(utility_lexer_init(NULL, empty_s, NULL, NULL) == UTILITY_ERROR_NULL_POINTER);
    CHECK(utility_lexer_init(&lex, bad_slice, NULL, NULL) == UTILITY_ERROR_INVALID_INPUT);

    /* One-sided empty quotes rejected in init */
    cfg = utility_lexer_cfg_default();
    cfg.lquote = q_open;
    cfg.rquote = empty_s;
    CHECK(utility_lexer_init(&lex, empty_s, &cfg, NULL) == UTILITY_ERROR_INVALID_INPUT);

    cfg.lquote = empty_s;
    cfg.rquote = q_open;
    CHECK(utility_lexer_init(&lex, empty_s, &cfg, NULL) == UTILITY_ERROR_INVALID_INPUT);

    /* comment_end without comment_start rejected */
    cfg = utility_lexer_cfg_default();
    cfg.comment_start = empty_s;
    cfg.comment_end = utility_slice_from_cstr("*/");
    CHECK(utility_lexer_init(&lex, empty_s, &cfg, NULL) == UTILITY_ERROR_INVALID_INPUT);

    /* NULL cfg defaults cleanly */
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("abc"), NULL, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(NULL, &tok, &diag) == UTILITY_ERROR_NULL_POINTER);
    CHECK(utility_lexer_next(&lex, NULL, &diag) == UTILITY_ERROR_NULL_POINTER);
    CHECK(utility_lexer_peek(NULL, &tok, &diag) == UTILITY_ERROR_NULL_POINTER);
    CHECK(utility_lexer_peek(&lex, NULL, &diag) == UTILITY_ERROR_NULL_POINTER);
    CHECK(utility_lexer_position(NULL, NULL, NULL, NULL) == UTILITY_ERROR_NULL_POINTER);
    CHECK(utility_lexer_push_mode(NULL, UTILITY_LEX_MODE_SQUOTE, &diag) == UTILITY_ERROR_NULL_POINTER);
    CHECK(utility_lexer_pop_mode(NULL, NULL, &diag) == UTILITY_ERROR_NULL_POINTER);

    /* Mutators validate slices and reject one-sided quotes */
    CHECK(utility_lexer_set_quotes(&lex, bad_slice, q_open) == UTILITY_ERROR_INVALID_INPUT);
    CHECK(utility_lexer_set_quotes(&lex, q_open, empty_s) == UTILITY_ERROR_INVALID_INPUT);
    CHECK(utility_lexer_set_comments(&lex, empty_s, q_open) == UTILITY_ERROR_INVALID_INPUT);
    CHECK(utility_lexer_set_heredoc(&lex, empty_s, 0) == UTILITY_ERROR_INVALID_INPUT);
    CHECK(utility_lexer_set_heredoc(&lex, bad_slice, 0) == UTILITY_ERROR_INVALID_INPUT);

    /* NULL diag permitted everywhere */
    CHECK(utility_lexer_next(&lex, &tok, NULL) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_IDENT);
    CHECK(utility_slice_eq_cstr(tok.lexeme, "abc"));
}

static void test_peek_non_swallowing_and_position(void) {
    utility_lexer_t lex;
    utility_lexer_cfg_t cfg = utility_lexer_cfg_m4();
    utility_token_t t1, t2;
    utility_diag_t diag;
    size_t line = 0U, col = 0U, off = 99U;

    /* Input: "  [hello]" — peek before set_quotes must NOT swallow "[hello]" */
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("  [hello]"), &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &t1, &diag) == UTILITY_SUCCESS);
    CHECK(t1.kind == UTILITY_TOK_WHITESPACE);

    CHECK(utility_lexer_position(&lex, &line, &col, &off) == UTILITY_SUCCESS);
    CHECK(line == 1U && col == 3U && off == 2U);

    /* Peek sees '[' as LBRACKET under default m4 quotes (` and ') */
    CHECK(utility_lexer_peek(&lex, &t1, &diag) == UTILITY_SUCCESS);
    CHECK(t1.kind == UTILITY_TOK_LBRACKET);

    /* Position MUST still be at start of unconsumed token (offset 2, col 3) */
    CHECK(utility_lexer_position(&lex, &line, &col, &off) == UTILITY_SUCCESS);
    CHECK(line == 1U && col == 3U && off == 2U);

    /* Repeated peek is idempotent */
    CHECK(utility_lexer_peek(&lex, &t2, &diag) == UTILITY_SUCCESS);
    CHECK(t2.kind == UTILITY_TOK_LBRACKET);
    CHECK(t2.offset == 2U);

    /* Now changequote([, ]) invalidates peek WITHOUT swallowing '[' */
    CHECK(utility_lexer_set_quotes(&lex, utility_slice_from_cstr("["), utility_slice_from_cstr("]")) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &t1, &diag) == UTILITY_SUCCESS);
    CHECK(t1.kind == UTILITY_TOK_QUOTED);
    CHECK(utility_slice_eq_cstr(t1.lexeme, "[hello]"));
    CHECK(utility_slice_eq_cstr(t1.payload, "hello"));

    /* Peek on error must NOT cache error in has_peek */
    cfg = utility_lexer_cfg_c89();
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("\"unterminated"), &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_peek(&lex, &t1, &diag) == UTILITY_ERR_TRUNCATED);
    CHECK(t1.kind == UTILITY_TOK_ERROR);
    CHECK(lex.has_peek == 0);
    CHECK(utility_lexer_position(&lex, &line, &col, &off) == UTILITY_SUCCESS);
    CHECK(off == 0U && line == 1U && col == 1U);
}

static void test_m4_quotes_comments_and_symmetric(void) {
    utility_lexer_t lex;
    utility_lexer_cfg_t cfg = utility_lexer_cfg_m4();
    utility_token_t tok;
    utility_diag_t diag;
    char deep_buf[2200];
    size_t i;

    /* Nested m4 quotes: `a `b' c' */
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("`a `b' c' # note\ndnl_foo"), &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_QUOTED);
    CHECK((tok.flags & UTILITY_TOK_FLAG_NESTED) != 0U);
    CHECK(utility_slice_eq_cstr(tok.lexeme, "`a `b' c'"));
    CHECK(utility_slice_eq_cstr(tok.payload, "a `b' c"));

    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_WHITESPACE);

    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_COMMENT);
    CHECK(utility_slice_eq_cstr(tok.payload, " note"));

    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_NEWLINE);

    /* dnl_foo stays a single identifier (not a comment prefix) */
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_IDENT);
    CHECK(utility_slice_eq_cstr(tok.lexeme, "dnl_foo"));

    /* Symmetric quotes (lquote == rquote == "'") must auto-disable nesting */
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("'abc'"), &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_set_quotes(&lex, utility_slice_from_cstr("'"), utility_slice_from_cstr("'")) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_QUOTED);
    CHECK(utility_slice_eq_cstr(tok.payload, "abc"));
    CHECK((tok.flags & UTILITY_TOK_FLAG_NESTED) == 0U);

    /* Custom block comment delimiters */
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("<!-- hi\nthere -->ok"), &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_set_comments(&lex, utility_slice_from_cstr("<!--"), utility_slice_from_cstr("-->")) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_COMMENT);
    CHECK((tok.flags & UTILITY_TOK_FLAG_HAS_NEWLINE) != 0U);
    CHECK(utility_slice_eq_cstr(tok.payload, " hi\nthere "));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_IDENT);
    CHECK(utility_slice_eq_cstr(tok.lexeme, "ok"));

    /* Nested quote depth bomb cap (> 1024) */
    for (i = 0U; i < 1030U; ++i) {
        deep_buf[i] = '`';
    }
    for (i = 1030U; i < 2060U; ++i) {
        deep_buf[i] = '\'';
    }
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr(""), &cfg, NULL) == UTILITY_SUCCESS);
    {
        utility_slice_t deep_s;
        CHECK(utility_slice_from_parts(deep_buf, 2060U, &deep_s) == UTILITY_SUCCESS);
        CHECK(utility_lexer_init(&lex, deep_s, &cfg, NULL) == UTILITY_SUCCESS);
        CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_ERR_SEC_BOMB_CAP);
        CHECK(tok.kind == UTILITY_TOK_ERROR);
        CHECK(diag.code == UTILITY_ERR_SEC_BOMB_CAP);
    }
}

static void test_shell_modes_and_heredoc(void) {
    utility_lexer_t lex;
    utility_lexer_cfg_t cfg = utility_lexer_cfg_shell();
    utility_token_t tok;
    utility_diag_t diag;
    utility_lexer_mode_t prev;

    /* 1. NORMAL shell mode: C_STRINGS is OFF, ** is NOT a shell op, <<- before << before < */
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("echo a**b <<-EOF && 'x\\y' \"a\\$b$c\""), &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_IDENT && utility_slice_eq_cstr(tok.lexeme, "echo"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_IDENT && utility_slice_eq_cstr(tok.lexeme, "a"));
    /* '*' is PUNCT, not '**' OP in normal shell mode */
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_PUNCT && utility_slice_eq_cstr(tok.lexeme, "*"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_PUNCT && utility_slice_eq_cstr(tok.lexeme, "*"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_IDENT && utility_slice_eq_cstr(tok.lexeme, "b"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_OP && utility_slice_eq_cstr(tok.lexeme, "<<-"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_IDENT && utility_slice_eq_cstr(tok.lexeme, "EOF"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_OP && utility_slice_eq_cstr(tok.lexeme, "&&"));

    /* 2. SQUOTE mode: literal with ZERO backslash escaping */
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_PUNCT && utility_slice_eq_cstr(tok.lexeme, "'"));
    CHECK(utility_lexer_push_mode(&lex, UTILITY_LEX_MODE_SQUOTE, &diag) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_WORD && utility_slice_eq_cstr(tok.lexeme, "x\\y"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_PUNCT && utility_slice_eq_cstr(tok.lexeme, "'"));
    CHECK(utility_lexer_pop_mode(&lex, &prev, &diag) == UTILITY_SUCCESS);
    CHECK(prev == UTILITY_LEX_MODE_SQUOTE);

    /* 3. DQUOTE mode: escapes \$ but stops on unescaped $ */
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_PUNCT && utility_slice_eq_cstr(tok.lexeme, "\""));
    CHECK(utility_lexer_push_mode(&lex, UTILITY_LEX_MODE_DQUOTE, &diag) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_WORD && utility_slice_eq_cstr(tok.lexeme, "a\\$b"));
    CHECK((tok.flags & UTILITY_TOK_FLAG_ESCAPED) != 0U);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_PUNCT && utility_slice_eq_cstr(tok.lexeme, "$"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_WORD && utility_slice_eq_cstr(tok.lexeme, "c"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_PUNCT && utility_slice_eq_cstr(tok.lexeme, "\""));
    CHECK(utility_lexer_pop_mode(&lex, &prev, &diag) == UTILITY_SUCCESS);
    CHECK(prev == UTILITY_LEX_MODE_DQUOTE);

    /* 4. ARITH mode: supports ** and << and )) */
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("2**10 + (x << 1))"), &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_push_mode(&lex, UTILITY_LEX_MODE_ARITH, &diag) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_NUMBER && utility_slice_eq_cstr(tok.lexeme, "2"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_OP && utility_slice_eq_cstr(tok.lexeme, "**"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_NUMBER && utility_slice_eq_cstr(tok.lexeme, "10"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_OP && utility_slice_eq_cstr(tok.lexeme, "+"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_LPAREN);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_IDENT && utility_slice_eq_cstr(tok.lexeme, "x"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_OP && utility_slice_eq_cstr(tok.lexeme, "<<"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_NUMBER && utility_slice_eq_cstr(tok.lexeme, "1"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_RPAREN);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_RPAREN);

    /* 5. HEREDOC mode: tab-only strip (spaces MUST NOT match) & pos == 0 start-of-line */
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("line1\n  EOF\n\t\tEOF\nnext"), &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_set_heredoc(&lex, utility_slice_from_cstr("EOF"), 1) == UTILITY_SUCCESS);
    CHECK(utility_lexer_push_mode(&lex, UTILITY_LEX_MODE_HEREDOC, &diag) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_WORD);
    /* "  EOF\n" had spaces, so it stayed in the body; "\t\tEOF\n" terminated it */
    CHECK(utility_slice_eq_cstr(tok.payload, "line1\n  EOF\n"));
    CHECK(utility_lexer_pop_mode(&lex, &prev, &diag) == UTILITY_SUCCESS);
    CHECK(prev == UTILITY_LEX_MODE_HEREDOC);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_IDENT && utility_slice_eq_cstr(tok.lexeme, "next"));

    /* HEREDOC immediate delimiter at pos == 0 and EOF without trailing newline */
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("END"), &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_set_heredoc(&lex, utility_slice_from_cstr("END"), 0) == UTILITY_SUCCESS);
    CHECK(utility_lexer_push_mode(&lex, UTILITY_LEX_MODE_HEREDOC, &diag) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_WORD && tok.payload.len == 0U);
    CHECK(utility_slice_eq_cstr(tok.lexeme, "END"));

    /* Unterminated HEREDOC */
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("body\nNO_MATCH\n"), &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_set_heredoc(&lex, utility_slice_from_cstr("EOF"), 0) == UTILITY_SUCCESS);
    CHECK(utility_lexer_push_mode(&lex, UTILITY_LEX_MODE_HEREDOC, &diag) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_ERR_TRUNCATED);
    CHECK(tok.kind == UTILITY_TOK_ERROR && diag.code == UTILITY_ERR_TRUNCATED);
}

static void test_c89_pp_numbers_ops_and_strings(void) {
    utility_lexer_t lex;
    utility_lexer_cfg_t cfg = utility_lexer_cfg_c89();
    utility_token_t tok;
    utility_diag_t diag;

    CHECK(utility_lexer_init(&lex,
        utility_slice_from_cstr("1e+foo .5 . ... <<= ## \"a\\\"b\" 'c' /* c */ // l\n"),
        &cfg, NULL) == UTILITY_SUCCESS);

    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_NUMBER && utility_slice_eq_cstr(tok.lexeme, "1e+foo"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_NUMBER && utility_slice_eq_cstr(tok.lexeme, ".5"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_PUNCT && utility_slice_eq_cstr(tok.lexeme, "."));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_OP && utility_slice_eq_cstr(tok.lexeme, "..."));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_OP && utility_slice_eq_cstr(tok.lexeme, "<<="));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_OP && utility_slice_eq_cstr(tok.lexeme, "##"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_STRING && utility_slice_eq_cstr(tok.payload, "a\\\"b"));
    CHECK((tok.flags & UTILITY_TOK_FLAG_ESCAPED) != 0U);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_CHAR && utility_slice_eq_cstr(tok.payload, "c"));

    /* EOF is idempotent with {NULL, 0} */
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_EOF && tok.lexeme.data == NULL && tok.lexeme.len == 0U);
    CHECK(tok.line == 2U && tok.col == 1U);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_EOF && tok.line == 2U && tok.col == 1U);
}

static void test_crlf_bare_cr_high_bit_nul_and_mode_cap(void) {
    utility_lexer_t lex;
    utility_lexer_cfg_t cfg = utility_lexer_cfg_default();
    utility_token_t tok;
    utility_diag_t diag;
    char raw_buf[16];
    utility_slice_t raw_s;
    size_t i;

    /* CRLF vs bare CR: "a\r\nb\rc" -> line 1: a, line 2: b (bare CR is ws), c still line 2 */
    cfg.flags |= UTILITY_LEX_FLAG_EMIT_NEWLINE;
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("a\r\nb\rc"), &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.line == 1U && tok.col == 1U && utility_slice_eq_cstr(tok.lexeme, "a"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_NEWLINE && tok.lexeme.len == 2U);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.line == 2U && tok.col == 1U && utility_slice_eq_cstr(tok.lexeme, "b"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.line == 2U && tok.col == 3U && utility_slice_eq_cstr(tok.lexeme, "c"));

    /* Embedded NUL + high-bit bytes (0x80..0xFF) must advance without stalling */
    raw_buf[0] = 'x';
    raw_buf[1] = '\0';
    raw_buf[2] = (char)0xC3;
    raw_buf[3] = (char)0xA9;
    raw_buf[4] = 'y';
    CHECK(utility_slice_from_parts(raw_buf, 5U, &raw_s) == UTILITY_SUCCESS);
    CHECK(utility_lexer_init(&lex, raw_s, &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_IDENT && utility_slice_eq_cstr(tok.lexeme, "x"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_PUNCT && tok.lexeme.len == 1U && tok.lexeme.data[0] == '\0');
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_WORD && tok.lexeme.len == 2U);
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_IDENT && utility_slice_eq_cstr(tok.lexeme, "y"));
    CHECK(utility_lexer_next(&lex, &tok, &diag) == UTILITY_SUCCESS);
    CHECK(tok.kind == UTILITY_TOK_EOF);

    /* Mode stack depth cap (64 total: base + 63 pushes) + base pop rejection */
    CHECK(utility_lexer_init(&lex, utility_slice_empty(), &cfg, NULL) == UTILITY_SUCCESS);
    CHECK(utility_lexer_pop_mode(&lex, NULL, &diag) == UTILITY_ERROR_INVALID_INPUT);
    for (i = 1U; i < UTILITY_LEX_MAX_MODE_DEPTH; ++i) {
        CHECK(utility_lexer_push_mode(&lex, UTILITY_LEX_MODE_CMD_SUBST, &diag) == UTILITY_SUCCESS);
    }
    CHECK(utility_lexer_mode_depth(&lex) == UTILITY_LEX_MAX_MODE_DEPTH);
    CHECK(utility_lexer_push_mode(&lex, UTILITY_LEX_MODE_CMD_SUBST, &diag) == UTILITY_ERR_SEC_BOMB_CAP);
    CHECK(diag.code == UTILITY_ERR_SEC_BOMB_CAP);
    for (i = 1U; i < UTILITY_LEX_MAX_MODE_DEPTH; ++i) {
        CHECK(utility_lexer_pop_mode(&lex, NULL, &diag) == UTILITY_SUCCESS);
    }
    CHECK(utility_lexer_mode_depth(&lex) == 1U);
    CHECK(utility_lexer_current_mode(&lex) == UTILITY_LEX_MODE_NORMAL);
}

static void test_interning_and_error_propagation(void) {
    utility_intern_t intern;
    utility_lexer_t lex;
    utility_lexer_cfg_t cfg = utility_lexer_cfg_c89();
    utility_token_t t1, t2, t3;
    utility_diag_t diag;

    cfg.flags |= UTILITY_LEX_FLAG_INTERN_IDENTS;

    /* Normal interning deduplicates identical identifiers to same non-zero ID */
    CHECK(utility_intern_init(&intern, 16U, 0U) == UTILITY_SUCCESS);
    CHECK(utility_lexer_init(&lex, utility_slice_from_cstr("foo bar foo"), &cfg, &intern) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &t1, &diag) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &t2, &diag) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &t3, &diag) == UTILITY_SUCCESS);
    CHECK(t1.sym_id != UTILITY_SYM_INVALID);
    CHECK(t2.sym_id != UTILITY_SYM_INVALID);
    CHECK(t1.sym_id == t3.sym_id);
    CHECK(t1.sym_id != t2.sym_id);
    utility_intern_destroy(&intern);

    /* Bomb-capped interner: failure MUST propagate as UTILITY_TOK_ERROR + exact code */
    CHECK(utility_intern_init(&intern, 8U, 128U) == UTILITY_SUCCESS);
    CHECK(utility_lexer_init(&lex,
        utility_slice_from_cstr("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"),
        &cfg, &intern) == UTILITY_SUCCESS);
    CHECK(utility_lexer_next(&lex, &t1, &diag) == UTILITY_ERR_SEC_BOMB_CAP);
    CHECK(t1.kind == UTILITY_TOK_ERROR);
    CHECK(t1.sym_id == UTILITY_SYM_INVALID);
    CHECK(diag.code == UTILITY_ERR_SEC_BOMB_CAP);
    utility_intern_destroy(&intern);
}

int main(void) {
    test_null_and_invalid_guards();
    test_peek_non_swallowing_and_position();
    test_m4_quotes_comments_and_symmetric();
    test_shell_modes_and_heredoc();
    test_c89_pp_numbers_ops_and_strings();
    test_crlf_bare_cr_high_bit_nul_and_mode_cap();
    test_interning_and_error_propagation();

    printf("PHASE 2 GEN 2 CHECKS: %lu/%lu PASSED\n", g_checks - g_failed, g_checks);
    return (g_failed == 0UL) ? 0 : 1;
}
