/******************************************************************************
 * Filename:    a-de-regt_lexer.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Co-Equal Layer 0 `a-de-regt` Language-Aware Structural Lexer
 *              (preserves frozen 72-byte utility_token_t ABI via utility_lexer.h).
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "a-de-regt_lexer.h"

utility_lexer_cfg_t adr_lexer_cfg_for_lang(adr_lang_id_t lang, int preserve_ws) {
    utility_lexer_cfg_t cfg;

    if (lang == ADR_LANG_SH) {
        cfg = utility_lexer_cfg_shell();
    } else if (lang == ADR_LANG_C89) {
        cfg = utility_lexer_cfg_c89();
    } else if (lang == ADR_LANG_PERL) {
        cfg = utility_lexer_cfg_c89();
        cfg.flags &= ~UTILITY_LEX_FLAG_C_COMMENTS;
        cfg.flags |= UTILITY_LEX_FLAG_HASH_COMMENTS;
    } else {
        cfg = utility_lexer_cfg_c89();
        cfg.flags |= UTILITY_LEX_FLAG_HASH_COMMENTS;
    }

    if (preserve_ws) {
        cfg.flags |= UTILITY_LEX_FLAG_EMIT_WS |
                     UTILITY_LEX_FLAG_EMIT_NEWLINE |
                     UTILITY_LEX_FLAG_EMIT_COMMENTS;
    }
    return cfg;
}

utility_error_t adr_lexer_init(utility_lexer_t *lex,
                               utility_slice_t src,
                               adr_lang_id_t lang,
                               int preserve_ws) {
    utility_lexer_cfg_t cfg;
    if (lex == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    cfg = adr_lexer_cfg_for_lang(lang, preserve_ws);
    return utility_lexer_init(lex, src, &cfg, NULL);
}
