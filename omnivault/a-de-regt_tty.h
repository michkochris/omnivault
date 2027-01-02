/******************************************************************************
 * Filename:    a-de-regt_tty.h
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 4 — Pure ANSI C89 POSIX TTY control: raw termios guard,
 *              async-signal-safe SIGWINCH/SIGINT/SIGCHLD flags, CSI key
 *              decoder, TIOCGWINSZ/TIOCSWINSZ, and scroll-safe viewport reserve.
 *              Zero ncurses, zero getenv(), zero <ctype.h>, zero external libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#ifndef A_DE_REGT_TTY_H
#define A_DE_REGT_TTY_H

#include "a-de-regt_color.h"
#include <signal.h>
#include <termios.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ADR_KEY_NONE = 0,
    ADR_KEY_EOF,
    ADR_KEY_CHAR,
    ADR_KEY_ENTER,
    ADR_KEY_TAB,
    ADR_KEY_BACKSPACE,
    ADR_KEY_CTRL_C,
    ADR_KEY_CTRL_D,
    ADR_KEY_CTRL_L,
    ADR_KEY_CTRL_U,
    ADR_KEY_ESC,
    ADR_KEY_UP,
    ADR_KEY_DOWN,
    ADR_KEY_LEFT,
    ADR_KEY_RIGHT,
    ADR_KEY_HOME,
    ADR_KEY_END,
    ADR_KEY_DELETE,
    ADR_KEY_WINCH
} adr_key_kind_t;

typedef struct {
    adr_key_kind_t kind;
    unsigned char  ch;
} adr_key_event_t;

typedef struct {
    int            fd;
    int            active;
    struct termios orig;
} adr_raw_guard_t;

typedef struct {
    struct sigaction prev_winch;
    struct sigaction prev_int;
    struct sigaction prev_chld;
    int              installed;
} adr_sig_guard_t;

int  adr_raw_enter(adr_raw_guard_t *guard, int fd);
void adr_raw_leave(adr_raw_guard_t *guard);

int  adr_tty_signals_install(adr_sig_guard_t *guard);
void adr_tty_signals_restore(adr_sig_guard_t *guard);
int  adr_tty_take_winch(void);
int  adr_tty_take_sigint(void);
int  adr_tty_take_sigchld(void);

int  adr_tty_get_size(int fd, unsigned int *out_rows, unsigned int *out_cols);
int  adr_tty_set_size(int fd, unsigned int rows, unsigned int cols);

/* Scroll-safe viewport reservation BEFORE \033[s / \033[u / \033[J */
void adr_tty_reserve_viewport(FILE *out, int is_tty, unsigned int lines);

int  adr_tty_read_key(int fd, int timeout_ms, adr_key_event_t *out);
int  adr_tty_write_all(int fd, const void *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* A_DE_REGT_TTY_H */
