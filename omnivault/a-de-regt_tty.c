/******************************************************************************
 * Filename:    a-de-regt_tty.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 4 — Pure ANSI C89 POSIX TTY control: raw termios guard,
 *              async-signal-safe SIGWINCH/SIGINT/SIGCHLD flags, CSI key
 *              decoder, TIOCGWINSZ/TIOCSWINSZ, and scroll-safe viewport reserve.
 *              Zero ncurses, zero getenv(), zero <ctype.h>, zero external libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "a-de-regt_tty.h"
#include <poll.h>
#include <sys/ioctl.h>

static volatile sig_atomic_t g_adr_tty_winch  = 0;
static volatile sig_atomic_t g_adr_tty_sigint = 0;
static volatile sig_atomic_t g_adr_tty_chld   = 0;

static void adr_sig_winch(int sig)  { (void)sig; g_adr_tty_winch  = 1; }
static void adr_sig_int(int sig)    { (void)sig; g_adr_tty_sigint = 1; }
static void adr_sig_chld(int sig)   { (void)sig; g_adr_tty_chld   = 1; }

int adr_raw_enter(adr_raw_guard_t *guard, int fd) {
    struct termios raw;

    if (guard == NULL || fd < 0) return -1;
    guard->fd     = fd;
    guard->active = 0;
    if (!isatty(fd)) return -1;
    if (tcgetattr(fd, &guard->orig) != 0) return -1;

    raw = guard->orig;
    raw.c_lflag &= (tcflag_t)(~(ICANON | ECHO));
    raw.c_cc[VMIN]  = 1;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(fd, TCSANOW, &raw) != 0) return -1;

    guard->active = 1;
    return 0;
}

void adr_raw_leave(adr_raw_guard_t *guard) {
    if (guard == NULL || !guard->active) return;
    (void)tcsetattr(guard->fd, TCSANOW, &guard->orig);
    guard->active = 0;
}

int adr_tty_signals_install(adr_sig_guard_t *guard) {
    struct sigaction sa;

    if (guard == NULL) return -1;
    memset(guard, 0, sizeof(*guard));
    g_adr_tty_winch  = 0;
    g_adr_tty_sigint = 0;
    g_adr_tty_chld   = 0;

    memset(&sa, 0, sizeof(sa));
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    sa.sa_handler = adr_sig_winch;
    if (sigaction(SIGWINCH, &sa, &guard->prev_winch) != 0) return -1;

    sa.sa_handler = adr_sig_int;
    if (sigaction(SIGINT, &sa, &guard->prev_int) != 0) {
        (void)sigaction(SIGWINCH, &guard->prev_winch, NULL);
        return -1;
    }

    sa.sa_handler = adr_sig_chld;
    if (sigaction(SIGCHLD, &sa, &guard->prev_chld) != 0) {
        (void)sigaction(SIGINT, &guard->prev_int, NULL);
        (void)sigaction(SIGWINCH, &guard->prev_winch, NULL);
        return -1;
    }

    guard->installed = 1;
    return 0;
}

void adr_tty_signals_restore(adr_sig_guard_t *guard) {
    if (guard == NULL || !guard->installed) return;
    (void)sigaction(SIGCHLD, &guard->prev_chld, NULL);
    (void)sigaction(SIGINT, &guard->prev_int, NULL);
    (void)sigaction(SIGWINCH, &guard->prev_winch, NULL);
    guard->installed = 0;
}

int adr_tty_take_winch(void) {
    if (g_adr_tty_winch) { g_adr_tty_winch = 0; return 1; }
    return 0;
}

int adr_tty_take_sigint(void) {
    if (g_adr_tty_sigint) { g_adr_tty_sigint = 0; return 1; }
    return 0;
}

int adr_tty_take_sigchld(void) {
    if (g_adr_tty_chld) { g_adr_tty_chld = 0; return 1; }
    return 0;
}

int adr_tty_get_size(int fd, unsigned int *out_rows, unsigned int *out_cols) {
    struct winsize ws;
    if (fd < 0) return -1;
    memset(&ws, 0, sizeof(ws));
    if (ioctl(fd, TIOCGWINSZ, &ws) != 0) return -1;
    if (out_rows) *out_rows = (ws.ws_row > 0) ? (unsigned int)ws.ws_row : 24U;
    if (out_cols) *out_cols = (ws.ws_col > 0) ? (unsigned int)ws.ws_col : 80U;
    return 0;
}

int adr_tty_set_size(int fd, unsigned int rows, unsigned int cols) {
    struct winsize ws;
    if (fd < 0 || rows == 0U || cols == 0U) return -1;
    memset(&ws, 0, sizeof(ws));
    ws.ws_row = (unsigned short)rows;
    ws.ws_col = (unsigned short)cols;
    return (ioctl(fd, TIOCSWINSZ, &ws) == 0) ? 0 : -1;
}

void adr_tty_reserve_viewport(FILE *out, int is_tty, unsigned int lines) {
    unsigned int i;
    if (out == NULL || !is_tty || lines == 0U) return;
    for (i = 0U; i < lines; ++i) {
        fputc('\n', out);
    }
    fprintf(out, "\033[%uA", lines);
}

static int adr_poll_byte(int fd, int timeout_ms, unsigned char *b) {
    struct pollfd pfd;
    int pr;
    ssize_t n;

    pfd.fd      = fd;
    pfd.events  = POLLIN;
    pfd.revents = 0;

    pr = poll(&pfd, 1, timeout_ms);
    if (pr < 0) return (errno == EINTR) ? -2 : -1;
    if (pr == 0) return 0;

    n = read(fd, b, 1U);
    if (n == 0) return -3;
    if (n < 0)  return (errno == EINTR) ? -2 : -1;
    return 1;
}

int adr_tty_read_key(int fd, int timeout_ms, adr_key_event_t *out) {
    unsigned char c = 0U;
    unsigned char seq[4];
    int rc;

    if (out == NULL || fd < 0) return -1;
    out->kind = ADR_KEY_NONE;
    out->ch   = 0U;

    if (adr_tty_take_winch())  { out->kind = ADR_KEY_WINCH;  return 1; }
    if (adr_tty_take_sigint()) { out->kind = ADR_KEY_CTRL_C; return 1; }

    rc = adr_poll_byte(fd, timeout_ms, &c);
    if (rc == 0) return 0;
    if (rc == -2) {
        if (adr_tty_take_winch())  { out->kind = ADR_KEY_WINCH;  return 1; }
        if (adr_tty_take_sigint()) { out->kind = ADR_KEY_CTRL_C; return 1; }
        return 0;
    }
    if (rc == -3) { out->kind = ADR_KEY_EOF; return 1; }
    if (rc < 0)   return -1;

    if (c == '\r' || c == '\n') { out->kind = ADR_KEY_ENTER;     return 1; }
    if (c == '\t')              { out->kind = ADR_KEY_TAB;       return 1; }
    if (c == 127U || c == '\b') { out->kind = ADR_KEY_BACKSPACE; return 1; }
    if (c == 3U)                { out->kind = ADR_KEY_CTRL_C;    return 1; }
    if (c == 4U)                { out->kind = ADR_KEY_CTRL_D;    return 1; }
    if (c == 12U)               { out->kind = ADR_KEY_CTRL_L;    return 1; }
    if (c == 21U)               { out->kind = ADR_KEY_CTRL_U;    return 1; }

    if (c == 27U) {
        rc = adr_poll_byte(fd, 25, &seq[0]);
        if (rc != 1) { out->kind = ADR_KEY_ESC; return 1; }
        if (seq[0] == '[') {
            rc = adr_poll_byte(fd, 25, &seq[1]);
            if (rc != 1) { out->kind = ADR_KEY_ESC; return 1; }
            if (seq[1] == 'A') { out->kind = ADR_KEY_UP;    return 1; }
            if (seq[1] == 'B') { out->kind = ADR_KEY_DOWN;  return 1; }
            if (seq[1] == 'C') { out->kind = ADR_KEY_RIGHT; return 1; }
            if (seq[1] == 'D') { out->kind = ADR_KEY_LEFT;  return 1; }
            if (seq[1] == 'H') { out->kind = ADR_KEY_HOME;  return 1; }
            if (seq[1] == 'F') { out->kind = ADR_KEY_END;   return 1; }
            if (seq[1] >= '0' && seq[1] <= '9') {
                rc = adr_poll_byte(fd, 25, &seq[2]);
                if (rc == 1 && seq[2] == '~') {
                    if (seq[1] == '1' || seq[1] == '7') { out->kind = ADR_KEY_HOME;   return 1; }
                    if (seq[1] == '4' || seq[1] == '8') { out->kind = ADR_KEY_END;    return 1; }
                    if (seq[1] == '3')                  { out->kind = ADR_KEY_DELETE; return 1; }
                }
            }
        }
        out->kind = ADR_KEY_ESC;
        return 1;
    }

    if (c >= 32U && c < 127U) {
        out->kind = ADR_KEY_CHAR;
        out->ch   = c;
        return 1;
    }
    return 0;
}

int adr_tty_write_all(int fd, const void *buf, size_t len) {
    const unsigned char *p = (const unsigned char *)buf;
    size_t written = 0U;

    if (fd < 0 || (buf == NULL && len > 0U)) return -1;
    while (written < len) {
        ssize_t n = write(fd, p + written, len - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        written += (size_t)n;
    }
    return 0;
}
