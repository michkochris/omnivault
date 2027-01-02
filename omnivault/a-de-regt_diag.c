/******************************************************************************
 * Filename:    a-de-regt_diag.c
 * Author:      Christopher Michko <michkochris@gmail.com>
 * Description: Classic Linux GCC `-Werror` / `-Wshadow` / `-Wundef` / `-Wunused`
 *              / `-Wregex` Diagnostic Emitter (ZERO ASCII boxes; flat
 *              file:line:col + ^~~~ carets + note: back-links).
 *              Pure ANSI C89, Zero getenv(), Zero <ctype.h>, Zero External Libs.
 * LICENSE:     GPLv3
 ******************************************************************************/

#include "a-de-regt_diag.h"

const char *adr_diag_warn_name(utility_u32_t warn_flag) {
    if ((warn_flag & ADR_WARN_SHADOW) != 0U) return "shadow";
    if ((warn_flag & ADR_WARN_UNDEF)  != 0U) return "undef";
    if ((warn_flag & ADR_WARN_UNUSED) != 0U) return "unused";
    if ((warn_flag & ADR_WARN_REGEX)  != 0U) return "regex";
    if ((warn_flag & ADR_WARN_TOKEN)  != 0U) return "token";
    if ((warn_flag & ADR_WARN_DELIM)  != 0U) return "delim";
    if ((warn_flag & ADR_WARN_SIGIL)  != 0U) return "sigil";
    if ((warn_flag & ADR_WARN_OP)     != 0U) return "op";
    return NULL;
}

utility_slice_t adr_diag_extract_line(utility_slice_t full_src, utility_u32_t target_line) {
    utility_slice_t out;
    utility_u32_t cur_line = 1U;
    size_t i = 0U;
    size_t start = 0U;

    out.data = "";
    out.len  = 0U;
    if (full_src.data == NULL || full_src.len == 0U || target_line == 0U) {
        return out;
    }

    while (i < full_src.len) {
        if (cur_line == target_line) {
            size_t end = i;
            while (end < full_src.len && full_src.data[end] != '\n' && full_src.data[end] != '\r') {
                end++;
            }
            out.data = full_src.data + start;
            out.len  = end - start;
            return out;
        }
        if (full_src.data[i] == '\n') {
            cur_line++;
            start = i + 1U;
        }
        i++;
    }
    return out;
}

static void adr_emit_source_caret(FILE *out,
                                  const adr_palette_t *pal,
                                  utility_u32_t line_no,
                                  utility_u32_t col_no,
                                  utility_u32_t span_len,
                                  int bang_tail,
                                  const char *caret_col,
                                  utility_slice_t src_line) {
    utility_u32_t k;
    utility_u32_t lead = (col_no > 0U) ? (col_no - 1U) : 0U;
    utility_u32_t tildes;

    if (src_line.data == NULL || src_line.len == 0U) {
        return;
    }

    fprintf(out, "%s%5lu | %s", pal->blue, (unsigned long)line_no, pal->reset);
    (void)fwrite(src_line.data, 1U, src_line.len, out);
    fputc('\n', out);

    fprintf(out, "%s      | %s", pal->blue, pal->reset);
    for (k = 0U; k < lead; ++k) {
        if (k < src_line.len && src_line.data[k] == '\t') {
            fputc('\t', out);
        } else {
            fputc(' ', out);
        }
    }

    if (caret_col != NULL && caret_col[0] != '\0') {
        fputs(caret_col, out);
    }
    fputc('^', out);
    tildes = (span_len > 1U) ? (span_len - 1U) : 0U;
    if (bang_tail && tildes > 0U) {
        tildes--;
    }
    for (k = 0U; k < tildes; ++k) {
        fputc('~', out);
    }
    if (bang_tail) {
        fputc('!', out);
    }
    if (caret_col != NULL && caret_col[0] != '\0') {
        fputs(pal->reset, out);
    }
    fputc('\n', out);
}

