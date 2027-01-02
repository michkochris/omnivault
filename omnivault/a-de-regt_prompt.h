/******************************************************************************
 * Filename:    a-de-regt_prompt.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 4 — `a-de-regt prompt`: raw termios line editor,
 *              live-colored input buffer, history ring, and scroll-safe
 *              \033[s/\033[u/\033[J TAB completion dropdown.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef A_DE_REGT_PROMPT_H
#define A_DE_REGT_PROMPT_H

#include "a-de-regt_tty.h"
#include "a-de-regt_stream.h"
#include "utility_arena.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ADR_PROMPT_MAX_LINE  1024U
#define ADR_PROMPT_MAX_CANDS 32U
#define ADR_PROMPT_MAX_HIST  64U

typedef struct {
    utility_slice_t items[ADR_PROMPT_MAX_CANDS];
    size_t          count;
    size_t          selected;
    int             open;
    int             viewport_reserved;
} adr_prompt_menu_t;

typedef struct {
    const char  *ps1;
    unsigned int history_cap;
    int          use_color;
    int          demo_mode;
} adr_prompt_cfg_t;

size_t adr_prompt_complete(const char *prefix,
                           const char *const *vocab,
                           size_t vocab_count,
                           utility_arena_t *arena,
                           adr_prompt_menu_t *menu);

void adr_prompt_render_line(FILE *out,
                            int is_tty,
                            int use_color,
                            const char *ps1,
                            const char *line,
                            size_t line_len);

/* Reserves viewport lines BEFORE \033[s / \033[u / \033[J */
void adr_prompt_render_dropdown(FILE *out,
                                int is_tty,
                                int use_color,
                                adr_prompt_menu_t *menu);

void adr_prompt_clear_dropdown(FILE *out,
                               int is_tty,
                               adr_prompt_menu_t *menu);

int  adr_prompt_run(const adr_prompt_cfg_t *cfg);

#ifdef __cplusplus
}
#endif

#endif /* A_DE_REGT_PROMPT_H */
