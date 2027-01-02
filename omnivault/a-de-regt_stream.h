/******************************************************************************
 * Filename:    a-de-regt_stream.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 3 — Zero-PTY File & Live `stdin` Stream Colorizer
 *              supporting `.c`, `.h`, `.pl`, `.pm`, `.lua`, `.sh`, `diff`,
 *              `log`, `tokens`, and `--strip-ansi`.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef A_DE_REGT_STREAM_H
#define A_DE_REGT_STREAM_H

#include "a-de-regt_color.h"
#include "a-de-regt_overkill.h"
#include "a-de-regt_lexer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    adr_lang_id_t lang;
    int           use_color;
    int           strip_ansi;
    unsigned long lines_processed;
} adr_stream_t;

void adr_stream_init(adr_stream_t *st, adr_lang_id_t lang, int use_color, int strip_ansi);

/* Colorize a single chunk or line (safe for partial non-newline PTY prompts) */
void adr_stream_colorize_chunk(adr_stream_t *st, FILE *out, utility_slice_t chunk);

/* Stream entire FILE* (`in` may be stdin or a static source file) to `out` */
int  adr_stream_run_file(adr_stream_t *st, FILE *in, FILE *out);

/* High-level file-or-stdin runner with extension + shebang auto-detection */
int  adr_stream_path(const char *path, adr_lang_id_t lang, int use_color, int strip_ansi, FILE *out);

#ifdef __cplusplus
}
#endif

#endif /* A_DE_REGT_STREAM_H */
