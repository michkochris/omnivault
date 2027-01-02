/******************************************************************************
 * Filename:    a-de-regt_xray.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Phase 3 — Flat Classic-GCC X-Ray Renderer and Semantic IDE
 *              Visualizer + Opt-In Forensic Token Tracer (`-Wtoken`/`--trace`)
 *              for Perl, C89, Lua, and POSIX sh.
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "a-de-regt_xray.h"
#include "a-de-regt_lexer.h"

static void adr_copy_str(char *dst, size_t cap, const char *src) {
    size_t n;
    if (dst == NULL || cap == 0U) return;
    if (src == NULL) { dst[0] = '\0'; return; }
    n = strlen(src);
    if (n >= cap) n = cap - 1U;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* Preview slice up to cap-1 bytes, appending "..." ONLY when actually truncated */
static void adr_preview_slice(char *dst, size_t cap, const char *data, size_t len) {
    size_t i;
    size_t out = 0U;
    if (dst == NULL || cap == 0U) return;
    for (i = 0U; i < len && out + 4U < cap; ++i) {
        unsigned char ch = (unsigned char)data[i];
        if (ch == '\n') {
            if (out + 5U >= cap) break;
            dst[out++] = '\\';
            dst[out++] = 'n';
        } else if (ch == '\r') {
            if (out + 5U >= cap) break;
            dst[out++] = '\\';
            dst[out++] = 'r';
        } else if (ch == '\t') {
            if (out + 5U >= cap) break;
            dst[out++] = '\\';
            dst[out++] = 't';
        } else if (ch < 32U || ch >= 127U) {
            dst[out++] = '?';
        } else {
            dst[out++] = (char)ch;
        }
    }
    if (i < len && out + 3U < cap) {
        dst[out++] = '.';
        dst[out++] = '.';
        dst[out++] = '.';
    }
    dst[out] = '\0';
}

static utility_u32_t adr_count_lines(utility_slice_t src) {
    utility_u32_t lines = 0U;
    size_t i;
    if (src.len == 0U) return 0U;
    lines = 1U;
    for (i = 0U; i < src.len; ++i) {
        if (src.data[i] == '\n' && i + 1U < src.len) {
            lines++;
        }
    }
    return lines;
}

static void adr_xray_emit_footer(FILE *out,
                                 const char *file_label,
                                 const adr_scan_summary_t *sum,
                                 utility_u32_t warn_mask,
                                 int use_color) {
    const adr_palette_t *pal;
    const char *fname;
    const char *status_lbl;
    const char *status_col;
    const char *mode_tag;

    if (out == NULL || sum == NULL) return;
    pal = adr_palette_get(use_color);
    fname = (file_label != NULL && file_label[0] != '\0') ? file_label : "<stdin>";
    status_lbl = (sum->error_count == 0U) ? "ok" : "fail";
    status_col = (sum->error_count == 0U) ? pal->cyan : pal->red;

    if ((warn_mask & ADR_WARN_ALL) == ADR_WARN_ALL) {
        mode_tag = "-Wall";
    } else if ((warn_mask & ADR_WARN_TOKEN) != 0U) {
        mode_tag = "-Wtoken";
    } else if ((warn_mask & ADR_WARN_SEMANTIC) != 0U) {
        mode_tag = "-Wsemantic";
    } else {
        mode_tag = "-Wscan";
    }

    fprintf(out,
            "%s%s:%s %s%s:%s %lu lines, %lu bytes, %lu tokens, %lu regex, %lu pairs; "
            "%lu %s, %lu %s %s[%s]%s\n",
            pal->white, fname, pal->reset,
            status_col, status_lbl, pal->reset,
            (unsigned long)sum->line_count,
            (unsigned long)sum->byte_count,
            (unsigned long)sum->token_count,
            (unsigned long)sum->regex_count,
            (unsigned long)sum->pair_count,
            (unsigned long)sum->warning_count,
            (sum->warning_count == 1U) ? "warning" : "warnings",
            (unsigned long)sum->error_count,
            (sum->error_count == 1U) ? "error" : "errors",
            status_col, mode_tag, pal->reset);
}

static void adr_xray_emit_ok(FILE *out,
                             const char *file_label,
                             utility_slice_t src,
                             utility_u32_t warn_flag,
                             utility_u32_t line,
                             utility_u32_t col,
                             utility_u32_t span_len,
                             const char *msg,
                             const char *note_msg,
                             utility_u32_t prev_line,
                             utility_u32_t prev_col,
                             utility_u32_t note_span_len,
                             int use_color) {
    adr_diag_entry_t e;
    utility_slice_t prev_sl;

    if (out == NULL) return;
    memset(&e, 0, sizeof(e));
    adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
    e.severity  = (utility_u32_t)ADR_SEV_OK;
    e.warn_flag = warn_flag;
    e.line      = line;
    e.col       = col;
    e.span_len  = (span_len > 0U) ? span_len : 1U;
    e.prev_line = prev_line;
    e.prev_col  = prev_col;
    adr_copy_str(e.message, sizeof(e.message), msg);

    prev_sl.data = "";
    prev_sl.len  = 0U;
    if (prev_line > 0U && note_span_len > 0U) {
        prev_sl = adr_diag_extract_line(src, prev_line);
    }

    (void)adr_diag_emit_full(out, &e, adr_diag_extract_line(src, line),
                             note_msg, prev_sl, note_span_len, 0U, use_color);
}

static void adr_xray_emit_sem(FILE *out,
                              const char *file_label,
                              utility_slice_t src,
                              adr_diag_sev_t sev,
                              const char *tag_label,
                              utility_u32_t line,
                              utility_u32_t col,
                              utility_u32_t span_len,
                              const char *msg,
                              const char *note_msg,
                              utility_u32_t prev_line,
                              utility_u32_t prev_col,
                              utility_u32_t note_span_len,
                              int use_color) {
    adr_diag_entry_t e;
    utility_slice_t prev_sl;

    if (out == NULL) return;
    memset(&e, 0, sizeof(e));
    adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
    e.severity  = (utility_u32_t)sev;
    e.warn_flag = ADR_WARN_NONE;
    e.line      = line;
    e.col       = col;
    e.span_len  = (span_len > 0U) ? span_len : 1U;
    e.prev_line = prev_line;
    e.prev_col  = prev_col;
    adr_copy_str(e.message, sizeof(e.message), msg);

    prev_sl.data = "";
    prev_sl.len  = 0U;
    if (prev_line > 0U && note_span_len > 0U) {
        prev_sl = adr_diag_extract_line(src, prev_line);
    }

    (void)adr_diag_emit_semantic(out, &e, tag_label, adr_diag_extract_line(src, line),
                                 note_msg, prev_sl, note_span_len, use_color);
}

int adr_xray_run_pattern(FILE *out,
                         const char *file_label,
                         utility_slice_t pattern,
                         utility_slice_t input,
                         utility_u32_t werror_mask,
                         int use_color) {
    const adr_palette_t *pal = adr_palette_get(use_color);
    adr_precise_result_t pr;
    adr_diag_entry_t e;
    utility_slice_t src_line;
    utility_slice_t empty_sl;
    char note_buf[256];
    int rc;

    empty_sl.data = "";
    empty_sl.len  = 0U;

    if (out == NULL) {
        return 1;
    }

    fprintf(out, "%spattern:%s ", pal->white, pal->reset);
    (void)adr_regex_highlight_pattern(out, pattern, use_color);
    fputc('\n', out);

    rc = adr_precise_match(pattern, input, UTILITY_REGEX_NONE, &pr);
    memset(&e, 0, sizeof(e));
    adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
    e.warn_flag = ADR_WARN_REGEX;

    if (rc != 0) {
        e.severity  = (utility_u32_t)ADR_SEV_ERROR;
        e.line      = pr.frontier_line ? pr.frontier_line : 1U;
        e.col       = pr.frontier_col ? pr.frontier_col : 1U;
        e.span_len  = 1U;
        e.bang_tail = 1U;
        adr_copy_str(e.message, sizeof(e.message), pr.reason);
        (void)adr_diag_emit(out, &e, pattern, "regex compilation failed",
                            empty_sl, werror_mask | ADR_WARN_REGEX, use_color);
        return 1;
    }

    src_line = adr_diag_extract_line(input, pr.frontier_line ? pr.frontier_line : 1U);

    if (pr.matched) {
        size_t pos = 0U;
        utility_u32_t g;
        e.severity = (utility_u32_t)ADR_SEV_OK;
        e.line     = pr.frontier_line;
        e.col      = pr.frontier_col;
        e.span_len = (pr.match_end > pr.match_start) ? (pr.match_end - pr.match_start) : 1U;
        (void)snprintf(e.message, sizeof(e.message),
                       "matched regex [bytes %lu..%lu, len %lu]",
                       (unsigned long)pr.match_start,
                       (unsigned long)pr.match_end,
                       (unsigned long)(pr.match_end - pr.match_start));

        note_buf[0] = '\0';
        for (g = 1U; g < pr.capture_count && g < UTILITY_REGEX_MAX_GROUPS; ++g) {
            size_t clen = (pr.cap_end[g] >= pr.cap_start[g]) ? (pr.cap_end[g] - pr.cap_start[g]) : 0U;
            size_t show = (clen > 64U) ? 64U : clen;
            int w = snprintf(note_buf + pos, sizeof(note_buf) - pos,
                             "%scap $%lu=\"%.*s\" [%lu..%lu]",
                             (g > 1U) ? ", " : "",
                             (unsigned long)g,
                             (int)show,
                             (pr.cap_start[g] <= input.len) ? (input.data + pr.cap_start[g]) : "",
                             (unsigned long)pr.cap_start[g],
                             (unsigned long)pr.cap_end[g]);
            if (w > 0 && pos + (size_t)w < sizeof(note_buf)) {
                pos += (size_t)w;
            }
        }
        (void)snprintf(note_buf + pos, sizeof(note_buf) - pos,
                       "%s(Pike-VM steps=%lu, peak=%lu)",
                       (pos > 0U) ? " " : "",
                       (unsigned long)pr.pike_steps,
                       (unsigned long)pr.peak_threads);

        (void)adr_diag_emit(out, &e, src_line, note_buf, empty_sl, 0U, use_color);
        return 0;
    }

    /* Failure frontier */
    e.severity  = (utility_u32_t)ADR_SEV_ERROR;
    e.line      = pr.frontier_line ? pr.frontier_line : 1U;
    e.col       = pr.frontier_col ? pr.frontier_col : 1U;
    e.span_len  = 4U;
    e.bang_tail = 1U;
    adr_copy_str(e.message, sizeof(e.message), "regex match failed at frontier");
    (void)snprintf(note_buf, sizeof(note_buf),
                   "frontier died at '%c' (0x%02X) col %lu (Pike-VM steps=%lu)",
                   (pr.frontier_byte >= 32U && pr.frontier_byte < 127U) ? (char)pr.frontier_byte : '?',
                   (unsigned int)pr.frontier_byte,
                   (unsigned long)e.col,
                   (unsigned long)pr.pike_steps);

    (void)adr_diag_emit(out, &e, src_line, note_buf, empty_sl,
                        werror_mask | ADR_WARN_REGEX, use_color);
    return 1;
}

typedef struct {
    char          name[64];
    utility_u32_t depth;
    utility_u32_t line;
    utility_u32_t col;
} adr_scope_var_t;

typedef struct {
    char          open_ch;
    char          close_ch;
    utility_u32_t line;
    utility_u32_t col;
    size_t        offset;
    char          sem_tag[24];
    char          sem_name[48];
    utility_u32_t sem_line;
    utility_u32_t sem_col;
    utility_u32_t sem_span;
    utility_u32_t start_warnings;
    utility_u32_t start_errors;
    utility_u32_t start_delim_errors;
    int           is_extern_c;
} adr_delim_slot_t;

static int adr_is_c89_type_starter(utility_slice_t s) {
    static const char *const types[] = {
        "int", "long", "short", "char", "float", "double", "unsigned", "signed", "size_t"
    };
    size_t i;
    for (i = 0U; i < sizeof(types) / sizeof(types[0]); ++i) {
        size_t len = strlen(types[i]);
        if (s.len == len && memcmp(s.data, types[i], len) == 0) return 1;
    }
    return 0;
}