int adr_diag_emit_full(FILE *out,
                       const adr_diag_entry_t *e,
                       utility_slice_t src_line,
                       const char *note_msg,
                       utility_slice_t prev_src_line,
                       utility_u32_t note_span_len,
                       utility_u32_t werror_mask,
                       int use_color) {
    const adr_palette_t *pal = adr_palette_get(use_color);
    adr_diag_sev_t eff_sev;
    int escalated = 0;
    const char *sev_label;
    const char *sev_col;
    const char *wname;
    const char *fname;

    if (out == NULL || e == NULL) {
        return 0;
    }

    eff_sev = (adr_diag_sev_t)e->severity;
    if (eff_sev == ADR_SEV_WARNING && e->warn_flag != ADR_WARN_NONE &&
        (werror_mask & e->warn_flag) != 0U) {
        eff_sev   = ADR_SEV_ERROR;
        escalated = 1;
    }

    if (eff_sev == ADR_SEV_ERROR) {
        sev_label = "error";
        sev_col   = pal->red;
    } else if (eff_sev == ADR_SEV_WARNING) {
        sev_label = "warning";
        sev_col   = pal->purple;
    } else if (eff_sev == ADR_SEV_ENTITY) {
        sev_label = "ok";
        sev_col   = pal->green;
    } else if (eff_sev == ADR_SEV_OK) {
        sev_label = "ok";
        sev_col   = pal->cyan;
    } else {
        sev_label = "note";
        sev_col   = pal->blue;
    }

    fname = (e->file[0] != '\0') ? e->file : "<stdin>";
    wname = adr_diag_warn_name(e->warn_flag);

    fprintf(out, "%s%s:%lu:%lu:%s %s%s:%s %s",
            pal->white, fname, (unsigned long)e->line, (unsigned long)e->col, pal->reset,
            sev_col, sev_label, pal->reset,
            e->message);

    if (wname != NULL &&
        (eff_sev == ADR_SEV_WARNING || eff_sev == ADR_SEV_ERROR || eff_sev == ADR_SEV_OK)) {
        fprintf(out, " %s[%s%s]%s",
                sev_col,
                escalated ? "-Werror=" : "-W",
                wname,
                pal->reset);
    }
    fputc('\n', out);

    adr_emit_source_caret(out, pal, e->line, e->col, e->span_len,
                          (int)e->bang_tail, sev_col, src_line);

    if (note_msg != NULL && note_msg[0] != '\0') {
        utility_u32_t nl = (e->prev_line > 0U) ? e->prev_line : e->line;
        utility_u32_t nc = (e->prev_col > 0U) ? e->prev_col : e->col;
        utility_u32_t nspan = (note_span_len > 0U) ? note_span_len : e->span_len;
        fprintf(out, "%s%s:%lu:%lu:%s %snote:%s %s\n",
                pal->white, fname, (unsigned long)nl, (unsigned long)nc, pal->reset,
                pal->cyan, pal->reset, note_msg);
        if (prev_src_line.data != NULL && prev_src_line.len > 0U) {
            adr_emit_source_caret(out, pal, nl, nc, nspan, 0, pal->blue, prev_src_line);
        }
    }

    return (eff_sev == ADR_SEV_ERROR) ? 1 : 0;
}

int adr_diag_emit_semantic(FILE *out,
                           const adr_diag_entry_t *e,
                           const char *tag_label,
                           utility_slice_t src_line,
                           const char *note_msg,
                           utility_slice_t prev_src_line,
                           utility_u32_t note_span_len,
                           int use_color) {
    const adr_palette_t *pal = adr_palette_get(use_color);
    adr_diag_sev_t sev;
    const char *sev_col;
    const char *sev_lbl;
    const char *fname;

    if (out == NULL || e == NULL) {
        return 0;
    }

    sev = (adr_diag_sev_t)e->severity;
    if (sev == ADR_SEV_ERROR) {
        sev_col = pal->red;
        sev_lbl = "fail";
    } else if (sev == ADR_SEV_WARNING) {
        sev_col = pal->purple;
        sev_lbl = "warning";
    } else if (sev == ADR_SEV_ENTITY) {
        sev_col = pal->green;
        sev_lbl = "ok";
    } else {
        sev_col = pal->cyan;
        sev_lbl = "ok";
    }
    fname = (e->file[0] != '\0') ? e->file : "<stdin>";

    fprintf(out, "%s%s:%lu:%lu:%s %s%s:%s %s",
            pal->white, fname, (unsigned long)e->line, (unsigned long)e->col, pal->reset,
            sev_col, sev_lbl, pal->reset,
            e->message);
    if (tag_label != NULL && tag_label[0] != '\0') {
        fprintf(out, " %s[%s]%s", sev_col, tag_label, pal->reset);
    }
    fputc('\n', out);

    adr_emit_source_caret(out, pal, e->line, e->col, e->span_len, 0, sev_col, src_line);

    if (note_msg != NULL && note_msg[0] != '\0') {
        utility_u32_t nl = (e->prev_line > 0U) ? e->prev_line : e->line;
        utility_u32_t nc = (e->prev_col > 0U) ? e->prev_col : e->col;
        utility_u32_t nspan = (note_span_len > 0U) ? note_span_len : e->span_len;
        fprintf(out, "%s%s:%lu:%lu:%s %snote:%s %s\n",
                pal->white, fname, (unsigned long)nl, (unsigned long)nc, pal->reset,
                pal->cyan, pal->reset, note_msg);
        if (prev_src_line.data != NULL && prev_src_line.len > 0U) {
            adr_emit_source_caret(out, pal, nl, nc, nspan, 0, pal->blue, prev_src_line);
        }
    }
    return 0;
}

int adr_diag_emit(FILE *out,
                  const adr_diag_entry_t *e,
                  utility_slice_t src_line,
                  const char *note_msg,
                  utility_slice_t prev_src_line,
                  utility_u32_t werror_mask,
                  int use_color) {
    return adr_diag_emit_full(out, e, src_line, note_msg, prev_src_line,
                              (e != NULL) ? e->span_len : 1U, werror_mask, use_color);
}
