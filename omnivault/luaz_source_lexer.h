/******************************************************************************
- Filename:    luaz_source_lexer.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Clean-Room Lua Source Lexer for `luaz` (Pure ANSI C89,
               Zero <ctype.h>, Zero External Libs, Binary-Safe Strings).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef LUAZ_SOURCE_LEXER_H
#define LUAZ_SOURCE_LEXER_H

#include "utility_portable.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LZ_TK_EOF = 0,
    LZ_TK_ERROR,
    LZ_TK_IDENT,
    LZ_TK_INT,
    LZ_TK_FLOAT,
    LZ_TK_STRING,
    /* Keywords */
    LZ_TK_AND,
    LZ_TK_BREAK,
    LZ_TK_DO,
    LZ_TK_ELSE,
    LZ_TK_ELSEIF,
    LZ_TK_END,
    LZ_TK_FALSE,
    LZ_TK_FOR,
    LZ_TK_FUNCTION,
    LZ_TK_IF,
    LZ_TK_IN,
    LZ_TK_LOCAL,
    LZ_TK_NIL,
    LZ_TK_NOT,
    LZ_TK_OR,
    LZ_TK_REPEAT,
    LZ_TK_RETURN,
    LZ_TK_THEN,
    LZ_TK_TRUE,
    LZ_TK_UNTIL,
    LZ_TK_WHILE,
    /* Operators & Punctuation */
    LZ_TK_PLUS,
    LZ_TK_MINUS,
    LZ_TK_STAR,
    LZ_TK_SLASH,
    LZ_TK_IDIV,
    LZ_TK_PERCENT,
    LZ_TK_CARET,
    LZ_TK_HASH,
    LZ_TK_EQ,
    LZ_TK_NE,
    LZ_TK_LE,
    LZ_TK_GE,
    LZ_TK_LT,
    LZ_TK_GT,
    LZ_TK_ASSIGN,
    LZ_TK_LPAREN,
    LZ_TK_RPAREN,
    LZ_TK_LBRACE,
    LZ_TK_RBRACE,
    LZ_TK_LBRACK,
    LZ_TK_RBRACK,
    LZ_TK_SEMI,
    LZ_TK_COLON,
    LZ_TK_COMMA,
    LZ_TK_DOT,
    LZ_TK_CONCAT,
    LZ_TK_DOTS
} luaz_tok_kind_t;

typedef struct luaz_tok_s {
    luaz_tok_kind_t kind;
    utility_u32_t   line;
    utility_i64_t   ival;
    double          fval;
    char           *str;   /* Heap-owned for LZ_TK_STRING/LZ_TK_IDENT/LZ_TK_ERROR */
    size_t          len;
} luaz_tok_t;

typedef struct luaz_lexer_s {
    const char   *src;
    size_t        len;
    size_t        pos;
    utility_u32_t line;
} luaz_lexer_t;

void luaz_lexer_init(luaz_lexer_t *lex, const char *src, size_t len);
void luaz_tok_free(luaz_tok_t *tok);
void luaz_lexer_next(luaz_lexer_t *lex, luaz_tok_t *out);

#ifdef __cplusplus
}
#endif

#endif /* LUAZ_SOURCE_LEXER_H */
