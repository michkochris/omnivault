/******************************************************************************
- Filename:    utility_lexer.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Zero-Heap Pull Tokenizer / Scanner with Runtime
               Multi-Byte Delimiters & Bounded Mode Stack (Pure ANSI C89,
               Zero I/O, Zero <ctype.h>, Zero Heap).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_LEXER_H
#define ARCH_UTILS_UTILITY_LEXER_H

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_slice.h"
#include "utility_arena.h"

#ifdef __cplusplus
extern "C" {
#endif

/* --- Hard Security Caps --- */
#define UTILITY_LEX_MAX_MODE_DEPTH  ((size_t)64U)
#define UTILITY_LEX_MAX_QUOTE_DEPTH ((size_t)1024U)

/* --- Lexical Modes (7 concrete contracts) --- */
typedef enum {
    UTILITY_LEX_MODE_NORMAL = 0,
    UTILITY_LEX_MODE_SQUOTE = 1,
    UTILITY_LEX_MODE_DQUOTE = 2,
    UTILITY_LEX_MODE_BACKTICK = 3,
    UTILITY_LEX_MODE_CMD_SUBST = 4,
    UTILITY_LEX_MODE_ARITH = 5,
    UTILITY_LEX_MODE_HEREDOC = 6
} utility_lexer_mode_t;

/* --- Unified Token Kinds --- */
typedef enum {
    UTILITY_TOK_EOF = 0,
    UTILITY_TOK_ERROR = 1,
    UTILITY_TOK_WHITESPACE = 2,
    UTILITY_TOK_NEWLINE = 3,
    UTILITY_TOK_COMMENT = 4,
    UTILITY_TOK_IDENT = 5,
    UTILITY_TOK_NUMBER = 6,
    UTILITY_TOK_STRING = 7,
    UTILITY_TOK_CHAR = 8,
    UTILITY_TOK_QUOTED = 9,
    UTILITY_TOK_WORD = 10,
    UTILITY_TOK_OP = 11,
    UTILITY_TOK_LPAREN = 12,
    UTILITY_TOK_RPAREN = 13,
    UTILITY_TOK_LBRACKET = 14,
    UTILITY_TOK_RBRACKET = 15,
    UTILITY_TOK_LBRACE = 16,
    UTILITY_TOK_RBRACE = 17,
    UTILITY_TOK_PUNCT = 18
} utility_token_kind_t;

/* --- Token Flags --- */
#define UTILITY_TOK_FLAG_NONE        ((utility_u32_t)0U)
#define UTILITY_TOK_FLAG_ESCAPED     ((utility_u32_t)(1U << 0))
#define UTILITY_TOK_FLAG_NESTED      ((utility_u32_t)(1U << 1))
#define UTILITY_TOK_FLAG_HAS_NEWLINE ((utility_u32_t)(1U << 2))

/* --- Lexer Feature Flags --- */
#define UTILITY_LEX_FLAG_NONE          ((utility_u32_t)0U)
#define UTILITY_LEX_FLAG_EMIT_WS       ((utility_u32_t)(1U << 0))
#define UTILITY_LEX_FLAG_EMIT_NEWLINE  ((utility_u32_t)(1U << 1))
#define UTILITY_LEX_FLAG_EMIT_COMMENTS ((utility_u32_t)(1U << 2))
#define UTILITY_LEX_FLAG_NESTED_QUOTES ((utility_u32_t)(1U << 3))
#define UTILITY_LEX_FLAG_C_COMMENTS    ((utility_u32_t)(1U << 4))
#define UTILITY_LEX_FLAG_HASH_COMMENTS ((utility_u32_t)(1U << 5))
#define UTILITY_LEX_FLAG_C_STRINGS     ((utility_u32_t)(1U << 6))
#define UTILITY_LEX_FLAG_NUMBERS       ((utility_u32_t)(1U << 7))
#define UTILITY_LEX_FLAG_C_OPS         ((utility_u32_t)(1U << 8))
#define UTILITY_LEX_FLAG_SHELL_OPS     ((utility_u32_t)(1U << 9))
#define UTILITY_LEX_FLAG_INTERN_IDENTS ((utility_u32_t)(1U << 10))
#define UTILITY_LEX_FLAG_PP_NUMBERS    ((utility_u32_t)(1U << 11))

/*
 * Emitted Token Record (LP64 SysV AMD64 size == 72 bytes).
 *
 * Ownership contract:
 *   - `lexeme` and `payload` are non-owning slices into the lexer's input buffer.
 *   - For UTILITY_TOK_COMMENT, UTILITY_TOK_STRING, UTILITY_TOK_CHAR,
 *     UTILITY_TOK_QUOTED, and HEREDOC UTILITY_TOK_WORD, `payload` holds the
 *     inner bytes without outer delimiters (or body before heredoc terminator).
 *   - On UTILITY_TOK_EOF, both `lexeme` and `payload` are canonical `{NULL, 0}`.
 */
