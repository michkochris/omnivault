/******************************************************************************
 * Filename:    a-de-regt_overkill.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Compiled-in `static const` C89 language, extension, shebang,
 *              delimiter-pair, and Perl quote-like tables with optional single
 *              master `utility_config` key=value override.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef A_DE_REGT_OVERKILL_H
#define A_DE_REGT_OVERKILL_H

#include "utility_portable.h"
#include "utility_slice.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ADR_LANG_AUTO   = 0,
    ADR_LANG_C89    = 1,
    ADR_LANG_PERL   = 2,
    ADR_LANG_LUA    = 3,
    ADR_LANG_SH     = 4,
    ADR_LANG_REGEX  = 5,
    ADR_LANG_DIFF   = 6,
    ADR_LANG_LOG    = 7,
    ADR_LANG_TOKENS = 8
} adr_lang_id_t;

typedef struct {
    utility_u32_t warn_mask;
    utility_u32_t werror_mask;
    int           color_mode; /* 0=auto, 1=always, -1=never */
    int           loaded_override;
} adr_overkill_cfg_t;

/* Initialize defaults from compiled-in C89 tables (zero disk I/O required) */
void adr_overkill_cfg_init(adr_overkill_cfg_t *cfg);

/* Optional single master key=value config override (returns 0 on load, -1 if missing) */
int  adr_overkill_load_config(adr_overkill_cfg_t *cfg, const char *path);

/* Language name parsing & auto-detection (extension + shebang) */
adr_lang_id_t adr_overkill_parse_lang(const char *name);
const char   *adr_overkill_lang_name(adr_lang_id_t lang);
adr_lang_id_t adr_overkill_detect_lang(const char *path, utility_slice_t sample);

/* Hard-coded delimiter & Perl quote-like table queries */
char adr_overkill_closing_delim(char open_ch, int *out_is_paired);
int  adr_overkill_is_perl_qop(const char *s, size_t len, int *out_two_part);
int  adr_overkill_is_keyword(adr_lang_id_t lang, utility_slice_t tok);

#ifdef __cplusplus
}
#endif

#endif /* A_DE_REGT_OVERKILL_H */
