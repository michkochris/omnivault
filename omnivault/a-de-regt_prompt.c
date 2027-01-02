/******************************************************************************
 * Filename:    a-de-regt_prompt.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 4 — `a-de-regt prompt`: raw termios line editor,
 *              live-colored input buffer, history ring, and scroll-safe
 *              \033[s/\033[u/\033[J TAB completion dropdown.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "a-de-regt_prompt.h"

static const char *const g_adr_vocab[] = {
    "clear", "echo", "exit", "help", "history",
    "prompt", "quit", "scan", "stream", "wrap", "xray"
};

static size_t adr_word_start(const char *line, size_t len) {
    size_t i = len;
    while (i > 0U) {
        if (line[i - 1U] == ' ' || line[i - 1U] == '\t') return i;
        --i;
    }
    return 0U;
}

size_t adr_prompt_complete(const char *prefix,
                           const char *const *vocab,
                           size_t vocab_count,
                           utility_arena_t *arena,
                           adr_prompt_menu_t *menu) {
    size_t plen;
    size_t i;

    if (prefix == NULL || vocab == NULL || arena == NULL || menu == NULL) return 0U;
    menu->count    = 0U;
    menu->selected = 0U;
    plen           = strlen(prefix);

    for (i = 0U; i < vocab_count && menu->count < ADR_PROMPT_MAX_CANDS; ++i) {
        size_t vlen = strlen(vocab[i]);
        if (vlen >= plen && memcmp(vocab[i], prefix, plen) == 0) {
            utility_slice_t src, dup;
            src.data = vocab[i];
            src.len  = vlen;
            if (utility_arena_dup_slice(arena, src, &dup) == UTILITY_SUCCESS) {
                menu->items[menu->count++] = dup;
            }
        }
    }
    return menu->count;
}

void adr_prompt_render_line(FILE *out,
                            int is_tty,
                            int use_color,
                            const char *ps1,
                            const char *line,
                            size_t line_len) {
    const adr_palette_t *pal = adr_palette_get(use_color);
    adr_stream_t st;
    utility_slice_t sl;

    if (out == NULL) return;
    if (is_tty) fputs("\r\033[2K", out);

    fprintf(out, "%s%s%s", pal->cyan, ps1 ? ps1 : "a-de-regt$ ", pal->reset);
    if (line != NULL && line_len > 0U) {
        adr_stream_init(&st, ADR_LANG_SH, use_color, 0);
        sl.data = line;
        sl.len  = line_len;
        adr_stream_colorize_chunk(&st, out, sl);
    }
    fflush(out);
}

void adr_prompt_render_dropdown(FILE *out,
                                int is_tty,
                                int use_color,
                                adr_prompt_menu_t *menu) {
    const adr_palette_t *pal = adr_palette_get(use_color);
    size_t i, limit;

    if (out == NULL || menu == NULL || menu->count == 0U) return;

    if (!menu->viewport_reserved) {
        adr_tty_reserve_viewport(out, is_tty, 2U);
        menu->viewport_reserved = 1;
    }

    if (is_tty) fputs("\033[s\n\033[J", out);
    else fputc('\n', out);

    limit = (menu->count > 12U) ? 12U : menu->count;
    for (i = 0U; i < limit; ++i) {
        if (i == menu->selected) {
            fprintf(out, " %s%s", use_color ? "\033[7m" : "[", pal->cyan);
            (void)fwrite(menu->items[i].data, 1U, menu->items[i].len, out);
            fprintf(out, "%s%s ", pal->reset, use_color ? "" : "]");
        } else {
            fprintf(out, " %s", pal->white);
            (void)fwrite(menu->items[i].data, 1U, menu->items[i].len, out);
            fprintf(out, "%s ", pal->reset);
        }
    }
    if (menu->count > limit) {
        fprintf(out, " (+%lu more)", (unsigned long)(menu->count - limit));
    }
    if (is_tty) fputs("\033[u", out);
    menu->open = 1;
    fflush(out);
}

void adr_prompt_clear_dropdown(FILE *out, int is_tty, adr_prompt_menu_t *menu) {
    if (out == NULL || menu == NULL || !menu->open) return;
    if (is_tty) fputs("\033[s\n\033[J\033[u", out);
    menu->open = 0;
    fflush(out);
}

int adr_prompt_run(const adr_prompt_cfg_t *cfg) {
    const char *ps1;
    int use_color;
    int is_tty;
    adr_raw_guard_t raw_guard;
    adr_sig_guard_t sig_guard;
    utility_arena_t arena;
    adr_prompt_menu_t menu;
    char line[ADR_PROMPT_MAX_LINE];
    size_t line_len = 0U;
    char hist[ADR_PROMPT_MAX_HIST][256];
    size_t hist_count = 0U;
    size_t hist_cap;
    size_t hist_idx = 0U;
    size_t vocab_n = sizeof(g_adr_vocab) / sizeof(g_adr_vocab[0]);

    if (cfg == NULL) return 1;
    ps1       = (cfg->ps1 && cfg->ps1[0] != '\0') ? cfg->ps1 : "a-de-regt$ ";
    use_color = cfg->use_color;
    is_tty    = isatty(STDOUT_FILENO) ? 1 : 0;
    hist_cap  = (cfg->history_cap > 0U && cfg->history_cap <= ADR_PROMPT_MAX_HIST)
                    ? (size_t)cfg->history_cap : 32U;

    memset(&raw_guard, 0, sizeof(raw_guard));
    memset(&sig_guard, 0, sizeof(sig_guard));
    memset(&menu, 0, sizeof(menu));
    line[0] = '\0';

    if (utility_arena_init_heap(&arena, 8192U, 512U * 1024U) != UTILITY_SUCCESS) {
        return 1;
    }

    if (cfg->demo_mode || !isatty(STDIN_FILENO)) {
        adr_prompt_render_line(stdout, is_tty, use_color, ps1, "s", 1U);
        fputc('\n', stdout);
        (void)adr_prompt_complete("s", g_adr_vocab, vocab_n, &arena, &menu);
        adr_prompt_render_dropdown(stdout, is_tty, use_color, &menu);
        fputc('\n', stdout);
        utility_arena_destroy(&arena);
        return 0;
    }

    (void)adr_tty_signals_install(&sig_guard);
    if (adr_raw_enter(&raw_guard, STDIN_FILENO) != 0) {
        adr_tty_signals_restore(&sig_guard);
        utility_arena_destroy(&arena);
        return 1;
    }

    adr_prompt_render_line(stdout, is_tty, use_color, ps1, line, line_len);

    for (;;) {
        adr_key_event_t ev;
        int rc = adr_tty_read_key(STDIN_FILENO, 200, &ev);
        if (rc < 0) break;
        if (rc == 0) continue;

        if (ev.kind == ADR_KEY_EOF || ev.kind == ADR_KEY_CTRL_D) {
            if (line_len == 0U) {
                adr_prompt_clear_dropdown(stdout, is_tty, &menu);
                fputc('\n', stdout);
                break;
            }
            continue;
        }
        if (ev.kind == ADR_KEY_CTRL_C) {
            adr_prompt_clear_dropdown(stdout, is_tty, &menu);
            line_len = 0U; line[0] = '\0'; menu.viewport_reserved = 0;
            fputs("^C\n", stdout);
            adr_prompt_render_line(stdout, is_tty, use_color, ps1, line, line_len);
            continue;
        }
        if (ev.kind == ADR_KEY_CTRL_L) {
            if (is_tty) fputs("\033[2J\033[H", stdout);
            menu.viewport_reserved = 0;
            adr_prompt_render_line(stdout, is_tty, use_color, ps1, line, line_len);
            continue;
        }
        if (ev.kind == ADR_KEY_CTRL_U) {
            adr_prompt_clear_dropdown(stdout, is_tty, &menu);
            line_len = 0U; line[0] = '\0';
            adr_prompt_render_line(stdout, is_tty, use_color, ps1, line, line_len);
            continue;
        }
        if (ev.kind == ADR_KEY_BACKSPACE) {
            if (line_len > 0U) line[--line_len] = '\0';
            adr_prompt_clear_dropdown(stdout, is_tty, &menu);
            adr_prompt_render_line(stdout, is_tty, use_color, ps1, line, line_len);
            continue;
        }
        if (ev.kind == ADR_KEY_TAB) {
            if (menu.open && menu.count > 0U) {
                menu.selected = (menu.selected + 1U) % menu.count;
                adr_prompt_render_dropdown(stdout, is_tty, use_color, &menu);
            } else {
                size_t ws = adr_word_start(line, line_len);
                utility_arena_reset(&arena);
                (void)adr_prompt_complete(line + ws, g_adr_vocab, vocab_n, &arena, &menu);
                if (menu.count == 1U) {
                    size_t clen = menu.items[0].len;
                    if (ws + clen + 2U < sizeof(line)) {
                        memcpy(line + ws, menu.items[0].data, clen);
                        line[ws + clen] = ' ';
                        line[ws + clen + 1U] = '\0';
                        line_len = ws + clen + 1U;
                    }
                    adr_prompt_render_line(stdout, is_tty, use_color, ps1, line, line_len);
                } else if (menu.count > 1U) {
                    adr_prompt_render_dropdown(stdout, is_tty, use_color, &menu);
                }
            }
            continue;
        }
        if (ev.kind == ADR_KEY_UP) {
            if (menu.open && menu.count > 0U) {
                menu.selected = (menu.selected + menu.count - 1U) % menu.count;
                adr_prompt_render_dropdown(stdout, is_tty, use_color, &menu);
            } else if (hist_count > 0U && hist_idx > 0U) {
                hist_idx--;
                (void)snprintf(line, sizeof(line), "%s", hist[hist_idx]);
                line_len = strlen(line);
                adr_prompt_render_line(stdout, is_tty, use_color, ps1, line, line_len);
            }
            continue;
        }
        if (ev.kind == ADR_KEY_DOWN) {
            if (menu.open && menu.count > 0U) {
                menu.selected = (menu.selected + 1U) % menu.count;
                adr_prompt_render_dropdown(stdout, is_tty, use_color, &menu);
            } else if (hist_idx + 1U < hist_count) {
                hist_idx++;
                (void)snprintf(line, sizeof(line), "%s", hist[hist_idx]);
                line_len = strlen(line);
                adr_prompt_render_line(stdout, is_tty, use_color, ps1, line, line_len);
            } else {
                hist_idx = hist_count;
                line_len = 0U; line[0] = '\0';
                adr_prompt_render_line(stdout, is_tty, use_color, ps1, line, line_len);
            }
            continue;
        }
        if (ev.kind == ADR_KEY_RIGHT && menu.open && menu.count > 0U) {
            menu.selected = (menu.selected + 1U) % menu.count;
            adr_prompt_render_dropdown(stdout, is_tty, use_color, &menu);
            continue;
        }
        if (ev.kind == ADR_KEY_LEFT && menu.open && menu.count > 0U) {
            menu.selected = (menu.selected + menu.count - 1U) % menu.count;
            adr_prompt_render_dropdown(stdout, is_tty, use_color, &menu);
            continue;
        }
        if (ev.kind == ADR_KEY_ESC) {
            adr_prompt_clear_dropdown(stdout, is_tty, &menu);
            continue;
        }
        if (ev.kind == ADR_KEY_ENTER) {
            if (menu.open && menu.count > 0U) {
                size_t ws = adr_word_start(line, line_len);
                size_t clen = menu.items[menu.selected].len;
                if (ws + clen + 1U < sizeof(line)) {
                    memcpy(line + ws, menu.items[menu.selected].data, clen);
                    line[ws + clen] = '\0';
                    line_len = ws + clen;
                }
                adr_prompt_clear_dropdown(stdout, is_tty, &menu);
                adr_prompt_render_line(stdout, is_tty, use_color, ps1, line, line_len);
                continue;
            }
            adr_prompt_clear_dropdown(stdout, is_tty, &menu);
            fputc('\n', stdout);
            if (line_len > 0U) {
                if (hist_count < hist_cap) {
                    (void)snprintf(hist[hist_count++], sizeof(hist[0]), "%s", line);
                } else {
                    memmove(hist[0], hist[1], (hist_cap - 1U) * sizeof(hist[0]));
                    (void)snprintf(hist[hist_cap - 1U], sizeof(hist[0]), "%s", line);
                }
                hist_idx = hist_count;
                if (strcmp(line, "exit") == 0 || strcmp(line, "quit") == 0) {
                    break;
                }
                if (strcmp(line, "help") == 0) {
                    fputs("  commands: help | history | echo <msg> | clear | exit\n", stdout);
                } else if (strcmp(line, "history") == 0) {
                    size_t hi;
                    for (hi = 0U; hi < hist_count; ++hi) {
                        printf("  %lu  %s\n", (unsigned long)(hi + 1U), hist[hi]);
                    }
                } else if (strncmp(line, "echo ", 5U) == 0) {
                    printf("  %s\n", line + 5U);
                } else {
                    printf("  [a-de-regt] %s\n", line);
                }
            }
            line_len = 0U; line[0] = '\0'; menu.viewport_reserved = 0;
            adr_prompt_render_line(stdout, is_tty, use_color, ps1, line, line_len);
            continue;
        }
        if (ev.kind == ADR_KEY_CHAR && line_len + 1U < sizeof(line)) {
            adr_prompt_clear_dropdown(stdout, is_tty, &menu);
            line[line_len++] = (char)ev.ch;
            line[line_len]   = '\0';
            adr_prompt_render_line(stdout, is_tty, use_color, ps1, line, line_len);
        }
    }

    adr_raw_leave(&raw_guard);
    adr_tty_signals_restore(&sig_guard);
    utility_arena_destroy(&arena);
    return 0;
}
