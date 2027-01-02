/******************************************************************************
 * Filename:    a-de-regt_pty.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 4 — `a-de-regt wrap`: pure-POSIX PTY wrapper (zero -lutil,
 *              zero ncurses) + `--pipe` mode keeping stdout/stderr separate +
 *              15ms partial-line flush + Layer 0 Pike-VM `expect` automation.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "a-de-regt_pty.h"
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/wait.h>

typedef struct {
    utility_regex_t     re;
    utility_regex_ctx_t ctx;
    const char         *send_text;
    int                 once;
    int                 fired;
} adr_pty_comp_rule_t;

void adr_pty_cfg_init(adr_pty_cfg_t *cfg, int use_color) {
    if (cfg == NULL) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->lang       = ADR_LANG_LOG;
    cfg->use_color  = use_color;
    cfg->init_rows  = 24U;
    cfg->init_cols  = 80U;
}

int adr_pty_cfg_add_rule(adr_pty_cfg_t *cfg, const char *pattern, const char *send_text, int once) {
    if (cfg == NULL || pattern == NULL || send_text == NULL) return -1;
    if (cfg->rule_count >= ADR_PTY_MAX_RULES) return -1;
    cfg->rules[cfg->rule_count].pattern   = pattern;
    cfg->rules[cfg->rule_count].send_text = send_text;
    cfg->rules[cfg->rule_count].once      = once;
    cfg->rule_count++;
    return 0;
}

static size_t adr_unescape(const char *src, char *dst, size_t cap) {
    size_t i = 0U, out = 0U;
    while (src[i] != '\0' && out + 1U < cap) {
        if (src[i] == '\\' && src[i + 1U] != '\0') {
            char nxt = src[i + 1U];
            if (nxt == 'n')       { dst[out++] = '\n'; i += 2U; continue; }
            else if (nxt == 'r')  { dst[out++] = '\r'; i += 2U; continue; }
            else if (nxt == 't')  { dst[out++] = '\t'; i += 2U; continue; }
            else if (nxt == 'x' && src[i + 2U] == '0' && src[i + 3U] == '4') {
                dst[out++] = 4; i += 4U; continue;
            } else if (nxt == '\\') { dst[out++] = '\\'; i += 2U; continue; }
        }
        dst[out++] = src[i++];
    }
    dst[out] = '\0';
    return out;
}

static void adr_eval_expect(adr_pty_comp_rule_t *rules,
                            size_t rule_count,
                            int write_fd,
                            char *pbuf,
                            size_t *plen,
                            unsigned long *triggered) {
    utility_slice_t sl;
    size_t i;

    if (rule_count == 0U || *plen == 0U || write_fd < 0) return;
    sl.data = pbuf;
    sl.len  = *plen;

    for (i = 0U; i < rule_count; ++i) {
        int matched = 0;
        if (rules[i].once && rules[i].fired) continue;
        if (utility_regex_search(&rules[i].re, &rules[i].ctx, sl, 0U, &matched, NULL, NULL) == UTILITY_SUCCESS &&
            matched) {
            char expanded[1024];
            size_t elen = adr_unescape(rules[i].send_text, expanded, sizeof(expanded));
            (void)adr_tty_write_all(write_fd, expanded, elen);
            rules[i].fired = 1;
            (*triggered)++;
            *plen   = 0U;
            pbuf[0] = '\0';
            break;
        }
    }
}

static int adr_pty_run_pipes(const adr_pty_cfg_t *cfg,
                             char *const argv[],
                             FILE *out,
                             FILE *err_out,
                             FILE *log_fp,
                             adr_pty_result_t *res) {
    int p_out[2];
    int p_err[2];
    pid_t pid;
    adr_stream_t st_out;
    adr_stream_t st_err;
    int open_out = 1;
    int open_err = 1;
    int status = 0;

    if (pipe(p_out) != 0) return -1;
    if (pipe(p_err) != 0) { close(p_out[0]); close(p_out[1]); return -1; }

    pid = fork();
    if (pid < 0) {
        close(p_out[0]); close(p_out[1]); close(p_err[0]); close(p_err[1]);
        return -1;
    }
    if (pid == 0) {
        close(p_out[0]); close(p_err[0]);
        (void)dup2(p_out[1], STDOUT_FILENO);
        (void)dup2(p_err[1], STDERR_FILENO);
        close(p_out[1]); close(p_err[1]);
        execvp(argv[0], argv);
        _exit(127);
    }

    close(p_out[1]);
    close(p_err[1]);
    adr_stream_init(&st_out, cfg->lang, (cfg->use_color && !cfg->raw_mode) ? 1 : 0, 0);
    adr_stream_init(&st_err, cfg->lang, (cfg->use_color && !cfg->raw_mode) ? 1 : 0, 0);

    while (open_out || open_err) {
        struct pollfd pfds[2];
        int pr;
        pfds[0].fd = open_out ? p_out[0] : -1; pfds[0].events = POLLIN; pfds[0].revents = 0;
        pfds[1].fd = open_err ? p_err[0] : -1; pfds[1].events = POLLIN; pfds[1].revents = 0;

        pr = poll(pfds, 2, 15);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (open_out && (pfds[0].revents & (POLLIN | POLLHUP)) != 0) {
            char buf[2048];
            ssize_t n = read(p_out[0], buf, sizeof(buf));
            if (n > 0) {
                utility_slice_t sl;
                sl.data = buf; sl.len = (size_t)n;
                res->bytes_stdout += (unsigned long)n;
                if (log_fp) (void)fwrite(buf, 1U, (size_t)n, log_fp);
                adr_stream_colorize_chunk(&st_out, out, sl);
                fflush(out);
            } else {
                close(p_out[0]);
                open_out = 0;
            }
        }
        if (open_err && (pfds[1].revents & (POLLIN | POLLHUP)) != 0) {
            char buf[2048];
            ssize_t n = read(p_err[0], buf, sizeof(buf));
            if (n > 0) {
                utility_slice_t sl;
                sl.data = buf; sl.len = (size_t)n;
                res->bytes_stderr += (unsigned long)n;
                if (log_fp) (void)fwrite(buf, 1U, (size_t)n, log_fp);
                adr_stream_colorize_chunk(&st_err, err_out ? err_out : stderr, sl);
                fflush(err_out ? err_out : stderr);
            } else {
                close(p_err[0]);
                open_err = 0;
            }
        }
    }

    if (open_out) close(p_out[0]);
    if (open_err) close(p_err[0]);
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (WIFEXITED(status)) res->child_exit_code = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) res->child_exit_code = 128 + WTERMSIG(status);
    return 0;
}

int adr_pty_run(const adr_pty_cfg_t *cfg,
                char *const argv[],
                FILE *out,
                FILE *err_out,
                adr_pty_result_t *result) {
    adr_pty_result_t local_res;
    FILE *log_fp = NULL;
    int master_fd = -1;
    char *slave_name = NULL;
    pid_t pid = -1;
    adr_sig_guard_t sig_guard;
    adr_raw_guard_t raw_guard;
    int host_stdin_tty = 0;
    adr_stream_t st;
    utility_arena_t rule_arena;
    utility_arena_t scratch_arena;
    int arenas_ready = 0;
    adr_pty_comp_rule_t rules[ADR_PTY_MAX_RULES];
    char prompt_buf[2048];
    size_t prompt_len = 0U;
    size_t i;
    int child_done = 0;
    int child_status = 0;
    int elapsed_ms = 0;

    if (cfg == NULL || argv == NULL || argv[0] == NULL || out == NULL) {
        return -1;
    }

    memset(&local_res, 0, sizeof(local_res));
    memset(&sig_guard, 0, sizeof(sig_guard));
    memset(&raw_guard, 0, sizeof(raw_guard));
    memset(rules, 0, sizeof(rules));
    prompt_buf[0] = '\0';

    if (cfg->log_path != NULL && cfg->log_path[0] != '\0') {
        log_fp = fopen(cfg->log_path, "wb");
    }

    if (cfg->pipe_mode) {
        int prc = adr_pty_run_pipes(cfg, argv, out, err_out, log_fp, &local_res);
        if (log_fp) fclose(log_fp);
        if (result) *result = local_res;
        return prc;
    }

    if (utility_arena_init_heap(&rule_arena, 16384U, 2U * 1024U * 1024U) != UTILITY_SUCCESS) {
        if (log_fp) fclose(log_fp);
        return -1;
    }
    if (utility_arena_init_heap(&scratch_arena, 32768U, 4U * 1024U * 1024U) != UTILITY_SUCCESS) {
        utility_arena_destroy(&rule_arena);
        if (log_fp) fclose(log_fp);
        return -1;
    }
    arenas_ready = 1;

    for (i = 0U; i < cfg->rule_count; ++i) {
        utility_slice_t pat;
        pat.data = cfg->rules[i].pattern;
        pat.len  = strlen(cfg->rules[i].pattern);
        if (utility_regex_compile(&rules[i].re, pat, UTILITY_REGEX_NONE,
                                  &rule_arena, NULL) != UTILITY_SUCCESS) {
            goto fail;
        }
        if (utility_regex_ctx_init(&rules[i].ctx, &rules[i].re, &scratch_arena, 0U) != UTILITY_SUCCESS) {
            goto fail;
        }
        rules[i].send_text = cfg->rules[i].send_text;
        rules[i].once      = cfg->rules[i].once;
        rules[i].fired     = 0;
    }

    adr_stream_init(&st, cfg->lang, (cfg->use_color && !cfg->raw_mode) ? 1 : 0, 0);

    master_fd = posix_openpt(O_RDWR | O_NOCTTY);
    if (master_fd < 0) goto fail;
    if (grantpt(master_fd) != 0 || unlockpt(master_fd) != 0) goto fail;
    slave_name = ptsname(master_fd);
    if (slave_name == NULL) goto fail;

    if (cfg->init_rows > 0U && cfg->init_cols > 0U) {
        (void)adr_tty_set_size(master_fd, cfg->init_rows, cfg->init_cols);
    }

    (void)adr_tty_signals_install(&sig_guard);

    pid = fork();
    if (pid < 0) goto fail;

    if (pid == 0) {
        int slave_fd;
        (void)close(master_fd);
        if (setsid() < 0) _exit(126);
        slave_fd = open(slave_name, O_RDWR);
        if (slave_fd < 0) _exit(126);
#ifdef TIOCSCTTY
        (void)ioctl(slave_fd, TIOCSCTTY, 0);
#endif
        (void)dup2(slave_fd, STDIN_FILENO);
        (void)dup2(slave_fd, STDOUT_FILENO);
        (void)dup2(slave_fd, STDERR_FILENO);
        if (slave_fd > STDERR_FILENO) (void)close(slave_fd);
        if (cfg->use_color && !cfg->raw_mode) {
            (void)setenv("NO_COLOR", "1", 1);
        }
        execvp(argv[0], argv);
        _exit(127);
    }

    host_stdin_tty = (isatty(STDIN_FILENO) && cfg->rule_count == 0U) ? 1 : 0;
    if (host_stdin_tty && adr_raw_enter(&raw_guard, STDIN_FILENO) != 0) {
        host_stdin_tty = 0;
    }

    for (;;) {
        struct pollfd pfds[2];
        nfds_t nfds = 0;
        int pr;
        int poll_ms = 15; /* 15ms partial-line flush tick */

        if (adr_tty_take_winch()) {
            unsigned int r = 24U, c = 80U;
            if (adr_tty_get_size(STDOUT_FILENO, &r, &c) == 0) {
                (void)adr_tty_set_size(master_fd, r, c);
            }
        }
        if (adr_tty_take_sigint()) {
            unsigned char cc = 3U;
            (void)adr_tty_write_all(master_fd, &cc, 1U);
        }
        if (adr_tty_take_sigchld()) {
            if (waitpid(pid, &child_status, WNOHANG) == pid) {
                child_done = 1;
            }
        }

        pfds[nfds].fd = master_fd; pfds[nfds].events = POLLIN; pfds[nfds].revents = 0;
        nfds++;
        if (host_stdin_tty) {
            pfds[nfds].fd = STDIN_FILENO; pfds[nfds].events = POLLIN; pfds[nfds].revents = 0;
            nfds++;
        }

        pr = poll(pfds, nfds, poll_ms);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0) {
            if (cfg->rule_count > 0U && prompt_len > 0U) {
                adr_eval_expect(rules, cfg->rule_count, master_fd,
                                prompt_buf, &prompt_len, &local_res.rules_triggered);
            }
            if (child_done) break;
            if (cfg->timeout_ms > 0) {
                elapsed_ms += poll_ms;
                if (elapsed_ms >= cfg->timeout_ms) {
                    local_res.timed_out = 1;
                    (void)kill(pid, SIGTERM);
                    break;
                }
            }
            continue;
        }

        if ((pfds[0].revents & (POLLIN | POLLHUP)) != 0) {
            char buf[2048];
            ssize_t n = read(master_fd, buf, sizeof(buf));
            if (n > 0) {
                utility_slice_t sl;
                size_t k;

                local_res.bytes_stdout += (unsigned long)n;
                if (log_fp) (void)fwrite(buf, 1U, (size_t)n, log_fp);
                sl.data = buf; sl.len = (size_t)n;
                if (cfg->raw_mode) {
                    (void)fwrite(buf, 1U, (size_t)n, out);
                } else {
                    adr_stream_colorize_chunk(&st, out, sl);
                }
                fflush(out);

                if (cfg->rule_count > 0U) {
                    for (k = 0U; k < (size_t)n; ++k) {
                        if (buf[k] == '\n') {
                            adr_eval_expect(rules, cfg->rule_count, master_fd,
                                            prompt_buf, &prompt_len, &local_res.rules_triggered);
                            prompt_len = 0U;
                            prompt_buf[0] = '\0';
                        } else {
                            if (prompt_len + 1U >= sizeof(prompt_buf)) {
                                memmove(prompt_buf, prompt_buf + 512U, prompt_len - 512U);
                                prompt_len -= 512U;
                            }
                            prompt_buf[prompt_len++] = buf[k];
                            prompt_buf[prompt_len]   = '\0';
                        }
                    }
                    adr_eval_expect(rules, cfg->rule_count, master_fd,
                                    prompt_buf, &prompt_len, &local_res.rules_triggered);
                }
            } else {
                break;
            }
        }

        if (host_stdin_tty && nfds > 1 && (pfds[1].revents & POLLIN) != 0) {
            char inbuf[256];
            ssize_t rn = read(STDIN_FILENO, inbuf, sizeof(inbuf));
            if (rn > 0) {
                (void)adr_tty_write_all(master_fd, inbuf, (size_t)rn);
            } else if (rn == 0) {
                host_stdin_tty = 0;
            }
        }
    }

    adr_raw_leave(&raw_guard);
    adr_tty_signals_restore(&sig_guard);
    if (master_fd >= 0) (void)close(master_fd);
    if (!child_done && pid > 0) {
        while (waitpid(pid, &child_status, 0) < 0 && errno == EINTR) {}
    }
    if (WIFEXITED(child_status)) local_res.child_exit_code = WEXITSTATUS(child_status);
    else if (WIFSIGNALED(child_status)) local_res.child_exit_code = 128 + WTERMSIG(child_status);

    if (arenas_ready) {
        utility_arena_destroy(&scratch_arena);
        utility_arena_destroy(&rule_arena);
    }
    if (log_fp) fclose(log_fp);
    if (result) *result = local_res;
    return 0;

fail:
    adr_raw_leave(&raw_guard);
    adr_tty_signals_restore(&sig_guard);
    if (master_fd >= 0) (void)close(master_fd);
    if (arenas_ready) {
        utility_arena_destroy(&scratch_arena);
        utility_arena_destroy(&rule_arena);
    }
    if (log_fp) fclose(log_fp);
    return -1;
}