static int adr_perl_is_alpha(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int adr_perl_is_digit(unsigned char c) {
    return (c >= '0' && c <= '9');
}

static int adr_perl_is_ident_start(unsigned char c) {
    return adr_perl_is_alpha(c) || c == '_';
}

static int adr_perl_is_ident_char(unsigned char c) {
    return adr_perl_is_alpha(c) || adr_perl_is_digit(c) || c == '_';
}

static int adr_perl_is_ws(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

static int adr_perl_is_term_kw(const char *s, size_t len) {
    static const char *const kws[] = {
        "if", "unless", "while", "until", "elsif", "return",
        "split", "grep", "map", "and", "or", "not",
        "print", "say", "die", "warn"
    };
    size_t i;
    for (i = 0U; i < sizeof(kws) / sizeof(kws[0]); ++i) {
        size_t kl = strlen(kws[i]);
        if (len == kl && memcmp(s, kws[i], kl) == 0) return 1;
    }
    return 0;
}

static int adr_perl_is_punct_var(unsigned char c) {
    return c == '#' || c == '"' || c == '\'' || c == '\\' ||
           c == '(' || c == ')' || c == '[' || c == ']' || c == '/';
}

static const char *adr_delim_tok_name(char cc) {
    if (cc == ')') return "TOK_RPAREN";
    if (cc == ']') return "TOK_RBRACKET";
    if (cc == '}') return "TOK_RBRACE";
    return "TOK_DELIM";
}

static void adr_parse_num_info(const char *s, size_t len,
                               unsigned long *out_val, unsigned int *out_base) {
    size_t i = 0U;
    unsigned long val = 0UL;
    unsigned int base = 10U;

    if (len >= 2U && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16U;
        i = 2U;
    } else if (len >= 2U && s[0] == '0' && adr_perl_is_digit((unsigned char)s[1])) {
        base = 8U;
        i = 1U;
    }

    for (; i < len; ++i) {
        unsigned char ch = (unsigned char)s[i];
        unsigned long d;
        if (ch == '_') continue;
        if (ch == '.') break;
        if (ch >= '0' && ch <= '9') d = (unsigned long)(ch - '0');
        else if (base == 16U && ch >= 'a' && ch <= 'f') d = (unsigned long)(ch - 'a' + 10);
        else if (base == 16U && ch >= 'A' && ch <= 'F') d = (unsigned long)(ch - 'A' + 10);
        else break;
        val = val * (unsigned long)base + d;
    }
    *out_val = val;
    *out_base = base;
}

static void adr_probe_pike_vm(const char *raw_pat, size_t raw_len, char delim,
                              char *decoded_out, size_t decoded_cap,
                              unsigned long *out_escapes,
                              unsigned long *out_captures,
                              unsigned long *out_states,
                              const char **out_vm_status) {
    unsigned char arena_buf[8192];
    utility_arena_t arena;
    utility_regex_t re;
    utility_slice_t pat_sl;
    size_t i;
    size_t dpos = 0U;
    unsigned long escapes = 0UL;
    unsigned long captures = 0UL;

    for (i = 0U; i < raw_len; ++i) {
        char ch = raw_pat[i];
        if (ch == '\\' && i + 1U < raw_len) {
            char nxt = raw_pat[i + 1U];
            escapes++;
            if (nxt == delim) {
                if (dpos + 1U < decoded_cap) decoded_out[dpos++] = nxt;
            } else {
                if (dpos + 2U < decoded_cap) {
                    decoded_out[dpos++] = '\\';
                    decoded_out[dpos++] = nxt;
                }
            }
            i++;
            continue;
        }
        if (ch == '(') {
            if (!(i + 1U < raw_len && raw_pat[i + 1U] == '?')) {
                captures++;
            }
        }
        if (dpos + 1U < decoded_cap) {
            decoded_out[dpos++] = ch;
        }
    }
    if (decoded_cap > 0U) {
        decoded_out[dpos] = '\0';
    }

    *out_escapes  = escapes;
    *out_captures = captures;
    *out_states   = 0UL;
    *out_vm_status = "OK";

    pat_sl.data = decoded_out;
    pat_sl.len  = dpos;
    if (utility_arena_init_fixed(&arena, arena_buf, sizeof(arena_buf)) == UTILITY_SUCCESS) {
        if (utility_regex_compile(&re, pat_sl, UTILITY_REGEX_NONE, &arena, NULL) == UTILITY_SUCCESS) {
            *out_states = (unsigned long)re.insn_count;
            *out_vm_status = "OK";
        } else {
            *out_states = 0UL;
            *out_vm_status = "PCRE_EXT";
        }
    }
}

static void adr_perl_step(const char *data, size_t *pos,
                          utility_u32_t *line, utility_u32_t *col) {
    if (data[*pos] == '\n') {
        (*line)++;
        *col = 1U;
    } else {
        (*col)++;
    }
    (*pos)++;
}

static int adr_perl_skip_delim_body(utility_slice_t src,
                                    size_t *pos,
                                    utility_u32_t *line,
                                    utility_u32_t *col,
                                    char open_ch,
                                    int *out_paired) {
    int paired = 0;
    char close_ch = adr_overkill_closing_delim(open_ch, &paired);
    size_t depth = 1U;

    if (out_paired != NULL) {
        *out_paired = paired;
    }
    if (*pos < src.len && src.data[*pos] == open_ch) {
        adr_perl_step(src.data, pos, line, col);
    }

    while (*pos < src.len) {
        char ch = src.data[*pos];
        if (ch == '\\') {
            adr_perl_step(src.data, pos, line, col);
            if (*pos < src.len) {
                adr_perl_step(src.data, pos, line, col);
            }
            continue;
        }
        if (paired && ch == open_ch) {
            depth++;
            adr_perl_step(src.data, pos, line, col);
            continue;
        }
        if (ch == close_ch) {
            depth--;
            adr_perl_step(src.data, pos, line, col);
            if (depth == 0U) {
                return 0;
            }
            continue;
        }
        adr_perl_step(src.data, pos, line, col);
    }
    return -1;
}

/* Look ahead after a Perl lexical declaration to infer its data shape */
static void adr_perl_infer_decl_shape(utility_slice_t src,
                                      size_t after_pos,
                                      char sigil,
                                      char *tag_out, size_t tag_cap,
                                      char *desc_out, size_t desc_cap) {
    size_t p = after_pos;

    if (sigil == '@') {
        adr_copy_str(tag_out, tag_cap, "data:array");
        adr_copy_str(desc_out, desc_cap, "array");
        return;
    }
    if (sigil == '%') {
        adr_copy_str(tag_out, tag_cap, "data:hash");
        adr_copy_str(desc_out, desc_cap, "hash");
        return;
    }

    adr_copy_str(tag_out, tag_cap, "data:scalar");
    adr_copy_str(desc_out, desc_cap, "scalar");

    while (p < src.len && adr_perl_is_ws((unsigned char)src.data[p])) p++;
    if (p >= src.len || src.data[p] != '=' || (p + 1U < src.len && (src.data[p + 1U] == '=' || src.data[p + 1U] == '~' || src.data[p + 1U] == '>'))) {
        return;
    }
    p++;
    while (p < src.len && adr_perl_is_ws((unsigned char)src.data[p])) p++;
    if (p >= src.len) return;

    /* Hashref: { key => val, ... } */
    if (src.data[p] == '{') {
        size_t depth = 1U;
        size_t kpos = 0U;
        char keys[96];
        keys[0] = '\0';
        p++;
        while (p < src.len && depth > 0U) {
            unsigned char ch = (unsigned char)src.data[p];
            if (ch == '{') { depth++; p++; continue; }
            if (ch == '}') { depth--; p++; continue; }
            if (depth == 1U && adr_perl_is_ident_start(ch)) {
                size_t ks = p;
                size_t kl;
                size_t q;
                while (p < src.len && adr_perl_is_ident_char((unsigned char)src.data[p])) p++;
                kl = p - ks;
                q = p;
                while (q < src.len && adr_perl_is_ws((unsigned char)src.data[q])) q++;
                if (q + 1U < src.len && src.data[q] == '=' && src.data[q + 1U] == '>') {
                    if (kpos > 0U && kpos + 2U < sizeof(keys)) {
                        keys[kpos++] = ',';
                        keys[kpos++] = ' ';
                    }
                    if (kpos + kl < sizeof(keys) - 1U) {
                        memcpy(keys + kpos, src.data + ks, kl);
                        kpos += kl;
                        keys[kpos] = '\0';
                    }
                }
                continue;
            }
            p++;
        }
        adr_copy_str(tag_out, tag_cap, "data:hashref");
        if (keys[0] != '\0') {
            (void)snprintf(desc_out, desc_cap, "hashref { %s }", keys);
        } else {
            adr_copy_str(desc_out, desc_cap, "hashref {}");
        }
        return;
    }

    /* Arrayref: [ item1, item2, ... ] */
    if (src.data[p] == '[') {
        size_t depth = 1U;
        unsigned long items = 0UL;
        int has_content = 0;
        p++;
        while (p < src.len && depth > 0U) {
            char ch = src.data[p];
            if (ch == '"' || ch == '\'') {
                char q = ch;
                has_content = 1;
                p++;
                while (p < src.len && src.data[p] != q) {
                    if (src.data[p] == '\\' && p + 1U < src.len) p++;
                    p++;
                }
                if (p < src.len) p++;
                continue;
            }
            if (ch == '[' || ch == '{' || ch == '(') { depth++; has_content = 1; p++; continue; }
            if (ch == ']' || ch == '}' || ch == ')') { depth--; p++; continue; }
            if (depth == 1U && ch == ',') {
                items++;
            } else if (depth == 1U && !adr_perl_is_ws((unsigned char)ch)) {
                has_content = 1;
            }
            p++;
        }
        if (has_content) items++;
        adr_copy_str(tag_out, tag_cap, "data:arrayref");
        (void)snprintf(desc_out, desc_cap, "arrayref [%lu items]", items);
        return;
    }

    /* Quoted string initializer */
    if (src.data[p] == '"' || src.data[p] == '\'') {
        char q = src.data[p++];
        size_t s0 = p;
        char prev[72];
        while (p < src.len && src.data[p] != q) {
            if (src.data[p] == '\\' && p + 1U < src.len) p++;
            p++;
        }
        adr_preview_slice(prev, sizeof(prev), src.data + s0, p - s0);
        (void)snprintf(desc_out, desc_cap, "scalar = \"%s\"", prev);
        return;
    }

    /* Numeric initializer */
    if (adr_perl_is_digit((unsigned char)src.data[p])) {
        size_t s0 = p;
        char prev[40];
        while (p < src.len && src.data[p] != ';' && src.data[p] != '\n') p++;
        while (p > s0 && adr_perl_is_ws((unsigned char)src.data[p - 1U])) p--;
        adr_preview_slice(prev, sizeof(prev), src.data + s0, p - s0);
        (void)snprintf(desc_out, desc_cap, "scalar = %s", prev);
        return;
    }
}

static int adr_xray_scan_perl(FILE *out,
                              const char *file_label,
                              utility_slice_t src,
                              utility_u32_t warn_mask,
                              utility_u32_t werror_mask,
                              int use_color,
                              adr_scan_summary_t *summary) {
    adr_scan_summary_t sum;
    adr_delim_slot_t dstack[256];
    size_t dsp = 0U;
    adr_scope_var_t vars[256];
    size_t vcount = 0U;
    utility_u32_t block_depth = 0U;
    utility_u32_t delim_errors = 0U;
    utility_u32_t line = 1U;
    utility_u32_t col = 1U;
    size_t pos = 0U;
    int expect_term = 1;
    int expect_sigil_var = 0;
    int expect_decl_name = 0;
    char pending_sigil = '$';
    int in_for_header = 0;
    int expect_sub_name = 0;
    char pending_blk_tag[24];
    char pending_blk_name[48];
    utility_u32_t pending_blk_line = 0U;
    utility_u32_t pending_blk_col  = 0U;
    utility_u32_t pending_blk_span = 1U;
    int quiet = ((warn_mask & ADR_WARN_QUIET) != 0U) ? 1 : 0;
    int semantic = ((warn_mask & ADR_WARN_SEMANTIC) != 0U) ? 1 : 0;
    utility_slice_t empty_sl;

    memset(&sum, 0, sizeof(sum));
    sum.line_count = adr_count_lines(src);
    sum.byte_count = (utility_u32_t)src.len;
    empty_sl.data = "";
    empty_sl.len  = 0U;
    pending_blk_tag[0]  = '\0';
    pending_blk_name[0] = '\0';

    while (pos < src.len) {
        unsigned char c = (unsigned char)src.data[pos];

        /* 1. Whitespace */
        if (adr_perl_is_ws(c)) {
            adr_perl_step(src.data, &pos, &line, &col);
            continue;
        }

        /* 2. Perl # line comment (never defined-or double-slash) */
        if (c == '#') {
            while (pos < src.len && src.data[pos] != '\n') {
                adr_perl_step(src.data, &pos, &line, &col);
            }
            continue;
        }

        /* 3. Perl special punctuation variables ($#, $", $', $\, $(, $), $[, $], $/) */
        if (c == '$' && pos + 1U < src.len &&
            adr_perl_is_punct_var((unsigned char)src.data[pos + 1U])) {
            size_t start = pos;
            utility_u32_t sline = line;
            utility_u32_t scol  = col;
            unsigned char nxt = (unsigned char)src.data[pos + 1U];
            adr_perl_step(src.data, &pos, &line, &col);
            adr_perl_step(src.data, &pos, &line, &col);
            if (nxt == '#') {
                while (pos < src.len && adr_perl_is_ident_char((unsigned char)src.data[pos])) {
                    adr_perl_step(src.data, &pos, &line, &col);
                }
            }
            sum.token_count++;
            if (!quiet && (warn_mask & ADR_WARN_SIGIL) != 0U) {
                char msg[96];
                char note[192];
                char prev[72];
                size_t slen = pos - start;
                adr_preview_slice(prev, sizeof(prev), src.data + start, slen);
                if (nxt == '#') {
                    (void)snprintf(msg, sizeof(msg),
                                   "sigil guard '%s' (TOK_SIGIL_LAST_IDX, disambiguated from '#' comment)",
                                   prev);
                    (void)snprintf(note, sizeof(note),
                                   "bytes=[%lu..%lu] len=%lu sigil=\"$#\" ident=\"%.*s\" depth=%lu",
                                   (unsigned long)start, (unsigned long)pos, (unsigned long)slen,
                                   (int)(slen > 2U ? slen - 2U : 0U),
                                   (slen > 2U) ? (src.data + start + 2U) : "",
                                   (unsigned long)dsp);
                } else {
                    (void)snprintf(msg, sizeof(msg),
                                   "sigil guard '%s' (TOK_SIGIL_SPECIAL, punctuation var)",
                                   prev);
                    (void)snprintf(note, sizeof(note),
                                   "bytes=[%lu..%lu] len=%lu sigil=\"$%c\" depth=%lu",
                                   (unsigned long)start, (unsigned long)pos, (unsigned long)slen,
                                   (char)nxt, (unsigned long)dsp);
                }
                adr_xray_emit_ok(out, file_label, src, ADR_WARN_SIGIL, sline, scol,
                                 (utility_u32_t)slen, msg, note, 0U, 0U, 0U, use_color);
            }
            expect_term = 0;
            expect_sigil_var = 0;
            expect_decl_name = 0;
            continue;
        }

        /* 4. Quoted strings: '...', "...", `...` */
        if (c == '\'' || c == '"' || c == '`') {
            size_t start = pos;
            utility_u32_t qline = line;
            utility_u32_t qcol  = col;
            int paired = 0;
            if (adr_perl_skip_delim_body(src, &pos, &line, &col, (char)c, &paired) != 0) {
                adr_diag_entry_t e;
                memset(&e, 0, sizeof(e));
                adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
                e.severity  = (utility_u32_t)ADR_SEV_ERROR;
                e.warn_flag = ADR_WARN_REGEX;
                e.line      = qline;
                e.col       = qcol;
                e.span_len  = 1U;
                e.bang_tail = 1U;
                (void)snprintf(e.message, sizeof(e.message),
                               "unclosed string delimiter '%c'", (char)c);
                (void)adr_diag_emit(out, &e, adr_diag_extract_line(src, qline),
                                    NULL, empty_sl, werror_mask, use_color);
                sum.error_count++;
            } else {
                sum.token_count++;
                if (!quiet && (warn_mask & ADR_WARN_TOKEN) != 0U) {
                    char msg[96];
                    char note[192];
                    char prev[72];
                    size_t raw_len = pos - start;
                    size_t inner_len = (raw_len >= 2U) ? (raw_len - 2U) : 0U;
                    size_t k;
                    unsigned long esc_cnt = 0UL;
                    int interp = 0;
                    for (k = start + 1U; k + 1U < pos; ++k) {
                        if (src.data[k] == '\\') {
                            esc_cnt++;
                            k++;
                        } else if (c == '"' && (src.data[k] == '$' || src.data[k] == '@')) {
                            interp = 1;
                        }
                    }
                    adr_preview_slice(prev, sizeof(prev), src.data + start + 1U, inner_len);
                    (void)snprintf(msg, sizeof(msg),
                                   "string literal \"%s\" (TOK_STRING, len=%lu)",
                                   prev, (unsigned long)inner_len);
                    (void)snprintf(note, sizeof(note),
                                   "bytes=[%lu..%lu] raw_len=%lu quote='%c' escapes=%lu interp=%d",
                                   (unsigned long)start, (unsigned long)pos,
                                   (unsigned long)raw_len, (char)c, esc_cnt, interp);
                    adr_xray_emit_ok(out, file_label, src, ADR_WARN_TOKEN, qline, qcol,
                                     (utility_u32_t)(qline == line ? raw_len : 1U),
                                     msg, note, 0U, 0U, 0U, use_color);
                }
            }
            expect_term = 0;
            expect_sigil_var = 0;
            expect_decl_name = 0;
            continue;
        }

        /* 5. Slash: defined-or, or bare regex literal in term position, or division */
        if (c == '/') {
            if (pos + 1U < src.len && src.data[pos + 1U] == '/') {
                size_t start = pos;
                utility_u32_t oline = line;
                utility_u32_t ocol  = col;
                int is_assign = 0;
                adr_perl_step(src.data, &pos, &line, &col);
                adr_perl_step(src.data, &pos, &line, &col);
                if (pos < src.len && src.data[pos] == '=') {
                    adr_perl_step(src.data, &pos, &line, &col);
                    is_assign = 1;
                }
                sum.token_count++;
                if (!quiet && (warn_mask & ADR_WARN_OP) != 0U) {
                    char msg[96];
                    char note[192];
                    size_t olen = pos - start;
                    (void)snprintf(msg, sizeof(msg),
                                   "operator '%s' (TOK_OP_DEFINED_OR, disambiguated from comment)",
                                   is_assign ? "/" "/=" : "/" "/");
                    (void)snprintf(note, sizeof(note),
                                   "bytes=[%lu..%lu] len=%lu depth=%lu",
                                   (unsigned long)start, (unsigned long)pos,
                                   (unsigned long)olen, (unsigned long)dsp);
                    adr_xray_emit_ok(out, file_label, src, ADR_WARN_OP, oline, ocol,
                                     (utility_u32_t)olen, msg, note, 0U, 0U, 0U, use_color);
                }
                expect_term = 1;
                expect_sigil_var = 0;
                expect_decl_name = 0;
                continue;
            }
            if (expect_term) {
                size_t start = pos;
                utility_u32_t rline = line;
                utility_u32_t rcol  = col;
                int paired = 0;
                if (adr_perl_skip_delim_body(src, &pos, &line, &col, '/', &paired) != 0) {
                    adr_diag_entry_t e;
                    memset(&e, 0, sizeof(e));
                    adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
                    e.severity  = (utility_u32_t)ADR_SEV_ERROR;
                    e.warn_flag = ADR_WARN_REGEX;
                    e.line      = rline;
                    e.col       = rcol;
                    e.span_len  = 1U;
                    e.bang_tail = 1U;
                    adr_copy_str(e.message, sizeof(e.message), "unclosed regex literal '/'");
                    (void)adr_diag_emit(out, &e, adr_diag_extract_line(src, rline),
                                        NULL, empty_sl, werror_mask, use_color);
                    sum.error_count++;
                } else {
                    size_t body_end = pos;
                    size_t flags_start = pos;
                    while (pos < src.len && adr_perl_is_alpha((unsigned char)src.data[pos])) {
                        adr_perl_step(src.data, &pos, &line, &col);
                    }
                    sum.token_count++;
                    sum.regex_count++;
                    if (!quiet && ((warn_mask & ADR_WARN_REGEX) != 0U || semantic)) {
                        char raw_prev[72];
                        char pat_prev[72];
                        char dec_buf[192];
                        char dec_prev[72];
                        char flags_buf[16];
                        char msg[96];
                        char note[256];
                        unsigned long escapes = 0UL;
                        unsigned long captures = 0UL;
                        unsigned long vm_states = 0UL;
                        const char *vm_st = "OK";
                        size_t inner_len = (body_end >= start + 2U) ? (body_end - start - 2U) : 0U;
                        size_t flen = pos - flags_start;
                        if (flen >= sizeof(flags_buf)) flen = sizeof(flags_buf) - 1U;
                        memcpy(flags_buf, src.data + flags_start, flen);
                        flags_buf[flen] = '\0';

                        adr_probe_pike_vm(src.data + start + 1U, inner_len, '/',
                                          dec_buf, sizeof(dec_buf),
                                          &escapes, &captures, &vm_states, &vm_st);
                        if (strcmp(vm_st, "OK") != 0) {
                            /* Check for structurally unbalanced '(' or '[' inside regex */
                            int pbal = 0, in_cls = 0;
                            size_t rk;
                            for (rk = 0U; rk < inner_len; ++rk) {
                                char rc2 = src.data[start + 1U + rk];
                                if (rc2 == '\\' && rk + 1U < inner_len) { rk++; continue; }
                                if (in_cls) {
                                    if (rc2 == ']') in_cls = 0;
                                } else {
                                    if (rc2 == '[') in_cls = 1;
                                    else if (rc2 == '(') pbal++;
                                    else if (rc2 == ')') pbal--;
                                }
                            }
                            if (in_cls || pbal != 0) {
                                adr_diag_entry_t re_err;
                                int is_err;
                                memset(&re_err, 0, sizeof(re_err));
                                adr_copy_str(re_err.file, sizeof(re_err.file), file_label ? file_label : "<stdin>");
                                re_err.severity  = (utility_u32_t)ADR_SEV_WARNING;
                                re_err.warn_flag = ADR_WARN_REGEX;
                                re_err.line      = rline;
                                re_err.col       = rcol;
                                re_err.span_len  = (utility_u32_t)(rline == line ? (pos - start) : 1U);
                                re_err.bang_tail = 1U;
                                adr_copy_str(re_err.message, sizeof(re_err.message),
                                             in_cls ? "unclosed character class '[' in regex" : "unbalanced '(' in regex");
                                is_err = adr_diag_emit(out, &re_err, adr_diag_extract_line(src, rline),
                                                       NULL, empty_sl, werror_mask, use_color);
                                if (is_err) sum.error_count++;
                                else sum.warning_count++;
                                expect_term = 0;
                                expect_sigil_var = 0;
                                expect_decl_name = 0;
                                continue;
                            }
                        }
                        adr_preview_slice(raw_prev, sizeof(raw_prev), src.data + start, pos - start);
                        adr_preview_slice(pat_prev, sizeof(pat_prev), src.data + start + 1U, inner_len);
                        adr_preview_slice(dec_prev, sizeof(dec_prev), dec_buf, strlen(dec_buf));

                        (void)snprintf(msg, sizeof(msg),
                                       "regex '%s' (delim='/', flags=\"%s\", caps=%lu)",
                                       raw_prev, flags_buf, captures);
                        (void)snprintf(note, sizeof(note),
                                       "bytes=[%lu..%lu] len=%lu decoded=\"%s\" escapes=%lu vm_states=%lu vm=%s",
                                       (unsigned long)start, (unsigned long)pos, (unsigned long)(pos - start),
                                       dec_prev, escapes, vm_states, vm_st);
                        adr_xray_emit_sem(out, file_label, src, ADR_SEV_OK, "regex:match",
                                          rline, rcol,
                                          (utility_u32_t)(rline == line ? (pos - start) : 1U),
                                          msg, note, 0U, 0U, 0U, use_color);
                    }
                }
                expect_term = 0;
                expect_sigil_var = 0;
                expect_decl_name = 0;
                continue;
            }
            {
                size_t start = pos;
                utility_u32_t oline = line;
                utility_u32_t ocol  = col;
                adr_perl_step(src.data, &pos, &line, &col);
                if (pos < src.len && src.data[pos] == '=') {
                    adr_perl_step(src.data, &pos, &line, &col);
                }
                sum.token_count++;
                if (!quiet && (warn_mask & ADR_WARN_OP) != 0U) {
                    char msg[96];
                    char note[128];
                    (void)snprintf(msg, sizeof(msg), "operator '%.*s' (TOK_OP_DIV)",
                                   (int)(pos - start), src.data + start);
                    (void)snprintf(note, sizeof(note), "bytes=[%lu..%lu] len=%lu depth=%lu",
                                   (unsigned long)start, (unsigned long)pos,
                                   (unsigned long)(pos - start), (unsigned long)dsp);
                    adr_xray_emit_ok(out, file_label, src, ADR_WARN_OP, oline, ocol,
                                     (utility_u32_t)(pos - start), msg, note, 0U, 0U, 0U, use_color);
                }
            }
            expect_term = 1;
            expect_sigil_var = 0;
            expect_decl_name = 0;
            continue;
        }

        /* 6. Opening delimiters */
        if (c == '(' || c == '[' || c == '{') {
            if (c == '{') {
                block_depth++;
                in_for_header = 0;
            }
            if (dsp < 256U) {
                int paired = 0;
                memset(&dstack[dsp], 0, sizeof(dstack[dsp]));
                dstack[dsp].open_ch        = (char)c;
                dstack[dsp].close_ch       = adr_overkill_closing_delim((char)c, &paired);
                dstack[dsp].line           = line;
                dstack[dsp].col            = col;
                dstack[dsp].offset             = pos;
                dstack[dsp].start_warnings     = sum.warning_count;
                dstack[dsp].start_errors       = sum.error_count;
                dstack[dsp].start_delim_errors = delim_errors;
                if (c == '{' && pending_blk_tag[0] != '\0') {
                    adr_copy_str(dstack[dsp].sem_tag, sizeof(dstack[dsp].sem_tag), pending_blk_tag);
                    adr_copy_str(dstack[dsp].sem_name, sizeof(dstack[dsp].sem_name), pending_blk_name);
                    dstack[dsp].sem_line = pending_blk_line;
                    dstack[dsp].sem_col  = pending_blk_col;
                    dstack[dsp].sem_span = pending_blk_span;
                    pending_blk_tag[0]  = '\0';
                    pending_blk_name[0] = '\0';
                }
                dsp++;
            }
            sum.token_count++;
            adr_perl_step(src.data, &pos, &line, &col);
            expect_term = 1;
            expect_sigil_var = 0;
            expect_decl_name = 0;
            continue;
        }

        /* 7. Closing delimiters */
        if (c == ')' || c == ']' || c == '}') {
            size_t close_off = pos;
            if (c == '}' && block_depth > 0U) {
                while (vcount > 0U && vars[vcount - 1U].depth >= block_depth) {
                    vcount--;
                }
                block_depth--;
            }
            sum.token_count++;
            if (dsp == 0U || dstack[dsp - 1U].close_ch != (char)c) {
                adr_diag_entry_t e;
                char note[128];
                memset(&e, 0, sizeof(e));
                adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
                e.severity  = (utility_u32_t)ADR_SEV_ERROR;
                e.warn_flag = ADR_WARN_DELIM;
                e.line      = line;
                e.col       = col;
                e.span_len  = 1U;
                e.bang_tail = 1U;
                if (dsp == 0U) {
                    (void)snprintf(e.message, sizeof(e.message),
                                   "unexpected closing delimiter '%c'", (char)c);
                    note[0] = '\0';
                } else {
                    e.prev_line = dstack[dsp - 1U].line;
                    e.prev_col  = dstack[dsp - 1U].col;
                    (void)snprintf(e.message, sizeof(e.message),
                                   "mismatched delimiter '%c' (expected '%c')",
                                   (char)c, dstack[dsp - 1U].close_ch);
                    (void)snprintf(note, sizeof(note), "opening '%c' was here", dstack[dsp - 1U].open_ch);
                    dsp--;
                }
                (void)adr_diag_emit(out, &e, adr_diag_extract_line(src, e.line),
                                    note[0] ? note : NULL,
                                    e.prev_line ? adr_diag_extract_line(src, e.prev_line) : empty_sl,
                                    werror_mask, use_color);
                sum.error_count++;
                delim_errors++;
            } else {
                adr_delim_slot_t open_slot = dstack[--dsp];
                sum.pair_count++;
                if (!quiet && semantic && c == '}' && open_slot.sem_tag[0] != '\0') {
                    char msg[96];
                    char note[192];
                    utility_u32_t fn_errs = sum.error_count - open_slot.start_errors;
                    utility_u32_t fn_warns = sum.warning_count - open_slot.start_warnings;
                    utility_u32_t fn_derrs = delim_errors - open_slot.start_delim_errors;
                    const char *bal_lbl = (fn_derrs > 0U) ? "unbalanced" : "balanced";
                    const char *kind_lbl = (strcmp(open_slot.sem_tag, "func:sub") == 0) ? "subroutine" : "loop block";
                    adr_diag_sev_t fn_sev = ADR_SEV_ENTITY;
                    if (fn_errs > 0U) {
                        fn_sev = ADR_SEV_ERROR;
                        (void)snprintf(msg, sizeof(msg),
                                       "%s '%s' (lines %lu..%lu, %s, %lu %s)",
                                       kind_lbl, open_slot.sem_name,
                                       (unsigned long)open_slot.sem_line, (unsigned long)line,
                                       bal_lbl, (unsigned long)fn_errs, (fn_errs == 1U) ? "error" : "errors");
                    } else if (fn_warns > 0U) {
                        fn_sev = ADR_SEV_WARNING;
                        (void)snprintf(msg, sizeof(msg),
                                       "%s '%s' (lines %lu..%lu, %s, %lu %s)",
                                       kind_lbl, open_slot.sem_name,
                                       (unsigned long)open_slot.sem_line, (unsigned long)line,
                                       bal_lbl, (unsigned long)fn_warns, (fn_warns == 1U) ? "warning" : "warnings");
                    } else {
                        (void)snprintf(msg, sizeof(msg),
                                       "%s '%s' (lines %lu..%lu, %s)",
                                       kind_lbl, open_slot.sem_name,
                                       (unsigned long)open_slot.sem_line, (unsigned long)line,
                                       bal_lbl);
                    }
                    (void)snprintf(note, sizeof(note),
                                   "block closes here (span_lines=%lu, span_bytes=%lu)",
                                   (unsigned long)(line >= open_slot.sem_line ? line - open_slot.sem_line + 1U : 1U),
                                   (unsigned long)(close_off >= open_slot.offset ? close_off - open_slot.offset + 1U : 1U));
                    adr_xray_emit_sem(out, file_label, src, fn_sev, open_slot.sem_tag,
                                      open_slot.sem_line, open_slot.sem_col, open_slot.sem_span,
                                      msg, note, line, col, 0U, use_color);
                } else if (!quiet && (warn_mask & ADR_WARN_DELIM) != 0U) {
                    char msg[96];
                    char note[192];
                    utility_u32_t span_lines = (line >= open_slot.line) ? (line - open_slot.line + 1U) : 1U;
                    size_t span_bytes = (close_off >= open_slot.offset) ? (close_off - open_slot.offset + 1U) : 1U;
                    (void)snprintf(msg, sizeof(msg),
                                   "delimiter '%c' closes '%c' (%s, depth %lu -> %lu)",
                                   (char)c, open_slot.open_ch, adr_delim_tok_name((char)c),
                                   (unsigned long)(dsp + 1U), (unsigned long)dsp);
                    (void)snprintf(note, sizeof(note),
                                   "matching opening '%c' is here (bytes=[%lu..%lu], span_lines=%lu, span_bytes=%lu)",
                                   open_slot.open_ch,
                                   (unsigned long)open_slot.offset,
                                   (unsigned long)(close_off + 1U),
                                   (unsigned long)span_lines,
                                   (unsigned long)span_bytes);
                    adr_xray_emit_ok(out, file_label, src, ADR_WARN_DELIM, line, col, 1U,
                                     msg, note, open_slot.line, open_slot.col, 1U, use_color);
                }
            }
            adr_perl_step(src.data, &pos, &line, &col);
            expect_term = (c == '}') ? 1 : 0;
            expect_sigil_var = 0;
            expect_decl_name = 0;
            continue;
        }

        /* 8. Sigils $, @, % */
        if (c == '$' || c == '@' || c == '%') {
            size_t start = pos;
            utility_u32_t sline = line;
            utility_u32_t scol  = col;
            if (expect_sigil_var) {
                expect_decl_name = 1;
                expect_sigil_var = 0;
                pending_sigil = (char)c;
            }
            adr_perl_step(src.data, &pos, &line, &col);
            sum.token_count++;
            if (!quiet && (warn_mask & ADR_WARN_SIGIL) != 0U) {
                char msg[96];
                char note[128];
                (void)snprintf(msg, sizeof(msg), "sigil '%c' (TOK_SIGIL)", (char)c);
                (void)snprintf(note, sizeof(note), "bytes=[%lu..%lu] len=1 depth=%lu",
                               (unsigned long)start, (unsigned long)pos, (unsigned long)dsp);
                adr_xray_emit_ok(out, file_label, src, ADR_WARN_SIGIL, sline, scol, 1U,
                                 msg, note, 0U, 0U, 0U, use_color);
            }
            expect_term = 0;
            continue;
        }

        /* 9. Identifiers, keywords, quote-like operators (m, q, qq, qw, qr, s, tr, y) */
        if (adr_perl_is_ident_start(c)) {
            size_t start = pos;
            utility_u32_t iline = line;
            utility_u32_t icol  = col;
            size_t ilen;

            while (pos < src.len && adr_perl_is_ident_char((unsigned char)src.data[pos])) {
                adr_perl_step(src.data, &pos, &line, &col);
            }
            ilen = pos - start;

            if (icol == 1U &&
                ((ilen == 7U && memcmp(src.data + start, "__END__", 7U) == 0) ||
                 (ilen == 8U && memcmp(src.data + start, "__DATA__", 8U) == 0))) {
                break;
            }

            /* Track `sub <name>` and `for` / `foreach` / `while` headers for semantic [func:*] */
            if (expect_sub_name) {
                adr_copy_str(pending_blk_tag, sizeof(pending_blk_tag), "func:sub");
                adr_preview_slice(pending_blk_name, sizeof(pending_blk_name), src.data + start, ilen);
                pending_blk_line = iline;
                pending_blk_col  = icol;
                pending_blk_span = (utility_u32_t)ilen;
                expect_sub_name = 0;
            } else if (ilen == 3U && memcmp(src.data + start, "sub", 3U) == 0) {
                expect_sub_name = 1;
            } else if ((ilen == 3U && memcmp(src.data + start, "for", 3U) == 0) ||
                       (ilen == 7U && memcmp(src.data + start, "foreach", 7U) == 0)) {
                in_for_header = 1;
                adr_copy_str(pending_blk_tag, sizeof(pending_blk_tag), "func:for");
                adr_copy_str(pending_blk_name, sizeof(pending_blk_name), "for");
                pending_blk_line = iline;
                pending_blk_col  = icol;
                pending_blk_span = (utility_u32_t)ilen;
            } else if (ilen == 5U && memcmp(src.data + start, "while", 5U) == 0) {
                adr_copy_str(pending_blk_tag, sizeof(pending_blk_tag), "func:while");
                adr_copy_str(pending_blk_name, sizeof(pending_blk_name), "while");
                pending_blk_line = iline;
                pending_blk_col  = icol;
                pending_blk_span = (utility_u32_t)ilen;
            }

            /* Quote-like operators when in term position and followed immediately by a delimiter */
            if (expect_term && pos < src.len) {
                int qkind = 0;     /* 1 = single-body, 2 = dual-body */
                int is_regex_op = 0; /* 1 = actual regex (m, s, qr); 0 = string quote-like (q, qq, qw, tr, y) */
                if (ilen == 1U && src.data[start] == 'm') {
                    qkind = 1; is_regex_op = 1;
                } else if (ilen == 2U && memcmp(src.data + start, "qr", 2U) == 0) {
                    qkind = 1; is_regex_op = 1;
                } else if (ilen == 1U && src.data[start] == 's') {
                    qkind = 2; is_regex_op = 1;
                } else if ((ilen == 1U && src.data[start] == 'q') ||
                           (ilen == 2U && (memcmp(src.data + start, "qq", 2U) == 0 ||
                                           memcmp(src.data + start, "qw", 2U) == 0))) {
                    qkind = 1; is_regex_op = 0;
                } else if ((ilen == 1U && src.data[start] == 'y') ||
                           (ilen == 2U && memcmp(src.data + start, "tr", 2U) == 0)) {
                    qkind = 2; is_regex_op = 0;
                }

                if (qkind != 0) {
                    unsigned char dc = (unsigned char)src.data[pos];
                    int is_fat_comma = (dc == '=' && pos + 1U < src.len && src.data[pos + 1U] == '>');
                    if (!adr_perl_is_ws(dc) && !adr_perl_is_ident_char(dc) && !is_fat_comma &&
                        dc != ':' && dc != '-' && dc != ',' && dc != ';' &&
                        dc != ')' && dc != ']' && dc != '}') {
                        int paired = 0;
                        utility_u32_t dline = line;
                        utility_u32_t dcol  = col;
                        size_t body1_start = pos + 1U;
                        size_t body1_end = pos;
                        if (adr_perl_skip_delim_body(src, &pos, &line, &col, (char)dc, &paired) != 0) {
                            adr_diag_entry_t e;
                            memset(&e, 0, sizeof(e));
                            adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
                            e.severity  = (utility_u32_t)ADR_SEV_ERROR;
                            e.warn_flag = ADR_WARN_REGEX;
                            e.line      = dline;
                            e.col       = dcol;
                            e.span_len  = 1U;
                            e.bang_tail = 1U;
                            (void)snprintf(e.message, sizeof(e.message),
                                           "unclosed quote-like delimiter '%c'", (char)dc);
                            (void)adr_diag_emit(out, &e, adr_diag_extract_line(src, dline),
                                                NULL, empty_sl, werror_mask, use_color);
                            sum.error_count++;
                        } else {
                            size_t flags_start;
                            body1_end = (pos > 0U) ? (pos - 1U) : pos;
                            if (qkind == 2) {
                                if (paired) {
                                    while (pos < src.len && adr_perl_is_ws((unsigned char)src.data[pos])) {
                                        adr_perl_step(src.data, &pos, &line, &col);
                                    }
                                    if (pos < src.len) {
                                        char dc2 = src.data[pos];
                                        int p2 = 0;
                                        (void)adr_perl_skip_delim_body(src, &pos, &line, &col, dc2, &p2);
                                    }
                                } else {
                                    while (pos < src.len) {
                                        char ch2 = src.data[pos];
                                        if (ch2 == '\\') {
                                            adr_perl_step(src.data, &pos, &line, &col);
                                            if (pos < src.len) adr_perl_step(src.data, &pos, &line, &col);
                                            continue;
                                        }
                                        adr_perl_step(src.data, &pos, &line, &col);
                                        if (ch2 == (char)dc) break;
                                    }
                                }
                            }
                            flags_start = pos;
                            while (pos < src.len && adr_perl_is_alpha((unsigned char)src.data[pos])) {
                                adr_perl_step(src.data, &pos, &line, &col);
                            }
                            sum.token_count++;
                            if (is_regex_op) {
                                sum.regex_count++;
                            }
                            if (!quiet && ((warn_mask & ADR_WARN_REGEX) != 0U || semantic)) {
                                char op_buf[8];
                                char tag_buf[24];
                                char raw_prev[72];
                                char pat_prev[72];
                                char dec_buf[192];
                                char dec_prev[72];
                                char flags_buf[16];
                                char msg[96];
                                char note[256];
                                size_t inner_len = (body1_end >= body1_start) ? (body1_end - body1_start) : 0U;
                                size_t flen = pos - flags_start;
                                if (flen >= sizeof(flags_buf)) flen = sizeof(flags_buf) - 1U;
                                memcpy(flags_buf, src.data + flags_start, flen);
                                flags_buf[flen] = '\0';
                                memcpy(op_buf, src.data + start, ilen < sizeof(op_buf) ? ilen : sizeof(op_buf) - 1U);
                                op_buf[ilen < sizeof(op_buf) ? ilen : sizeof(op_buf) - 1U] = '\0';
                                adr_preview_slice(raw_prev, sizeof(raw_prev), src.data + start, pos - start);
                                adr_preview_slice(pat_prev, sizeof(pat_prev), src.data + body1_start, inner_len);

                                if (is_regex_op) {
                                    unsigned long escapes = 0UL;
                                    unsigned long captures = 0UL;
                                    unsigned long vm_states = 0UL;
                                    const char *vm_st = "OK";
                                    adr_probe_pike_vm(src.data + body1_start, inner_len, (char)dc,
                                                      dec_buf, sizeof(dec_buf),
                                                      &escapes, &captures, &vm_states, &vm_st);
                                    adr_preview_slice(dec_prev, sizeof(dec_prev), dec_buf, strlen(dec_buf));
                                    (void)snprintf(tag_buf, sizeof(tag_buf), "regex:%s",
                                                   (op_buf[0] == 's') ? "subst" : (op_buf[0] == 'm' ? "match" : op_buf));
                                    (void)snprintf(msg, sizeof(msg),
                                                   "regex '%s' (delim='%c', flags=\"%s\", caps=%lu)",
                                                   raw_prev, (char)dc, flags_buf, captures);
                                    (void)snprintf(note, sizeof(note),
                                                   "bytes=[%lu..%lu] len=%lu decoded=\"%s\" escapes=%lu vm_states=%lu vm=%s",
                                                   (unsigned long)start, (unsigned long)pos, (unsigned long)(pos - start),
                                                   dec_prev, escapes, vm_states, vm_st);
                                } else {
                                    const char *qmode = "literal";
                                    if (strcmp(op_buf, "qq") == 0) qmode = "interp";
                                    else if (strcmp(op_buf, "qw") == 0) qmode = "words";
                                    else if (strcmp(op_buf, "tr") == 0 || strcmp(op_buf, "y") == 0) qmode = "translit";
                                    (void)snprintf(tag_buf, sizeof(tag_buf), "quotelike:%s", op_buf);
                                    (void)snprintf(msg, sizeof(msg),
                                                   "quote-like '%s' (%s, delim='%c', len=%lu)",
                                                   raw_prev, qmode, (char)dc, (unsigned long)inner_len);
                                    (void)snprintf(note, sizeof(note),
                                                   "bytes=[%lu..%lu] raw_len=%lu body=\"%s\"",
                                                   (unsigned long)start, (unsigned long)pos,
                                                   (unsigned long)(pos - start), pat_prev);
                                }
                                adr_xray_emit_sem(out, file_label, src, ADR_SEV_OK, tag_buf,
                                                  iline, icol,
                                                  (utility_u32_t)(iline == line ? (pos - start) : ilen),
                                                  msg, note, 0U, 0U, 0U, use_color);
                            }
                        }
                        expect_term = 0;
                        expect_sigil_var = 0;
                        expect_decl_name = 0;
                        continue;
                    }
                }
            }

            sum.token_count++;

            /* Scoped -Wshadow + Semantic [data:*] for Perl `my`/`our`/`local` */
            if ((warn_mask & ADR_WARN_SHADOW) != 0U || semantic) {
                if ((ilen == 2U && memcmp(src.data + start, "my", 2U) == 0) ||
                    (ilen == 3U && memcmp(src.data + start, "our", 3U) == 0) ||
                    (ilen == 5U && memcmp(src.data + start, "local", 5U) == 0)) {
                    expect_sigil_var = 1;
                    expect_decl_name = 0;
                } else if (expect_decl_name) {
                    utility_slice_t vsl;
                    vsl.data = src.data + start;
                    vsl.len  = ilen;
                    if (!adr_overkill_is_keyword(ADR_LANG_PERL, vsl)) {
                        char vname[64];
                        size_t vn = (ilen < sizeof(vname) - 1U) ? ilen : (sizeof(vname) - 1U);
                        size_t k;
                        int shadowed = 0;
                        utility_u32_t var_depth = in_for_header ? (block_depth + 1U) : block_depth;
                        memcpy(vname, src.data + start, vn);
                        vname[vn] = '\0';
                        for (k = 0U; k < vcount; ++k) {
                            if (vars[k].depth < var_depth && strcmp(vars[k].name, vname) == 0) {
                                adr_diag_entry_t e;
                                char note[128];
                                int is_err;
                                memset(&e, 0, sizeof(e));
                                adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
                                e.severity  = (utility_u32_t)ADR_SEV_WARNING;
                                e.warn_flag = ADR_WARN_SHADOW;
                                e.line      = iline;
                                e.col       = icol;
                                e.span_len  = (utility_u32_t)vn;
                                e.prev_line = vars[k].line;
                                e.prev_col  = vars[k].col;
                                (void)snprintf(e.message, sizeof(e.message),
                                               "declaration of '%c%s' shadows a previous local",
                                               pending_sigil, vname);
                                (void)snprintf(note, sizeof(note),
                                               "shadowed declaration of '%c%s' is here",
                                               pending_sigil, vname);
                                is_err = adr_diag_emit(out, &e, adr_diag_extract_line(src, e.line),
                                                       note, adr_diag_extract_line(src, e.prev_line),
                                                       werror_mask, use_color);
                                sum.shadow_count++;
                                if (is_err) sum.error_count++;
                                else sum.warning_count++;
                                shadowed = 1;
                                break;
                            }
                        }
                        if (!shadowed && !quiet) {
                            char tag_buf[24];
                            char desc_buf[112];
                            char msg[96];
                            char note[192];
                            adr_perl_infer_decl_shape(src, pos, pending_sigil,
                                                      tag_buf, sizeof(tag_buf),
                                                      desc_buf, sizeof(desc_buf));
                            (void)snprintf(msg, sizeof(msg),
                                           "lexical '%c%s' (%s, scope=%lu, shadows=none)",
                                           pending_sigil, vname, desc_buf, (unsigned long)var_depth);
                            (void)snprintf(note, sizeof(note),
                                           "bytes=[%lu..%lu] len=%lu%s",
                                           (unsigned long)(start > 0U ? start - 1U : start),
                                           (unsigned long)pos,
                                           (unsigned long)(ilen + 1U),
                                           in_for_header ? " (for-loop iterator)" : "");
                            adr_xray_emit_sem(out, file_label, src, ADR_SEV_ENTITY, tag_buf,
                                              iline, (icol > 1U ? icol - 1U : icol),
                                              (utility_u32_t)(ilen + 1U),
                                              msg, note, 0U, 0U, 0U, use_color);
                        }
                        if (vcount < 256U) {
                            adr_copy_str(vars[vcount].name, sizeof(vars[vcount].name), vname);
                            vars[vcount].depth = var_depth;
                            vars[vcount].line  = iline;
                            vars[vcount].col   = icol;
                            vcount++;
                        }
                    }
                    expect_decl_name = 0;
                    expect_sigil_var = 0;
                    expect_term = 0;
                    continue;
                } else {
                    expect_sigil_var = 0;
                }
            }

            if (!quiet && (warn_mask & ADR_WARN_TOKEN) != 0U) {
                utility_slice_t isl;
                char prev[72];
                char msg[96];
                char note[128];
                int is_kw;
                isl.data = src.data + start;
                isl.len  = ilen;
                is_kw = adr_overkill_is_keyword(ADR_LANG_PERL, isl);
                adr_preview_slice(prev, sizeof(prev), src.data + start, ilen);
                (void)snprintf(msg, sizeof(msg), "%s '%s' (%s)",
                               is_kw ? "keyword" : "identifier",
                               prev,
                               is_kw ? "TOK_KEYWORD" : "TOK_IDENT");
                (void)snprintf(note, sizeof(note), "bytes=[%lu..%lu] len=%lu depth=%lu",
                               (unsigned long)start, (unsigned long)pos,
                               (unsigned long)ilen, (unsigned long)dsp);
                adr_xray_emit_ok(out, file_label, src, ADR_WARN_TOKEN, iline, icol,
                                 (utility_u32_t)ilen, msg, note, 0U, 0U, 0U, use_color);
            }

            expect_term = adr_perl_is_term_kw(src.data + start, ilen) ? 1 : 0;
            continue;
        }

        /* 10. Numbers */
        if (adr_perl_is_digit(c)) {
            size_t start = pos;
            utility_u32_t nline = line;
            utility_u32_t ncol  = col;
            while (pos < src.len &&
                   (adr_perl_is_ident_char((unsigned char)src.data[pos]) || src.data[pos] == '.')) {
                adr_perl_step(src.data, &pos, &line, &col);
            }
            sum.token_count++;
            if (!quiet && (warn_mask & ADR_WARN_TOKEN) != 0U) {
                unsigned long val = 0UL;
                unsigned int base = 10U;
                char prev[72];
                char msg[96];
                char note[128];
                adr_parse_num_info(src.data + start, pos - start, &val, &base);
                adr_preview_slice(prev, sizeof(prev), src.data + start, pos - start);
                (void)snprintf(msg, sizeof(msg),
                               "numeric literal '%s' (TOK_NUMBER, dec=%lu, hex=0x%lx, base=%u)",
                               prev, val, val, base);
                (void)snprintf(note, sizeof(note),
                               "bytes=[%lu..%lu] len=%lu signed=0",
                               (unsigned long)start, (unsigned long)pos, (unsigned long)(pos - start));
                adr_xray_emit_ok(out, file_label, src, ADR_WARN_TOKEN, nline, ncol,
                                 (utility_u32_t)(pos - start), msg, note, 0U, 0U, 0U, use_color);
            }
            expect_term = 0;
            expect_sigil_var = 0;
            expect_decl_name = 0;
            continue;
        }

        /* 11. Two-char & single-char operators */
        if (c == '-' && pos + 1U < src.len && src.data[pos + 1U] == '>') {
            size_t start = pos;
            utility_u32_t oline = line;
            utility_u32_t ocol  = col;
            adr_perl_step(src.data, &pos, &line, &col);
            adr_perl_step(src.data, &pos, &line, &col);
            sum.token_count++;
            if (!quiet && (warn_mask & ADR_WARN_OP) != 0U) {
                char note[128];
                (void)snprintf(note, sizeof(note), "bytes=[%lu..%lu] len=2 depth=%lu",
                               (unsigned long)start, (unsigned long)pos, (unsigned long)dsp);
                adr_xray_emit_ok(out, file_label, src, ADR_WARN_OP, oline, ocol, 2U,
                                 "operator '->' (TOK_OP_ARROW, deref/method)", note, 0U, 0U, 0U, use_color);
            }
            expect_term = 0;
            expect_sigil_var = 0;
            expect_decl_name = 0;
            continue;
        }
        if ((c == '=' || c == '!') && pos + 1U < src.len && src.data[pos + 1U] == '~') {
            size_t start = pos;
            utility_u32_t oline = line;
            utility_u32_t ocol  = col;
            adr_perl_step(src.data, &pos, &line, &col);
            adr_perl_step(src.data, &pos, &line, &col);
            sum.token_count++;
            if (!quiet && (warn_mask & ADR_WARN_OP) != 0U) {
                char msg[96];
                char note[128];
                (void)snprintf(msg, sizeof(msg), "operator '%c~' (TOK_OP_BIND, regex bind)", (char)c);
                (void)snprintf(note, sizeof(note), "bytes=[%lu..%lu] len=2 depth=%lu",
                               (unsigned long)start, (unsigned long)pos, (unsigned long)dsp);
                adr_xray_emit_ok(out, file_label, src, ADR_WARN_OP, oline, ocol, 2U,
                                 msg, note, 0U, 0U, 0U, use_color);
            }
            expect_term = 1;
            expect_sigil_var = 0;
            expect_decl_name = 0;
            continue;
        }
        if ((c == '&' && pos + 1U < src.len && src.data[pos + 1U] == '&') ||
            (c == '|' && pos + 1U < src.len && src.data[pos + 1U] == '|') ||
            (c == '=' && pos + 1U < src.len && src.data[pos + 1U] == '>')) {
            size_t start = pos;
            utility_u32_t oline = line;
            utility_u32_t ocol  = col;
            char c2 = src.data[pos + 1U];
            adr_perl_step(src.data, &pos, &line, &col);
            adr_perl_step(src.data, &pos, &line, &col);
            sum.token_count++;
            if (!quiet && (warn_mask & ADR_WARN_OP) != 0U) {
                char msg[96];
                char note[128];
                (void)snprintf(msg, sizeof(msg), "operator '%c%c' (%s)",
                               (char)c, c2,
                               (c == '=' && c2 == '>') ? "TOK_OP_FAT_COMMA" : "TOK_OP_LOGIC");
                (void)snprintf(note, sizeof(note), "bytes=[%lu..%lu] len=2 depth=%lu",
                               (unsigned long)start, (unsigned long)pos, (unsigned long)dsp);
                adr_xray_emit_ok(out, file_label, src, ADR_WARN_OP, oline, ocol, 2U,
                                 msg, note, 0U, 0U, 0U, use_color);
            }
            expect_term = 1;
            expect_sigil_var = 0;
            expect_decl_name = 0;
            continue;
        }

        if (c == ',' || c == ';' || c == '=' || c == '!' || c == '?' || c == ':' ||
            c == '+' || c == '-' || c == '*' || c == '%' || c == '.' || c == '<' ||
            c == '>' || c == '&' || c == '|' || c == '^' || c == '~') {
            size_t start = pos;
            utility_u32_t oline = line;
            utility_u32_t ocol  = col;
            if (c == ';') {
                in_for_header = 0;
                pending_blk_tag[0] = '\0';
            }
            expect_term = 1;
            adr_perl_step(src.data, &pos, &line, &col);
            sum.token_count++;
            if (!quiet && (warn_mask & ADR_WARN_TOKEN) != 0U && (c == ';' || c == ',' || c == '=')) {
                char msg[96];
                char note[128];
                (void)snprintf(msg, sizeof(msg), "punctuation '%c' (TOK_PUNCT)", (char)c);
                (void)snprintf(note, sizeof(note), "bytes=[%lu..%lu] len=1 depth=%lu",
                               (unsigned long)start, (unsigned long)pos, (unsigned long)dsp);
                adr_xray_emit_ok(out, file_label, src, ADR_WARN_TOKEN, oline, ocol, 1U,
                                 msg, note, 0U, 0U, 0U, use_color);
            }
            expect_sigil_var = 0;
            expect_decl_name = 0;
            continue;
        }

        adr_perl_step(src.data, &pos, &line, &col);
        expect_sigil_var = 0;
        expect_decl_name = 0;
    }

    while (dsp > 0U) {
        adr_delim_slot_t *top = &dstack[--dsp];
        adr_diag_entry_t e;
        memset(&e, 0, sizeof(e));
        adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
        e.severity  = (utility_u32_t)ADR_SEV_ERROR;
        e.warn_flag = ADR_WARN_DELIM;
        e.line      = top->line;
        e.col       = top->col;
        e.span_len  = 1U;
        e.bang_tail = 1U;
        (void)snprintf(e.message, sizeof(e.message),
                       "unclosed delimiter '%c' (expected '%c')",
                       top->open_ch, top->close_ch);
        (void)adr_diag_emit(out, &e, adr_diag_extract_line(src, e.line),
                            NULL, empty_sl, werror_mask, use_color);
        sum.error_count++;
    }

    sum.balanced = (sum.error_count == 0U) ? 1U : 0U;
    adr_xray_emit_footer(out, file_label, &sum, warn_mask, use_color);
    if (summary != NULL) {
        *summary = sum;
    }
    return (sum.error_count == 0U) ? 0 : 1;
}

int adr_xray_scan_source(FILE *out,
                         const char *file_label,
                         utility_slice_t src,
                         adr_lang_id_t lang,
                         utility_u32_t warn_mask,
                         utility_u32_t werror_mask,
                         int use_color,
                         adr_scan_summary_t *summary) {
    adr_scan_summary_t sum;
    adr_delim_slot_t dstack[256];
    size_t dsp = 0U;
    adr_scope_var_t vars[256];
    size_t vcount = 0U;
    utility_u32_t block_depth = 0U;
    utility_u32_t delim_errors = 0U;
    utility_lexer_t lex;
    utility_token_t tok;
    utility_diag_t diag;
    int expect_decl_name = 0;
    int quiet = ((warn_mask & ADR_WARN_QUIET) != 0U) ? 1 : 0;
    int semantic = ((warn_mask & ADR_WARN_SEMANTIC) != 0U) ? 1 : 0;
    utility_slice_t empty_sl;

    /* C89 / Lua / sh semantic tracker state */
    int c89_in_typedef = 0;
    char c89_td_kind[16];
    utility_u32_t c89_td_line = 0U;
    utility_u32_t c89_td_col  = 0U;
    int c89_td_saw_fnptr = 0;
    char c89_td_fnptr_name[48];
    utility_u32_t c89_td_fnptr_line = 0U;
    utility_u32_t c89_td_fnptr_col  = 0U;
    utility_u32_t c89_td_fnptr_span = 1U;
    char c89_last_ident[48];
    utility_u32_t c89_last_line = 0U;
    utility_u32_t c89_last_col  = 0U;
    utility_u32_t c89_last_span = 1U;
    char c89_cand_fn[48];
    utility_u32_t c89_cand_fn_line = 0U;
    utility_u32_t c89_cand_fn_col  = 0U;
    utility_u32_t c89_cand_fn_span = 1U;
    int c89_cand_fn_ready = 0;
    int c89_paren_star = 0;
    int c89_extern_state = 0; /* 1=saw extern, 2=saw extern "C" */
    utility_u32_t paren_depth = 0U;
    int lua_expect_fn = 0;

    memset(&sum, 0, sizeof(sum));
    sum.line_count = adr_count_lines(src);
    sum.byte_count = (utility_u32_t)src.len;
    empty_sl.data = "";
    empty_sl.len  = 0U;
    c89_td_kind[0]       = '\0';
    c89_td_fnptr_name[0] = '\0';
    c89_last_ident[0]    = '\0';
    c89_cand_fn[0]       = '\0';

    if (lang == ADR_LANG_AUTO) {
        lang = adr_overkill_detect_lang(file_label, src);
    }

    if (lang == ADR_LANG_PERL) {
        return adr_xray_scan_perl(out, file_label, src, warn_mask, werror_mask,
                                  use_color, summary);
    }

    if (adr_lexer_init(&lex, src, lang, 0) != UTILITY_SUCCESS) {
        return 1;
    }

    for (;;) {
        if (utility_lexer_next(&lex, &tok, &diag) != UTILITY_SUCCESS) {
            adr_diag_entry_t e;
            memset(&e, 0, sizeof(e));
            adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
            e.severity  = (utility_u32_t)ADR_SEV_ERROR;
            e.warn_flag = ADR_WARN_REGEX;
            e.line      = (utility_u32_t)(diag.line ? diag.line : 1U);
            e.col       = (utility_u32_t)(diag.col ? diag.col : 1U);
            e.span_len  = 1U;
            e.bang_tail = 1U;
            adr_copy_str(e.message, sizeof(e.message), diag.msg ? diag.msg : "lexical error");
            (void)adr_diag_emit(out, &e, adr_diag_extract_line(src, e.line),
                                NULL, empty_sl, werror_mask, use_color);
            sum.error_count++;
            break;
        }
        if (tok.kind == UTILITY_TOK_EOF) {
            break;
        }

        sum.token_count++;

        /* Delimiter balance tracking */
        if (tok.kind == UTILITY_TOK_LPAREN || tok.kind == UTILITY_TOK_LBRACKET ||
            tok.kind == UTILITY_TOK_LBRACE) {
            char oc = tok.lexeme.data[0];
            int is_ext_c_brace = (lang == ADR_LANG_C89 && oc == '{' && c89_extern_state == 2) ? 1 : 0;
            c89_extern_state = 0;
            if (tok.kind == UTILITY_TOK_LBRACE && !is_ext_c_brace) {
                block_depth++;
            }
            if (tok.kind == UTILITY_TOK_LPAREN) {
                paren_depth++;
            }
            if (dsp < 256U) {
                int paired = 0;
                memset(&dstack[dsp], 0, sizeof(dstack[dsp]));
                dstack[dsp].open_ch        = oc;
                dstack[dsp].close_ch       = adr_overkill_closing_delim(oc, &paired);
                dstack[dsp].line           = (utility_u32_t)tok.line;
                dstack[dsp].col            = (utility_u32_t)tok.col;
                dstack[dsp].offset             = tok.offset;
                dstack[dsp].start_warnings     = sum.warning_count;
                dstack[dsp].start_errors       = sum.error_count;
                dstack[dsp].start_delim_errors = delim_errors;
                dstack[dsp].is_extern_c        = is_ext_c_brace;

                if (lang == ADR_LANG_C89 && oc == '(' && block_depth == 0U && paren_depth == 1U &&
                    !c89_in_typedef && c89_last_ident[0] != '\0') {
                    adr_copy_str(c89_cand_fn, sizeof(c89_cand_fn), c89_last_ident);
                    c89_cand_fn_line = c89_last_line;
                    c89_cand_fn_col  = c89_last_col;
                    c89_cand_fn_span = c89_last_span;
                    c89_cand_fn_ready = 0;
                }
                if (lang == ADR_LANG_C89 && oc == '{' && !is_ext_c_brace && block_depth == 1U && c89_cand_fn_ready) {
                    adr_copy_str(dstack[dsp].sem_tag, sizeof(dstack[dsp].sem_tag), "func:c89");
                    adr_copy_str(dstack[dsp].sem_name, sizeof(dstack[dsp].sem_name), c89_cand_fn);
                    dstack[dsp].sem_line = c89_cand_fn_line;
                    dstack[dsp].sem_col  = c89_cand_fn_col;
                    dstack[dsp].sem_span = c89_cand_fn_span;
                    c89_cand_fn_ready = 0;
                } else if (lang == ADR_LANG_SH && oc == '{' && block_depth == 1U && c89_last_ident[0] != '\0') {
                    adr_copy_str(dstack[dsp].sem_tag, sizeof(dstack[dsp].sem_tag), "func:sh");
                    adr_copy_str(dstack[dsp].sem_name, sizeof(dstack[dsp].sem_name), c89_last_ident);
                    dstack[dsp].sem_line = c89_last_line;
                    dstack[dsp].sem_col  = c89_last_col;
                    dstack[dsp].sem_span = c89_last_span;
                }
                dsp++;
            }
            if (lang == ADR_LANG_C89 && oc == '(' && c89_in_typedef) {
                c89_paren_star = 1;
            } else {
                c89_paren_star = 0;
            }
            expect_decl_name = 0;
            continue;
        }

        if (tok.kind == UTILITY_TOK_RPAREN || tok.kind == UTILITY_TOK_RBRACKET ||
            tok.kind == UTILITY_TOK_RBRACE) {
            char cc = tok.lexeme.data[0];
            int closing_ext_c = (dsp > 0U && dstack[dsp - 1U].close_ch == cc && dstack[dsp - 1U].is_extern_c) ? 1 : 0;
            c89_extern_state = 0;
            if (tok.kind == UTILITY_TOK_RPAREN && paren_depth > 0U) {
                paren_depth--;
            }
            if (tok.kind == UTILITY_TOK_RBRACE && !closing_ext_c && block_depth > 0U) {
                while (vcount > 0U && vars[vcount - 1U].depth == block_depth) {
                    vcount--;
                }
                block_depth--;
            }
            if (dsp == 0U || dstack[dsp - 1U].close_ch != cc) {
                adr_diag_entry_t e;
                char note[128];
                memset(&e, 0, sizeof(e));
                adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
                e.severity  = (utility_u32_t)ADR_SEV_ERROR;
                e.warn_flag = ADR_WARN_DELIM;
                e.line      = (utility_u32_t)tok.line;
                e.col       = (utility_u32_t)tok.col;
                e.span_len  = 1U;
                e.bang_tail = 1U;
                if (dsp == 0U) {
                    (void)snprintf(e.message, sizeof(e.message), "unexpected closing delimiter '%c'", cc);
                    note[0] = '\0';
                } else {
                    e.prev_line = dstack[dsp - 1U].line;
                    e.prev_col  = dstack[dsp - 1U].col;
                    (void)snprintf(e.message, sizeof(e.message),
                                   "mismatched delimiter '%c' (expected '%c')",
                                   cc, dstack[dsp - 1U].close_ch);
                    (void)snprintf(note, sizeof(note), "opening '%c' was here", dstack[dsp - 1U].open_ch);
                    dsp--;
                }
                (void)adr_diag_emit(out, &e, adr_diag_extract_line(src, e.line),
                                    note[0] ? note : NULL,
                                    e.prev_line ? adr_diag_extract_line(src, e.prev_line) : empty_sl,
                                    werror_mask, use_color);
                sum.error_count++;
                delim_errors++;
            } else {
                adr_delim_slot_t open_slot = dstack[--dsp];
                sum.pair_count++;
                if (lang == ADR_LANG_C89 && cc == ')' && block_depth == 0U && paren_depth == 0U &&
                    !c89_in_typedef && c89_cand_fn[0] != '\0') {
                    c89_cand_fn_ready = 1;
                }
                if (!quiet && semantic && cc == '}' && open_slot.sem_tag[0] != '\0') {
                    char msg[96];
                    char note[192];
                    utility_u32_t fn_errs = sum.error_count - open_slot.start_errors;
                    utility_u32_t fn_warns = sum.warning_count - open_slot.start_warnings;
                    utility_u32_t fn_derrs = delim_errors - open_slot.start_delim_errors;
                    const char *bal_lbl = (fn_derrs > 0U) ? "unbalanced" : "balanced";
                    adr_diag_sev_t fn_sev = ADR_SEV_ENTITY;
                    if (fn_errs > 0U) {
                        fn_sev = ADR_SEV_ERROR;
                        (void)snprintf(msg, sizeof(msg),
                                       "function '%s' (lines %lu..%lu, %s, %lu %s)",
                                       open_slot.sem_name,
                                       (unsigned long)open_slot.sem_line, (unsigned long)tok.line,
                                       bal_lbl, (unsigned long)fn_errs, (fn_errs == 1U) ? "error" : "errors");
                    } else if (fn_warns > 0U) {
                        fn_sev = ADR_SEV_WARNING;
                        (void)snprintf(msg, sizeof(msg),
                                       "function '%s' (lines %lu..%lu, %s, %lu %s)",
                                       open_slot.sem_name,
                                       (unsigned long)open_slot.sem_line, (unsigned long)tok.line,
                                       bal_lbl, (unsigned long)fn_warns, (fn_warns == 1U) ? "warning" : "warnings");
                    } else {
                        (void)snprintf(msg, sizeof(msg),
                                       "function '%s' (lines %lu..%lu, %s)",
                                       open_slot.sem_name,
                                       (unsigned long)open_slot.sem_line, (unsigned long)tok.line,
                                       bal_lbl);
                    }
                    (void)snprintf(note, sizeof(note),
                                   "body closes here (span_lines=%lu, span_bytes=%lu)",
                                   (unsigned long)((utility_u32_t)tok.line >= open_slot.sem_line
                                                   ? (utility_u32_t)tok.line - open_slot.sem_line + 1U : 1U),
                                   (unsigned long)(tok.offset >= open_slot.offset
                                                   ? tok.offset - open_slot.offset + 1U : 1U));
                    adr_xray_emit_sem(out, file_label, src, fn_sev, open_slot.sem_tag,
                                      open_slot.sem_line, open_slot.sem_col, open_slot.sem_span,
                                      msg, note, (utility_u32_t)tok.line, (utility_u32_t)tok.col, 0U, use_color);
                } else if (!quiet && (warn_mask & ADR_WARN_DELIM) != 0U) {
                    char msg[96];
                    char note[192];
                    utility_u32_t span_lines = ((utility_u32_t)tok.line >= open_slot.line)
                                               ? ((utility_u32_t)tok.line - open_slot.line + 1U) : 1U;
                    size_t span_bytes = (tok.offset >= open_slot.offset)
                                        ? (tok.offset - open_slot.offset + 1U) : 1U;
                    (void)snprintf(msg, sizeof(msg),
                                   "delimiter '%c' closes '%c' (%s, depth %lu -> %lu)",
                                   cc, open_slot.open_ch, adr_delim_tok_name(cc),
                                   (unsigned long)(dsp + 1U), (unsigned long)dsp);
                    (void)snprintf(note, sizeof(note),
                                   "matching opening '%c' is here (bytes=[%lu..%lu], span_lines=%lu, span_bytes=%lu)",
                                   open_slot.open_ch,
                                   (unsigned long)open_slot.offset,
                                   (unsigned long)(tok.offset + 1U),
                                   (unsigned long)span_lines,
                                   (unsigned long)span_bytes);
                    adr_xray_emit_ok(out, file_label, src, ADR_WARN_DELIM,
                                     (utility_u32_t)tok.line, (utility_u32_t)tok.col, 1U,
                                     msg, note, open_slot.line, open_slot.col, 1U, use_color);
                }
            }
            c89_paren_star = 0;
            expect_decl_name = 0;
            continue;
        }

        /* C89 Semantic Typedef / Prototype Tracking */
        if (lang == ADR_LANG_C89) {
            if (tok.kind == UTILITY_TOK_IDENT && tok.lexeme.len == 6U &&
                memcmp(tok.lexeme.data, "extern", 6U) == 0) {
                c89_extern_state = 1;
            } else if (c89_extern_state == 1 && tok.kind == UTILITY_TOK_STRING &&
                       tok.lexeme.len == 3U && memcmp(tok.lexeme.data, "\"C\"", 3U) == 0) {
                c89_extern_state = 2;
            } else {
                c89_extern_state = 0;
            }

            if (c89_paren_star == 1 && tok.lexeme.len == 1U && tok.lexeme.data[0] == '*') {
                c89_paren_star = 2;
                c89_td_saw_fnptr = 1;
                adr_copy_str(c89_td_kind, sizeof(c89_td_kind), "fn_ptr");
            } else if (c89_paren_star == 2 && tok.kind == UTILITY_TOK_IDENT) {
                adr_preview_slice(c89_td_fnptr_name, sizeof(c89_td_fnptr_name),
                                  tok.lexeme.data, tok.lexeme.len);
                c89_td_fnptr_line = (utility_u32_t)tok.line;
                c89_td_fnptr_col  = (utility_u32_t)tok.col;
                c89_td_fnptr_span = (utility_u32_t)tok.lexeme.len;
                c89_paren_star = 0;
            } else {
                c89_paren_star = 0;
            }

            if (tok.kind == UTILITY_TOK_IDENT && block_depth == 0U) {
                if (tok.lexeme.len == 7U && memcmp(tok.lexeme.data, "typedef", 7U) == 0) {
                    c89_in_typedef = 1;
                    adr_copy_str(c89_td_kind, sizeof(c89_td_kind), "typedef");
                    c89_td_line = (utility_u32_t)tok.line;
                    c89_td_col  = (utility_u32_t)tok.col;
                    c89_td_saw_fnptr = 0;
                    c89_td_fnptr_name[0] = '\0';
                } else if (c89_in_typedef && tok.lexeme.len == 6U &&
                           memcmp(tok.lexeme.data, "struct", 6U) == 0) {
                    adr_copy_str(c89_td_kind, sizeof(c89_td_kind), "struct");
                } else if (c89_in_typedef && tok.lexeme.len == 4U &&
                           memcmp(tok.lexeme.data, "enum", 4U) == 0) {
                    adr_copy_str(c89_td_kind, sizeof(c89_td_kind), "enum");
                } else if (c89_in_typedef && tok.lexeme.len == 5U &&
                           memcmp(tok.lexeme.data, "union", 5U) == 0) {
                    adr_copy_str(c89_td_kind, sizeof(c89_td_kind), "union");
                }
            }

            if (tok.lexeme.len == 1U && tok.lexeme.data[0] == ';' && block_depth == 0U && paren_depth == 0U) {
                if (c89_in_typedef) {
                    if (!quiet && semantic) {
                        char tag_buf[24];
                        char msg[96];
                        const char *tname;
                        utility_u32_t emit_line;
                        utility_u32_t emit_col;
                        utility_u32_t emit_span;
                        if (c89_td_saw_fnptr && c89_td_fnptr_name[0] != '\0') {
                            tname     = c89_td_fnptr_name;
                            emit_line = c89_td_fnptr_line;
                            emit_col  = c89_td_fnptr_col;
                            emit_span = c89_td_fnptr_span;
                        } else {
                            tname     = c89_last_ident;
                            emit_line = (utility_u32_t)tok.line;
                            emit_col  = (c89_last_line == (utility_u32_t)tok.line) ? c89_last_col : c89_td_col;
                            emit_span = (c89_last_line == (utility_u32_t)tok.line) ? c89_last_span : 7U;
                        }
                        (void)snprintf(tag_buf, sizeof(tag_buf), "type:%s", c89_td_kind);
                        (void)snprintf(msg, sizeof(msg),
                                       "typedef %s '%s' (lines %lu..%lu, balanced)",
                                       c89_td_kind, tname[0] ? tname : "<anon>",
                                       (unsigned long)c89_td_line, (unsigned long)tok.line);
                        adr_xray_emit_sem(out, file_label, src, ADR_SEV_ENTITY, tag_buf,
                                          emit_line, emit_col, emit_span,
                                          msg, "typedef started here",
                                          c89_td_line, c89_td_col, 0U, use_color);
                    }
                    c89_in_typedef = 0;
                    c89_td_saw_fnptr = 0;
                    c89_cand_fn[0] = '\0';
                    c89_cand_fn_ready = 0;
                } else if (c89_cand_fn_ready) {
                    if (!quiet && semantic) {
                        char msg[96];
                        (void)snprintf(msg, sizeof(msg),
                                       "prototype '%s' (lines %lu..%lu, balanced)",
                                       c89_cand_fn,
                                       (unsigned long)c89_cand_fn_line,
                                       (unsigned long)tok.line);
                        adr_xray_emit_sem(out, file_label, src, ADR_SEV_ENTITY, "func:proto",
                                          c89_cand_fn_line, c89_cand_fn_col, c89_cand_fn_span,
                                          msg, "prototype ends here",
                                          (utility_u32_t)tok.line, (utility_u32_t)tok.col, 0U, use_color);
                    }
                    c89_cand_fn[0] = '\0';
                    c89_cand_fn_ready = 0;
                }
            }
        }

        /* Track last non-keyword identifier for C89 / sh */
        if (tok.kind == UTILITY_TOK_IDENT && !adr_overkill_is_keyword(lang, tok.lexeme)) {
            adr_preview_slice(c89_last_ident, sizeof(c89_last_ident), tok.lexeme.data, tok.lexeme.len);
            c89_last_line = (utility_u32_t)tok.line;
            c89_last_col  = (utility_u32_t)tok.col;
            c89_last_span = (utility_u32_t)tok.lexeme.len;
        }

        /* Lua function semantic tracking */
        if (lang == ADR_LANG_LUA && tok.kind == UTILITY_TOK_IDENT) {
            if (lua_expect_fn && !adr_overkill_is_keyword(ADR_LANG_LUA, tok.lexeme)) {
                if (!quiet && semantic) {
                    char fn[48];
                    char msg[96];
                    adr_preview_slice(fn, sizeof(fn), tok.lexeme.data, tok.lexeme.len);
                    (void)snprintf(msg, sizeof(msg), "function '%s' (Lua)", fn);
                    adr_xray_emit_sem(out, file_label, src, ADR_SEV_ENTITY, "func:lua",
                                      (utility_u32_t)tok.line, (utility_u32_t)tok.col,
                                      (utility_u32_t)tok.lexeme.len, msg, NULL, 0U, 0U, 0U, use_color);
                }
                lua_expect_fn = 0;
            } else if (tok.lexeme.len == 8U && memcmp(tok.lexeme.data, "function", 8U) == 0) {
                lua_expect_fn = 1;
            }
        }

        /* Scoped -Wshadow detection across C89 (inside bodies) & Lua */
        if ((warn_mask & ADR_WARN_SHADOW) != 0U || semantic) {
            if (lang == ADR_LANG_LUA && tok.kind == UTILITY_TOK_IDENT &&
                tok.lexeme.len == 5U && memcmp(tok.lexeme.data, "local", 5U) == 0) {
                expect_decl_name = 1;
                continue;
            }
            if (lang == ADR_LANG_C89 && block_depth > 0U && paren_depth == 0U &&
                tok.kind == UTILITY_TOK_IDENT && adr_is_c89_type_starter(tok.lexeme)) {
                expect_decl_name = 1;
                continue;
            }
            if (expect_decl_name && tok.kind == UTILITY_TOK_IDENT &&
                !adr_overkill_is_keyword(lang, tok.lexeme)) {
                char vname[64];
                size_t vn = (tok.lexeme.len < sizeof(vname) - 1U) ? tok.lexeme.len : (sizeof(vname) - 1U);
                size_t k;
                int shadowed = 0;
                memcpy(vname, tok.lexeme.data, vn);
                vname[vn] = '\0';

                for (k = 0U; k < vcount; ++k) {
                    if (vars[k].depth < block_depth && strcmp(vars[k].name, vname) == 0) {
                        adr_diag_entry_t e;
                        char note[128];
                        int is_err;
                        memset(&e, 0, sizeof(e));
                        adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
                        e.severity  = (utility_u32_t)ADR_SEV_WARNING;
                        e.warn_flag = ADR_WARN_SHADOW;
                        e.line      = (utility_u32_t)tok.line;
                        e.col       = (utility_u32_t)tok.col;
                        e.span_len  = (utility_u32_t)vn;
                        e.prev_line = vars[k].line;
                        e.prev_col  = vars[k].col;
                        (void)snprintf(e.message, sizeof(e.message),
                                       "declaration of '%s' shadows a previous local", vname);
                        (void)snprintf(note, sizeof(note), "shadowed declaration of '%s' is here", vname);
                        is_err = adr_diag_emit(out, &e, adr_diag_extract_line(src, e.line),
                                               note, adr_diag_extract_line(src, e.prev_line),
                                               werror_mask, use_color);
                        sum.shadow_count++;
                        if (is_err) sum.error_count++;
                        else sum.warning_count++;
                        shadowed = 1;
                        break;
                    }
                }
                if (!shadowed && !quiet && (lang == ADR_LANG_LUA || (warn_mask & ADR_WARN_TOKEN) != 0U)) {
                    char msg[96];
                    char note[128];
                    (void)snprintf(msg, sizeof(msg),
                                   "local '%s' (scope=%lu, shadows=none)",
                                   vname, (unsigned long)block_depth);
                    (void)snprintf(note, sizeof(note),
                                   "bytes=[%lu..%lu] len=%lu",
                                   (unsigned long)tok.offset,
                                   (unsigned long)(tok.offset + tok.lexeme.len),
                                   (unsigned long)tok.lexeme.len);
                    adr_xray_emit_sem(out, file_label, src, ADR_SEV_ENTITY, "data:local",
                                      (utility_u32_t)tok.line, (utility_u32_t)tok.col,
                                      (utility_u32_t)vn, msg, note, 0U, 0U, 0U, use_color);
                }
                if (vcount < 256U) {
                    adr_copy_str(vars[vcount].name, sizeof(vars[vcount].name), vname);
                    vars[vcount].depth = block_depth;
                    vars[vcount].line  = (utility_u32_t)tok.line;
                    vars[vcount].col   = (utility_u32_t)tok.col;
                    vcount++;
                }
                expect_decl_name = 0;
                continue;
            }
            if (tok.kind == UTILITY_TOK_IDENT && tok.lexeme.len == 2U &&
                memcmp(tok.lexeme.data, "do", 2U) == 0 && lang == ADR_LANG_LUA) {
                block_depth++;
            } else if (tok.kind == UTILITY_TOK_IDENT && tok.lexeme.len == 3U &&
                       memcmp(tok.lexeme.data, "end", 3U) == 0 && lang == ADR_LANG_LUA) {
                if (block_depth > 0U) {
                    while (vcount > 0U && vars[vcount - 1U].depth == block_depth) vcount--;
                    block_depth--;
                }
            }
            if (tok.lexeme.len == 1U && tok.lexeme.data[0] != '*') {
                expect_decl_name = 0;
            }
        }

        if (!quiet && (warn_mask & ADR_WARN_TOKEN) != 0U) {
            char prev[72];
            char msg[96];
            char note[128];
            adr_preview_slice(prev, sizeof(prev), tok.lexeme.data, tok.lexeme.len);
            if (tok.kind == UTILITY_TOK_NUMBER) {
                unsigned long val = 0UL;
                unsigned int base = 10U;
                adr_parse_num_info(tok.lexeme.data, tok.lexeme.len, &val, &base);
                (void)snprintf(msg, sizeof(msg),
                               "numeric literal '%s' (TOK_NUMBER, dec=%lu, hex=0x%lx, base=%u)",
                               prev, val, val, base);
            } else if (tok.kind == UTILITY_TOK_STRING) {
                (void)snprintf(msg, sizeof(msg), "string literal '%s' (TOK_STRING, len=%lu)",
                               prev, (unsigned long)tok.lexeme.len);
            } else if (tok.kind == UTILITY_TOK_IDENT) {
                int is_kw = adr_overkill_is_keyword(lang, tok.lexeme);
                (void)snprintf(msg, sizeof(msg), "%s '%s' (%s)",
                               is_kw ? "keyword" : "identifier", prev,
                               is_kw ? "TOK_KEYWORD" : "TOK_IDENT");
            } else {
                (void)snprintf(msg, sizeof(msg), "token '%s' (TOK_OP)", prev);
            }
            (void)snprintf(note, sizeof(note), "bytes=[%lu..%lu] len=%lu depth=%lu",
                           (unsigned long)tok.offset,
                           (unsigned long)(tok.offset + tok.lexeme.len),
                           (unsigned long)tok.lexeme.len,
                           (unsigned long)dsp);
            adr_xray_emit_ok(out, file_label, src, ADR_WARN_TOKEN,
                             (utility_u32_t)tok.line, (utility_u32_t)tok.col,
                             (utility_u32_t)tok.lexeme.len, msg, note, 0U, 0U, 0U, use_color);
        }
    }

    while (dsp > 0U) {
        adr_delim_slot_t *top = &dstack[--dsp];
        adr_diag_entry_t e;
        memset(&e, 0, sizeof(e));
        adr_copy_str(e.file, sizeof(e.file), file_label ? file_label : "<stdin>");
        e.severity  = (utility_u32_t)ADR_SEV_ERROR;
        e.warn_flag = ADR_WARN_DELIM;
        e.line      = top->line;
        e.col       = top->col;
        e.span_len  = 1U;
        e.bang_tail = 1U;
        (void)snprintf(e.message, sizeof(e.message),
                       "unclosed delimiter '%c' (expected '%c')",
                       top->open_ch, top->close_ch);
        (void)adr_diag_emit(out, &e, adr_diag_extract_line(src, e.line),
                            NULL, empty_sl, werror_mask, use_color);
        sum.error_count++;
    }

    sum.balanced = (sum.error_count == 0U) ? 1U : 0U;
    adr_xray_emit_footer(out, file_label, &sum, warn_mask, use_color);
    if (summary != NULL) {
        *summary = sum;
    }
    return (sum.error_count == 0U) ? 0 : 1;
}
