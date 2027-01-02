/******************************************************************************
 * Filename:    a-de-regt_pty.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 4 — `a-de-regt wrap`: pure-POSIX PTY wrapper (zero -lutil,
 *              zero ncurses) + `--pipe` mode keeping stdout/stderr separate +
 *              15ms partial-line flush + Layer 0 Pike-VM `expect` automation.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef A_DE_REGT_PTY_H
#define A_DE_REGT_PTY_H

#include "a-de-regt_tty.h"
#include "a-de-regt_stream.h"
#include "a-de-regt_regex.h"
#include "utility_arena.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ADR_PTY_MAX_RULES 16U

typedef struct {
    const char *pattern;
    const char *send_text;
    int         once;
} adr_pty_rule_t;

typedef struct {
    adr_lang_id_t  lang;
    int            use_color;
    int            pipe_mode;   /* 1 -> plain POSIX pipes (stdout/stderr separate) */
    int            raw_mode;    /* 1 -> raw passthrough without re-coloring */
    int            timeout_ms;
    unsigned int   init_rows;
    unsigned int   init_cols;
    const char    *log_path;
    adr_pty_rule_t rules[ADR_PTY_MAX_RULES];
    size_t         rule_count;
} adr_pty_cfg_t;

typedef struct {
    int           child_exit_code;
    unsigned long bytes_stdout;
    unsigned long bytes_stderr;
    unsigned long rules_triggered;
    int           timed_out;
} adr_pty_result_t;

void adr_pty_cfg_init(adr_pty_cfg_t *cfg, int use_color);
int  adr_pty_cfg_add_rule(adr_pty_cfg_t *cfg, const char *pattern, const char *send_text, int once);

/* Execute `argv[0]` under pure-POSIX PTY (or `--pipe` mode) and return 0 on clean run */
int  adr_pty_run(const adr_pty_cfg_t *cfg,
                 char *const argv[],
                 FILE *out,
                 FILE *err_out,
                 adr_pty_result_t *result);

#ifdef __cplusplus
}
#endif

#endif /* A_DE_REGT_PTY_H */
