/******************************************************************************
- Filename:    utility_c89_tokens.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room ANSI C89 Translation Phases 5-6 Token
               Converter (pp-token -> c-token): adjacent string literal
               concatenation, C89 escape decoding, strict pp-number validation,
               and all 32 ANSI C89 keywords.
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_C89_TOKENS_H
#define ARCH_UTILS_UTILITY_C89_TOKENS_H

#include "utility_preproc_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    C89_TOK_EOF = 0,
    C89_TOK_IDENT,
    C89_TOK_INT_LIT,
    C89_TOK_FLOAT_LIT,
    C89_TOK_CHAR_LIT,
    C89_TOK_STR_LIT,
    C89_TOK_PUNCT,

    /* All 32 ANSI C89 keywords */
    C89_KW_AUTO,
    C89_KW_BREAK,
    C89_KW_CASE,
    C89_KW_CHAR,
    C89_KW_CONST,
    C89_KW_CONTINUE,
    C89_KW_DEFAULT,
    C89_KW_DO,
    C89_KW_DOUBLE,
    C89_KW_ELSE,
    C89_KW_ENUM,
    C89_KW_EXTERN,
    C89_KW_FLOAT,
    C89_KW_FOR,
    C89_KW_GOTO,
    C89_KW_IF,
    C89_KW_INT,
    C89_KW_LONG,
    C89_KW_REGISTER,
    C89_KW_RETURN,
    C89_KW_SHORT,
    C89_KW_SIGNED,
    C89_KW_SIZEOF,
    C89_KW_STATIC,
    C89_KW_STRUCT,
    C89_KW_SWITCH,
    C89_KW_TYPEDEF,
    C89_KW_UNION,
    C89_KW_UNSIGNED,
    C89_KW_VOID,
    C89_KW_VOLATILE,
    C89_KW_WHILE
} ccc_c89_tok_kind_t;

/* Integer literal type classification (exact ANSI C89 rules) */
typedef enum {
    C89_INT_INT = 0,
    C89_INT_UINT,
    C89_INT_LONG,
    C89_INT_ULONG
} ccc_c89_int_rank_t;

/* Float literal type classification */
typedef enum {
    C89_FLT_FLOAT = 0,
    C89_FLT_DOUBLE,
    C89_FLT_LDOUBLE
} ccc_c89_flt_rank_t;

typedef struct {
    ccc_c89_tok_kind_t kind;
    utility_slice_t    text;       /* Raw token text or decoded string bytes */
    utility_sym_id_t   sym_id;     /* Interned ID for IDENT/KW */
    utility_sym_id_t   file_id;
    utility_u32_t      line;
    utility_u32_t      col;
    utility_u64_t      uval;       /* Decoded integer / char value */
    double             fval;       /* Decoded floating value */
    ccc_c89_int_rank_t int_rank;
    ccc_c89_flt_rank_t flt_rank;
    int                is_wide;    /* 1 for L"..." or L'...' */
} ccc_c89_tok_t;

typedef struct {
    ccc_c89_tok_t *items;
    size_t         count;
    size_t         cap;
} ccc_c89_tokvec_t;

/* Interned C89 keyword table (seeded once per parser/compiler context) */
typedef struct {
    utility_sym_id_t kw_ids[32];
} ccc_c89_kw_table_t;

void            ccc_c89_tokvec_init(ccc_c89_tokvec_t *v);
void            ccc_c89_tokvec_destroy(ccc_c89_tokvec_t *v);
utility_error_t ccc_c89_tokvec_push(ccc_c89_tokvec_t *v, const ccc_c89_tok_t *tok);

utility_error_t ccc_c89_kw_init(ccc_c89_kw_table_t *kt, utility_intern_t *intern);
ccc_c89_tok_kind_t ccc_c89_kw_lookup(const ccc_c89_kw_table_t *kt, utility_sym_id_t sym_id);

/*
 * Convert Phase 4 pp-tokens into Phase 5-6 C89 tokens:
 *   - Decodes C89 escape sequences in char and string literals
 *   - Concatenates adjacent string literals (with wide-string consistency)
 *   - Validates strict C89 pp-numbers (int & float)
 *   - Classifies the 32 ANSI C89 keywords
 */
utility_error_t ccc_c89_convert_pp_tokens(
    utility_arena_t *arena,
    utility_intern_t *intern,
    utility_diag_bag_t *diag,
    const ccc_c89_kw_table_t *kt,
    const ccc_pp_tok_t *pp_toks,
    size_t pp_count,
    ccc_c89_tokvec_t *out_toks
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_C89_TOKENS_H */