typedef struct {
    utility_token_kind_t kind;
    utility_u32_t        flags;
    utility_slice_t      lexeme;
    utility_slice_t      payload;
    utility_sym_id_t     sym_id;
    size_t               line;
    size_t               col;
    size_t               offset;
} utility_token_t;

/*
 * Runtime Lexer Configuration.
 *
 * Lifetime contract:
 *   - `lquote`, `rquote`, `comment_start`, and `comment_end` are non-owning
 *     slices that MUST outlive the `utility_lexer_t` using them.
 *   - `lquote` and `rquote` must either BOTH be empty (disabled) or BOTH
 *     non-empty; one-sided empty quotes are rejected with UTILITY_ERROR_INVALID_INPUT.
 *   - If `lquote` equals `rquote`, nested quoting is automatically disabled.
 *   - `comment_start` is prefix-matched (e.g. "#", "//", slash-star, "--").
 *     Consumers like omni-m4 handle `dnl` as a macro keyword rather than a
 *     changecom prefix so identifiers like `dnl_foo` are never mis-lexed.
 */
typedef struct {
    utility_slice_t lquote;
    utility_slice_t rquote;
    utility_slice_t comment_start;
    utility_slice_t comment_end;
    utility_u32_t   flags;
} utility_lexer_cfg_t;

/*
 * Zero-Heap Pull Lexer State.
 *
 * Peek invariant:
 *   - `utility_lexer_peek()` leaves `pos`/`line`/`col` at the start of the
 *     unconsumed token and caches `peek_after_*` separately.
 *   - Calling `push_mode()`, `pop_mode()`, `set_quotes()`, `set_comments()`,
 *     or `set_heredoc()` clears `has_peek = 0` without swallowing any token.
 */
typedef struct {
    utility_slice_t     input;
    size_t              pos;
    size_t              line;
    size_t              col;
    utility_lexer_cfg_t cfg;
    unsigned char       modes[UTILITY_LEX_MAX_MODE_DEPTH];
    size_t              mode_depth;
    utility_slice_t     heredoc_delim;
    int                 heredoc_strip_tabs;
    utility_intern_t   *intern;
    int                 has_peek;
    utility_token_t     peek_tok;
    size_t              peek_after_pos;
    size_t              peek_after_line;
    size_t              peek_after_col;
} utility_lexer_t;

/* Preset configuration constructors (zero-heap, pure C89). */
utility_lexer_cfg_t utility_lexer_cfg_default(void);
utility_lexer_cfg_t utility_lexer_cfg_config(void);
utility_lexer_cfg_t utility_lexer_cfg_m4(void);
utility_lexer_cfg_t utility_lexer_cfg_shell(void);
utility_lexer_cfg_t utility_lexer_cfg_c89(void);

/*
 * Initialize lexer over non-owning `input` slice.
 * - `cfg == NULL` uses `utility_lexer_cfg_default()`.
 * - `intern` is optional (may be NULL).
 */
utility_error_t utility_lexer_init(
    utility_lexer_t *lex,
    utility_slice_t input,
    const utility_lexer_cfg_t *cfg,
    utility_intern_t *intern
);

/* Pull and consume the next token (`diag` may be NULL). */
utility_error_t utility_lexer_next(
    utility_lexer_t *lex,
    utility_token_t *out,
    utility_diag_t *diag
);

/* Look ahead one token without advancing `pos`/`line`/`col` (`diag` may be NULL). */
utility_error_t utility_lexer_peek(
    utility_lexer_t *lex,
    utility_token_t *out,
    utility_diag_t *diag
);

/* Bounded mode stack operations (invalidates peek cache without dropping tokens). */
utility_error_t utility_lexer_push_mode(
    utility_lexer_t *lex,
    utility_lexer_mode_t mode,
    utility_diag_t *diag
);

utility_error_t utility_lexer_pop_mode(
    utility_lexer_t *lex,
    utility_lexer_mode_t *out_prev,
    utility_diag_t *diag
);

utility_lexer_mode_t utility_lexer_current_mode(const utility_lexer_t *lex);
size_t utility_lexer_mode_depth(const utility_lexer_t *lex);

/* Runtime delimiter mutators (non-owning slices; invalidate peek cache). */
utility_error_t utility_lexer_set_quotes(
    utility_lexer_t *lex,
    utility_slice_t lquote,
    utility_slice_t rquote
);

utility_error_t utility_lexer_set_comments(
    utility_lexer_t *lex,
    utility_slice_t comment_start,
    utility_slice_t comment_end
);

utility_error_t utility_lexer_set_heredoc(
    utility_lexer_t *lex,
    utility_slice_t delim,
    int strip_tabs
);

/* Query current unconsumed cursor coordinates (any out pointer may be NULL). */
utility_error_t utility_lexer_position(
    const utility_lexer_t *lex,
    size_t *out_line,
    size_t *out_col,
    size_t *out_offset
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_LEXER_H */
