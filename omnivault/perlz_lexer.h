/******************************************************************************
 * Filename:    perlz_lexer.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 2 — Dual-Stage perlz Lexer:
 *              - Stage A: Layer 0 structural tokenizer (`utility_lexer`)
 *              - Stage B: Parser-guided quote-like & regex sub-lexer
 *                (`perlz_lex_quotelike`) supporting nested paired delimiters
 *                `m{}`, `s{}{}`, `q[]`, `qq{}`, `qw()`, `qr{}`, `tr{}{}`, `/pat/`.
 *              - X-ray `--dump-tokens` emitter for `arch-utils a-de-regt stream`.
 *              Pure ANSI C89, zero <ctype.h>, zero getenv(), zero external libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef PERLZ_LEXER_H
#define PERLZ_LEXER_H

#include "perlz_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PERLZ_QL_MATCH = 0,
    PERLZ_QL_SUBST = 1,
    PERLZ_QL_Q     = 2,
    PERLZ_QL_QQ    = 3,
    PERLZ_QL_QW    = 4,
    PERLZ_QL_QR    = 5,
    PERLZ_QL_TR    = 6
} perlz_ql_kind_t;

typedef struct {
    perlz_ql_kind_t kind;
    perlz_strbuf_t  part1;
    perlz_strbuf_t  part2;
    utility_u32_t   re_flags;
    int             is_global;
    size_t          end_pos;
    size_t          end_line;
    size_t          end_col;
} perlz_ql_result_t;

/* Initialize Stage A structural lexer config for perlz */
utility_lexer_cfg_t perlz_lexer_cfg(void);

/* Stage B: Parser-guided quote-like / regex sub-lexer starting at `start_pos`.
 * Synchronizes `lex->pos`, `lex->line`, `lex->col`, and clears `lex->has_peek`.
 * Returns 0 on success, -1 on syntax error (sets `*out_err`). */
int perlz_lex_quotelike(utility_lexer_t *lex,
                        size_t start_pos,
                        int allow_bare_slash,
                        perlz_ql_result_t *out,
                        const char **out_err);

void perlz_ql_result_free(perlz_ql_result_t *r);

/* X-ray `--dump-tokens` emitter (pipeable into `arch-utils a-de-regt stream`) */
int perlz_lexer_dump_tokens(const char *src, size_t len, FILE *out);

#ifdef __cplusplus
}
#endif

#endif /* PERLZ_LEXER_H */
