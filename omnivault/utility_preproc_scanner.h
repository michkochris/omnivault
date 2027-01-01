/******************************************************************************
- Filename:    utility_preproc_scanner.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Clean-Room ANSI C89 Preprocessor Scanner (Translation
               Phases 1-3: trigraphs, backslash-newline splicing, comment-to-
               space replacement, and C89 pp-token lexing).
               Pure ANSI C89, zero external libs, zero <ctype.h>, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef ARCH_UTILS_UTILITY_PREPROC_SCANNER_H
#define ARCH_UTILS_UTILITY_PREPROC_SCANNER_H

#include "utility_portable.h"
#include "utility_defensive.h"
#include "utility_slice.h"
#include "utility_arena.h"
#include "utility_interner.h"
#include "utility_diagnostic.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Preprocessor feature flags */
#define CCC_PP_FLAG_NONE              ((utility_u32_t)0U)
#define CCC_PP_FLAG_TRIGRAPHS         ((utility_u32_t)(1U << 0))
#define CCC_PP_FLAG_C99_LINE_COMMENTS ((utility_u32_t)(1U << 1))
#define CCC_PP_FLAG_PEDANTIC_EOF_NL   ((utility_u32_t)(1U << 2))

/* Token flags */
#define CCC_PP_TOK_FLAG_NONE      ((utility_u32_t)0U)
#define CCC_PP_TOK_FLAG_BOL       ((utility_u32_t)(1U << 0)) /* First non-ws token on line */
#define CCC_PP_TOK_FLAG_HAS_SPACE ((utility_u32_t)(1U << 1)) /* Preceded by ws/comment */
#define CCC_PP_TOK_FLAG_BLUE      ((utility_u32_t)(1U << 2)) /* Painted blue (no-expand) */
#define CCC_PP_TOK_FLAG_PLACEMKR  ((utility_u32_t)(1U << 3)) /* Empty paste placemarker */

/* Exact C89 Translation Phase 3 pp-token kinds */
typedef enum {
    PP_TOK_EOF = 0,
    PP_TOK_NEWLINE = 1,
    PP_TOK_HEADER_NAME = 2,
    PP_TOK_IDENT = 3,
    PP_TOK_PP_NUMBER = 4,
    PP_TOK_CHAR_CONST = 5,
    PP_TOK_STR_LIT = 6,
    PP_TOK_PUNCT = 7,
    PP_TOK_OTHER = 8
} ccc_pp_tok_kind_t;

/* Arena-allocated Prosser hide-set node (immutable linked list of interned macro IDs) */
typedef struct ccc_pp_hideset_node_s {
    utility_sym_id_t              macro_id;
    struct ccc_pp_hideset_node_s *next;
} ccc_pp_hideset_node_t;

/* Preprocessor token record */
typedef struct {
    ccc_pp_tok_kind_t      kind;
    utility_u32_t          flags;
    utility_slice_t        text;
    utility_sym_id_t       sym_id;     /* Interned ID for IDENT (else UTILITY_SYM_INVALID) */
    utility_sym_id_t       file_id;    /* Logical file ID */
    utility_u32_t          line;       /* Logical 1-based line */
    utility_u32_t          col;        /* Logical 1-based column */
    ccc_pp_hideset_node_t *hideset;    /* Prosser hide-set */
} ccc_pp_tok_t;

/* Growable arena/heap-backed token vector */
typedef struct {
    ccc_pp_tok_t *items;
    size_t        count;
    size_t        cap;
} ccc_pp_tokvec_t;

/* ASCII-only character predicates (zero <ctype.h> locale leakage) */
int ccc_pp_is_alpha(unsigned char c);
int ccc_pp_is_digit(unsigned char c);
int ccc_pp_is_xdigit(unsigned char c);
int ccc_pp_is_odigit(unsigned char c);
int ccc_pp_is_ident_start(unsigned char c);
int ccc_pp_is_ident_cont(unsigned char c);
int ccc_pp_is_hspace(unsigned char c);

/* Token vector lifecycle (uses utility_secure_malloc/realloc; call destroy when done) */
void            ccc_pp_tokvec_init(ccc_pp_tokvec_t *v);
void            ccc_pp_tokvec_destroy(ccc_pp_tokvec_t *v);
void            ccc_pp_tokvec_clear(ccc_pp_tokvec_t *v);
utility_error_t ccc_pp_tokvec_push(ccc_pp_tokvec_t *v, const ccc_pp_tok_t *tok);
utility_error_t ccc_pp_tokvec_reserve(ccc_pp_tokvec_t *v, size_t need);

/*
 * Run C89 Translation Phases 1-3 on `src`, appending pp-tokens (ending with
 * PP_TOK_EOF) into `out_tokens`.
 * - Physical source text normalized into `arena` (trigraphs + line splicing).
 * - Line map preserved so every token has exact 1-based physical line/col.
 * - `header_mode_hint`: if non-zero, allow lexing a single <...> or "..."
 *   header-name directly (used for computed #include re-lexing).
 */
utility_error_t ccc_pp_scan_source(
    utility_arena_t *arena,
    utility_intern_t *intern,
    utility_diag_bag_t *diag,
    utility_sym_id_t file_id,
    utility_slice_t src,
    utility_u32_t flags,
    int header_mode_hint,
    ccc_pp_tokvec_t *out_tokens
);

/*
 * Re-lex a single pasted token spelling (from `##`) and verify it forms
 * strictly ONE valid non-EOF, non-NEWLINE pp-token with no trailing junk.
 */
utility_error_t ccc_pp_lex_single_pasted(
    utility_arena_t *arena,
    utility_intern_t *intern,
    utility_slice_t pasted_text,
    utility_u32_t flags,
    ccc_pp_tok_t *out_tok
);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_UTILS_UTILITY_PREPROC_SCANNER_H */
