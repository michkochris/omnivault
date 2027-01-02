/******************************************************************************
 * Filename:    a-de-regt_lexer.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Co-Equal Layer 0 `a-de-regt` Language-Aware Structural Lexer
 *              (preserves frozen 72-byte utility_token_t ABI via utility_lexer.h).
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef A_DE_REGT_LEXER_H
#define A_DE_REGT_LEXER_H

#include "utility_lexer.h"
#include "a-de-regt_overkill.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Build a Layer 0 utility_lexer_cfg_t tuned for the given `a-de-regt` language */
utility_lexer_cfg_t adr_lexer_cfg_for_lang(adr_lang_id_t lang, int preserve_ws);

/* Initialize `lex` over `src` using the language profile from `a-de-regt_overkill` */
utility_error_t adr_lexer_init(utility_lexer_t *lex,
                               utility_slice_t src,
                               adr_lang_id_t lang,
                               int preserve_ws);

#ifdef __cplusplus
}
#endif

#endif /* A_DE_REGT_LEXER_H */
