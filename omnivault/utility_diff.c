/******************************************************************************
- Filename:    utility_diff.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-29
- Description: Layer 0 Gen 2 Bounded Triangular Myers O(ND) Unified Diff
               Generator & Fail-Closed Confined Unified Patch Applier
               (Pure ANSI C89, Zero Direct Heap, Zero I/O, Zero <ctype.h>).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_diff.h"

/* Compile-time C89 structural invariants */
UTILITY_STATIC_ASSERT(sizeof(utility_i32_t) == 4U, diff_i32_size_4);
UTILITY_STATIC_ASSERT(sizeof(utility_u32_t) == 4U, diff_u32_size_4);
UTILITY_STATIC_ASSERT(sizeof(utility_diff_opts_t) >= 4U * sizeof(size_t) + 8U, diff_opts_min);
UTILITY_STATIC_ASSERT(sizeof(utility_diff_stats_t) >= 6U * sizeof(size_t) + 8U, diff_stats_min);
UTILITY_STATIC_ASSERT(sizeof(utility_patch_opts_t) >= 4U * sizeof(size_t) + 8U, patch_opts_min);
UTILITY_STATIC_ASSERT(sizeof(utility_patch_result_t) >= 5U * sizeof(size_t) + 8U, patch_res_min);

/* --- Internal Line Ending & Edit Operation Tags --- */
#define DIFF_EOL_NONE   ((unsigned char)0U)
#define DIFF_EOL_LF     ((unsigned char)1U)
#define DIFF_EOL_CRLF   ((unsigned char)2U)

#define DIFF_OP_EQUAL   ((unsigned char)0U)
#define DIFF_OP_DELETE  ((unsigned char)1U)
#define DIFF_OP_INSERT  ((unsigned char)2U)

#define DIFF_HLINE_CTX  ((unsigned char)0U)
#define DIFF_HLINE_DEL  ((unsigned char)1U)
#define DIFF_HLINE_ADD  ((unsigned char)2U)

static const char g_no_newline_marker[] = "\\ No newline at end of file";
#define DIFF_NO_NEWLINE_LEN ((size_t)27U)

typedef struct {
    utility_slice_t content;
    unsigned char   eol;
    unsigned char   pad0;
    unsigned char   pad1;
    unsigned char   pad2;
} diff_line_t;

typedef struct {
    size_t op_start;
    size_t op_end;
    size_t old_idx;
    size_t old_count;
    size_t new_idx;
    size_t new_count;
} diff_hunk_span_t;

typedef struct {
    utility_slice_t content;
    unsigned char   kind;
    unsigned char   eol;
    unsigned char   pad0;
    unsigned char   pad1;
} patch_hunk_line_t;

typedef struct {
    size_t             old_start;
    size_t             old_count;
    size_t             new_start;
    size_t             new_count;
    size_t             old_idx;
    size_t             line_offset;
    size_t             line_count;
    size_t             header_line_no;
    size_t             apply_base_start;
    size_t             apply_base_end;
    size_t             trim_lead;
    size_t             trim_trail;
    size_t             fuzz_used;
    unsigned char      applied;
    unsigned char      pad0;
    unsigned char      pad1;
    unsigned char      pad2;
} patch_hunk_t;

typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
} diff_writer_t;

/* ============================================================================
 * Internal Pure-C89 Helpers (Zero I/O, Zero <ctype.h>, Zero errno)
 * ========================================================================== */

static void diff_set_diag(
    utility_diag_t *diag,
    utility_error_t code,
    size_t line,
    size_t col,
    size_t offset,
    const char *msg
) {
    if (diag) {
        utility_diag_set(diag, code, line, col, offset, msg);
    }
}

static size_t diff_u64_decimal_len(size_t val) {
    size_t digits = 1U;
    while (val >= 10U) {
        val /= 10U;
        digits++;
    }
    return digits;
}

static size_t diff_format_size(char *dst, size_t val) {
    char tmp[32];
    size_t n = 0U;
    size_t i;

    if (val == 0U) {
        dst[0] = '0';
        return 1U;
    }
    while (val > 0U && n < sizeof(tmp)) {
        tmp[n++] = (char)('0' + (val % 10U));
        val /= 10U;
    }
    for (i = 0U; i < n; i++) {
        dst[i] = tmp[n - 1U - i];
    }
    return n;
}

static utility_error_t diff_parse_decimal(
    const char *s,
    size_t len,
    size_t *pos_io,
    size_t *out_val
) {
    size_t pos;
    size_t acc = 0U;
    size_t digits = 0U;

    if (!s || !pos_io || !out_val) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    pos = *pos_io;
    while (pos < len) {
        unsigned char c = (unsigned char)s[pos];
        size_t mul_val = 0U;
        size_t add_val = 0U;
        if (c < (unsigned char)'0' || c > (unsigned char)'9') {
            break;
        }
        if (utility_sec_mul_size(acc, 10U, &mul_val) != UTILITY_SUCCESS) {
            return UTILITY_ERR_SEC_OVERFLOW;
        }
        if (utility_sec_add_size(mul_val, (size_t)(c - (unsigned char)'0'), &add_val) != UTILITY_SUCCESS) {
            return UTILITY_ERR_SEC_OVERFLOW;
        }
        acc = add_val;
        pos++;
        digits++;
    }
    if (digits == 0U) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    *pos_io = pos;
    *out_val = acc;
    return UTILITY_SUCCESS;
}

static int diff_line_eq(const diff_line_t *a, const diff_line_t *b) {
    if (a->eol != b->eol) {
        return 0;
    }
    return utility_slice_eq(a->content, b->content);
}

static int diff_line_matches_patch(const diff_line_t *base_line, const patch_hunk_line_t *hline) {
    if (base_line->eol != hline->eol) {
        return 0;
    }
    return utility_slice_eq(base_line->content, hline->content);
}

static utility_error_t diff_writer_append_bytes(diff_writer_t *w, const char *data, size_t n) {
    size_t next_len = 0U;
    if (n == 0U) {
        return UTILITY_SUCCESS;
    }
    if (utility_sec_add_size(w->len, n, &next_len) != UTILITY_SUCCESS) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }
    if (next_len > w->cap) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }
    memcpy(w->buf + w->len, data, n);
    w->len = next_len;
    return UTILITY_SUCCESS;
}

static utility_error_t diff_writer_append_char(diff_writer_t *w, char c) {
    if (w->len >= w->cap) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }
    w->buf[w->len++] = c;
    return UTILITY_SUCCESS;
}

static utility_error_t diff_writer_append_size(diff_writer_t *w, size_t val) {
    char tmp[32];
    size_t n = diff_format_size(tmp, val);
    return diff_writer_append_bytes(w, tmp, n);
}

static utility_error_t diff_writer_append_eol(diff_writer_t *w, unsigned char eol) {
    if (eol == DIFF_EOL_CRLF) {
        return diff_writer_append_bytes(w, "\r\n", 2U);
    }
    if (eol == DIFF_EOL_LF) {
        return diff_writer_append_char(w, '\n');
    }
    return UTILITY_SUCCESS;
}

static utility_error_t diff_writer_append_diff_line(
    diff_writer_t *w,
    char prefix,
    utility_slice_t content,
    unsigned char eol
) {
    utility_error_t rc;
    rc = diff_writer_append_char(w, prefix);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }
    rc = diff_writer_append_bytes(w, content.data, content.len);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }
    if (eol == DIFF_EOL_CRLF) {
        return diff_writer_append_bytes(w, "\r\n", 2U);
    }
    if (eol == DIFF_EOL_LF) {
        return diff_writer_append_char(w, '\n');
    }
    /* DIFF_EOL_NONE: terminate diff line with LF and emit explicit marker line */
    rc = diff_writer_append_char(w, '\n');
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }
    rc = diff_writer_append_bytes(w, g_no_newline_marker, DIFF_NO_NEWLINE_LEN);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }
    return diff_writer_append_char(w, '\n');
}

static utility_error_t diff_calc_diff_line_bytes(
    utility_slice_t content,
    unsigned char eol,
    size_t *acc_io
) {
    size_t add = 0U;
    size_t extra = 0U;
    if (eol == DIFF_EOL_CRLF) {
        extra = 3U; /* prefix + "\r\n" */
    } else if (eol == DIFF_EOL_LF) {
        extra = 2U; /* prefix + "\n" */
    } else {
        extra = 2U + DIFF_NO_NEWLINE_LEN + 1U; /* prefix + "\n" + marker + "\n" */
    }
    if (utility_sec_add_size(content.len, extra, &add) != UTILITY_SUCCESS) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }
    return utility_sec_add_size(*acc_io, add, acc_io);
}

/*
 * Two-pass NUL-rejecting line splitter (allocates exact line array in scratch_arena).
 */
static utility_error_t diff_split_lines(
    utility_slice_t text,
    size_t max_lines,
    utility_arena_t *scratch_arena,
    diff_line_t **out_lines,
    size_t *out_count,
    utility_diag_t *diag
) {
    size_t i;
    size_t line_no = 1U;
    size_t col_no = 1U;
    size_t line_start = 0U;
    size_t count = 0U;
    diff_line_t *lines = NULL;
    void *mem = NULL;
    utility_error_t rc;

    if (!utility_slice_is_valid(text)) {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, 0U, 0U, 0U, "invalid byte slice");
        return UTILITY_ERROR_INVALID_INPUT;
    }

    /* Pass 1: fail-closed binary NUL scan + exact line count */
    for (i = 0U; i < text.len; i++) {
        unsigned char c = (unsigned char)text.data[i];
        if (c == 0U) {
            diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, line_no, col_no, i, "binary NUL byte rejected");
            return UTILITY_ERROR_INVALID_INPUT;
        }
        if (c == (unsigned char)'\n') {
            count++;
            if (count > max_lines) {
                diff_set_diag(diag, UTILITY_ERR_SEC_BOMB_CAP, line_no, col_no, i, "line count exceeds cap");
                return UTILITY_ERR_SEC_BOMB_CAP;
            }
            line_start = i + 1U;
            line_no++;
            col_no = 1U;
        } else {
            col_no++;
        }
    }
    if (line_start < text.len) {
        count++;
        if (count > max_lines) {
            diff_set_diag(diag, UTILITY_ERR_SEC_BOMB_CAP, line_no, col_no, text.len, "line count exceeds cap");
            return UTILITY_ERR_SEC_BOMB_CAP;
        }
    }

    if (count == 0U) {
        *out_lines = NULL;
        *out_count = 0U;
        return UTILITY_SUCCESS;
    }

    rc = utility_arena_calloc(scratch_arena, count, sizeof(diff_line_t), &mem);
    if (rc != UTILITY_SUCCESS) {
        diff_set_diag(diag, rc, 0U, 0U, 0U, "scratch arena exhausted splitting lines");
        return rc;
    }
    lines = (diff_line_t *)mem;

    /* Pass 2: populate non-owning line slices and EOL tags */
    line_start = 0U;
    count = 0U;
    for (i = 0U; i < text.len; i++) {
        if (text.data[i] == '\n') {
            size_t clen = i - line_start;
            unsigned char eol = DIFF_EOL_LF;
            if (clen > 0U && text.data[i - 1U] == '\r') {
                clen--;
                eol = DIFF_EOL_CRLF;
            }
            lines[count].content.data = (clen > 0U) ? (text.data + line_start) : NULL;
            lines[count].content.len = clen;
            lines[count].eol = eol;
            count++;
            line_start = i + 1U;
        }
    }
    if (line_start < text.len) {
        size_t clen = text.len - line_start;
        lines[count].content.data = text.data + line_start;
        lines[count].content.len = clen;
        lines[count].eol = DIFF_EOL_NONE;
        count++;
    }

    *out_lines = lines;
    *out_count = count;
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * Public Option Defaults
 * ========================================================================== */

void utility_diff_opts_defaults(utility_diff_opts_t *opts) {
    if (!opts) {
        return;
    }
    memset(opts, 0, sizeof(*opts));
    opts->old_label.data    = "a";
    opts->old_label.len     = 1U;
    opts->new_label.data    = "b";
    opts->new_label.len     = 1U;
    opts->context_lines     = UTILITY_DIFF_DEFAULT_CONTEXT;
    opts->max_edit_distance = UTILITY_DIFF_DEFAULT_MAX_EDIT_DIST;
    opts->max_lines         = UTILITY_DIFF_DEFAULT_MAX_LINES;
    opts->flags             = UTILITY_DIFF_NONE;
    opts->reserved          = 0U;
}

void utility_patch_opts_defaults(utility_patch_opts_t *opts) {
    if (!opts) {
        return;
    }
    memset(opts, 0, sizeof(*opts));
    opts->strip_components = 0U;
    opts->max_fuzz         = 0U;
    opts->max_lines        = UTILITY_DIFF_DEFAULT_MAX_LINES;
    opts->max_hunks        = UTILITY_DIFF_DEFAULT_MAX_HUNKS;
    opts->flags            = UTILITY_PATCH_NONE;
    opts->reserved         = 0U;
}

/* ============================================================================
 * Fail-Closed Path Confinement & Symlink-Swap Gate
 * ========================================================================== */

static utility_error_t diff_validate_strict_segments(
    const char *path,
    size_t len,
    size_t *out_comp_count
) {
    size_t i;
    size_t seg_start = 0U;
    size_t comp_count = 0U;

    if (!path || len == 0U) {
        return UTILITY_ERR_SEC_TRAVERSAL;
    }
    /* Explicit +2B headroom for "/_" leaf probe near UTILITY_MAX_PATH_LEN */
    if (len >= UTILITY_MAX_PATH_LEN - 2U) {
        return UTILITY_ERR_SEC_TRAVERSAL;
    }
    /* Reject leading '/' BEFORE -pN */
    if (path[0] == '/') {
        return UTILITY_ERR_SEC_TRAVERSAL;
    }
    /* Reject trailing '/' (directory target) */
    if (path[len - 1U] == '/') {
        return UTILITY_ERR_SEC_TRAVERSAL;
    }

    for (i = 0U; i < len; i++) {
        unsigned char c = (unsigned char)path[i];
        if (c == 0U || c < 0x20U || c == 0x7FU || c == (unsigned char)'\\') {
            return UTILITY_ERR_SEC_TRAVERSAL;
        }
    }

    for (i = 0U; i <= len; i++) {
        if (i == len || path[i] == '/') {
            size_t seg_len = i - seg_start;
            /* Reject empty '//' segments, '.' segments, and '..' segments */
            if (seg_len == 0U) {
                return UTILITY_ERR_SEC_TRAVERSAL;
            }
            if (seg_len == 1U && path[seg_start] == '.') {
                return UTILITY_ERR_SEC_TRAVERSAL;
            }
            if (seg_len == 2U && path[seg_start] == '.' && path[seg_start + 1U] == '.') {
                return UTILITY_ERR_SEC_TRAVERSAL;
            }
            comp_count++;
            seg_start = i + 1U;
        }
    }

    if (out_comp_count) {
        *out_comp_count = comp_count;
    }
    return UTILITY_SUCCESS;
}

utility_error_t utility_diff_resolve_target_path(
    utility_slice_t raw_path,
    size_t strip_components,
    const utility_sec_symlink_table_t *symlinks,
    utility_arena_t *out_arena,
    utility_slice_t *out_path,
    utility_diag_t *diag
) {
    utility_error_t rc;
    size_t comp_count = 0U;
    size_t stripped_start = 0U;
    size_t skipped = 0U;
    size_t i;
    utility_slice_t stripped;
    char probe[UTILITY_MAX_PATH_LEN];

    if (diag) {
        utility_diag_clear(diag);
    }
    if (!out_arena || !out_path) {
        diff_set_diag(diag, UTILITY_ERROR_NULL_POINTER, 0U, 0U, 0U, "null output argument");
        return UTILITY_ERROR_NULL_POINTER;
    }
    *out_path = utility_slice_empty();

    if (!utility_slice_is_valid(raw_path)) {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, 0U, 0U, 0U, "invalid raw path slice");
        return UTILITY_ERROR_INVALID_INPUT;
    }

    /* Fail closed when symlink table is missing */
    if (!symlinks) {
        diff_set_diag(diag, UTILITY_ERR_SEC_SYMLINK_ESCAPE, 0U, 0U, 0U, "missing symlink table (fail closed)");
        return UTILITY_ERR_SEC_SYMLINK_ESCAPE;
    }

    /* Pre-strip validation: reject leading '/', trailing '/', '//', '.', '..', control/backslash */
    rc = diff_validate_strict_segments(raw_path.data, raw_path.len, &comp_count);
    if (rc != UTILITY_SUCCESS) {
        diff_set_diag(diag, rc, 0U, 0U, 0U, "patch path rejected before -pN strip");
        return rc;
    }

    /* Strip exactly strip_components leading components; require >= 1 component left */
    if (strip_components >= comp_count) {
        diff_set_diag(diag, UTILITY_ERR_SEC_TRAVERSAL, 0U, 0U, 0U, "-pN strip exhausts path components");
        return UTILITY_ERR_SEC_TRAVERSAL;
    }
    if (strip_components > 0U) {
        for (i = 0U; i < raw_path.len; i++) {
            if (raw_path.data[i] == '/') {
                skipped++;
                if (skipped == strip_components) {
                    stripped_start = i + 1U;
                    break;
                }
            }
        }
    }

    rc = utility_slice_sub(raw_path, stripped_start, raw_path.len - stripped_start, &stripped);
    if (rc != UTILITY_SUCCESS) {
        diff_set_diag(diag, UTILITY_ERR_SEC_TRAVERSAL, 0U, 0U, 0U, "failed slicing stripped path");
        return UTILITY_ERR_SEC_TRAVERSAL;
    }

    /* Post-strip validation: strict segments + Layer 0 utility_sec_path_check */
    rc = diff_validate_strict_segments(stripped.data, stripped.len, NULL);
    if (rc != UTILITY_SUCCESS) {
        diff_set_diag(diag, rc, 0U, 0U, 0U, "patch path rejected after -pN strip");
        return rc;
    }
    rc = utility_sec_path_check(stripped.data, stripped.len);
    if (rc != UTILITY_SUCCESS) {
        diff_set_diag(diag, rc, 0U, 0U, 0U, "utility_sec_path_check rejected patch path");
        return rc;
    }

    /*
     * Iterate every intermediate directory prefix AND the full leaf path
     * probing "<prefix>/_" through utility_sec_symlink_check_entry().
     * Because stripped.len < UTILITY_MAX_PATH_LEN - 2U, +2B ("/_") + NUL
     * is guaranteed to fit inside probe[UTILITY_MAX_PATH_LEN] with zero
     * false length-cap failures.
     */
    for (i = 0U; i <= stripped.len; i++) {
        if (i == stripped.len || stripped.data[i] == '/') {
            if (i > 0U) {
                memcpy(probe, stripped.data, i);
                probe[i] = '/';
                probe[i + 1U] = '_';
                probe[i + 2U] = '\0';
                rc = utility_sec_symlink_check_entry(symlinks, probe);
                if (rc != UTILITY_SUCCESS) {
                    diff_set_diag(diag, UTILITY_ERR_SEC_SYMLINK_ESCAPE, 0U, 0U, 0U, "symlink escape detected in target path");
                    return UTILITY_ERR_SEC_SYMLINK_ESCAPE;
                }
            }
        }
    }

    rc = utility_arena_dup_slice(out_arena, stripped, out_path);
    if (rc != UTILITY_SUCCESS) {
        diff_set_diag(diag, rc, 0U, 0U, 0U, "out_arena exhausted copying target path");
        return rc;
    }
    return UTILITY_SUCCESS;
}

/* ============================================================================
 * Bounded Triangular Myers O(ND) Unified Diff Generator
 * ========================================================================== */

static utility_error_t diff_run_myers_mid(
    const diff_line_t *old_mid,
    size_t n_mid,
    const diff_line_t *new_mid,
    size_t m_mid,
    size_t max_edit_dist,
    utility_arena_t *scratch_arena,
    unsigned char **out_mid_ops,
    size_t *out_mid_op_count,
    size_t *out_edit_dist,
    utility_diag_t *diag
) {
    size_t len_diff;
    size_t nm_sum = 0U;
    size_t eff_max_d;
    size_t ptr_count = 0U;
    utility_i32_t **trace = NULL;
    void *mem = NULL;
    size_t d;
    size_t found_d = 0U;
    int found = 0;
    utility_error_t rc;
    unsigned char *ops = NULL;
    size_t op_count = 0U;

    /* Fast path 1: pure insert or pure delete -> ZERO trace allocation */
    if (n_mid == 0U || m_mid == 0U) {
        size_t count = (n_mid > 0U) ? n_mid : m_mid;
        unsigned char op = (n_mid > 0U) ? DIFF_OP_DELETE : DIFF_OP_INSERT;
        rc = utility_arena_alloc_align(scratch_arena, count, 1U, &mem);
        if (rc != UTILITY_SUCCESS) {
            diff_set_diag(diag, rc, 0U, 0U, 0U, "scratch arena exhausted on fast-path diff");
            return rc;
        }
        ops = (unsigned char *)mem;
        memset(ops, (int)op, count);
        *out_mid_ops = ops;
        *out_mid_op_count = count;
        *out_edit_dist = count;
        return UTILITY_SUCCESS;
    }

    /* Pre-check BEFORE any trace allocation: lower bound |N_mid - M_mid| > max_d */
    len_diff = (n_mid > m_mid) ? (n_mid - m_mid) : (m_mid - n_mid);
    if (len_diff > max_edit_dist) {
        diff_set_diag(diag, UTILITY_ERR_SEC_BOMB_CAP, 0U, 0U, 0U, "diff edit distance lower bound exceeds cap");
        return UTILITY_ERR_SEC_BOMB_CAP;
    }

    if (utility_sec_add_size(n_mid, m_mid, &nm_sum) != UTILITY_SUCCESS) {
        diff_set_diag(diag, UTILITY_ERR_SEC_OVERFLOW, 0U, 0U, 0U, "line sum overflow in Myers");
        return UTILITY_ERR_SEC_OVERFLOW;
    }
    eff_max_d = (nm_sum < max_edit_dist) ? nm_sum : max_edit_dist;

    if (utility_sec_add_size(eff_max_d, 1U, &ptr_count) != UTILITY_SUCCESS) {
        diff_set_diag(diag, UTILITY_ERR_SEC_OVERFLOW, 0U, 0U, 0U, "trace depth overflow");
        return UTILITY_ERR_SEC_OVERFLOW;
    }
    /* Guard worst-case triangular cell count (eff_max_d + 1)^2 * sizeof(utility_i32_t) */
    {
        size_t tri_cells = 0U;
        size_t tri_bytes = 0U;
        if (utility_sec_mul_size(ptr_count, ptr_count, &tri_cells) != UTILITY_SUCCESS ||
            utility_sec_mul_size(tri_cells, sizeof(utility_i32_t), &tri_bytes) != UTILITY_SUCCESS) {
            diff_set_diag(diag, UTILITY_ERR_SEC_OVERFLOW, 0U, 0U, 0U, "triangular trace size overflow");
            return UTILITY_ERR_SEC_OVERFLOW;
        }
        (void)tri_bytes;
    }

    rc = utility_arena_calloc(scratch_arena, ptr_count, sizeof(utility_i32_t *), &mem);
    if (rc != UTILITY_SUCCESS) {
        diff_set_diag(diag, rc, 0U, 0U, 0U, "scratch arena exhausted allocating trace table");
        return rc;
    }
    trace = (utility_i32_t **)mem;

    /* Forward triangular Myers search (step d allocates only 2*d + 1 i32 cells) */
    for (d = 0U; d <= eff_max_d; d++) {
        size_t row_cells = 2U * d + 1U;
        size_t row_bytes = 0U;
        utility_i32_t *cur = NULL;
        utility_i32_t *prev = (d > 0U) ? trace[d - 1U] : NULL;
        utility_i32_t k;
        utility_i32_t di = (utility_i32_t)d;

        if (utility_sec_mul_size(row_cells, sizeof(utility_i32_t), &row_bytes) != UTILITY_SUCCESS) {
            diff_set_diag(diag, UTILITY_ERR_SEC_OVERFLOW, 0U, 0U, 0U, "trace row size overflow");
            return UTILITY_ERR_SEC_OVERFLOW;
        }
        rc = utility_arena_alloc_align(scratch_arena, row_bytes, sizeof(utility_i32_t), &mem);
        if (rc != UTILITY_SUCCESS) {
            diff_set_diag(diag, rc, 0U, 0U, 0U, "scratch arena exhausted in Myers trace");
            return rc;
        }
        cur = (utility_i32_t *)mem;
        memset(cur, 0, row_bytes);
        trace[d] = cur;

        for (k = -di; k <= di; k += 2) {
            utility_i32_t x;
            utility_i32_t y;

            if (d == 0U) {
                x = 0;
            } else {
                utility_i32_t dprev = di - 1;
                if (k == -di || (k != di && prev[(k - 1) + dprev] < prev[(k + 1) + dprev])) {
                    x = prev[(k + 1) + dprev];
                } else {
                    x = prev[(k - 1) + dprev] + 1;
                }
            }

            y = x - k;
            while (x < (utility_i32_t)n_mid && y < (utility_i32_t)m_mid &&
                   diff_line_eq(&old_mid[(size_t)x], &new_mid[(size_t)y])) {
                x++;
                y++;
            }

            cur[k + di] = x;

            if (x >= (utility_i32_t)n_mid && y >= (utility_i32_t)m_mid) {
                found = 1;
                found_d = d;
                break;
            }
        }
        if (found) {
            break;
        }
    }

    if (!found) {
        diff_set_diag(diag, UTILITY_ERR_SEC_BOMB_CAP, 0U, 0U, 0U, "diff edit distance exceeds max_edit_distance cap");
        return UTILITY_ERR_SEC_BOMB_CAP;
    }

    /* Backtrack from (n_mid, m_mid) down to (0, 0) */
    rc = utility_arena_alloc_align(scratch_arena, nm_sum, 1U, &mem);
    if (rc != UTILITY_SUCCESS) {
        diff_set_diag(diag, rc, 0U, 0U, 0U, "scratch arena exhausted allocating edit script");
        return rc;
    }
    ops = (unsigned char *)mem;

    {
        utility_i32_t x = (utility_i32_t)n_mid;
        utility_i32_t y = (utility_i32_t)m_mid;
        size_t step;

        for (step = found_d; step > 0U; step--) {
            utility_i32_t di = (utility_i32_t)step;
            utility_i32_t dprev = di - 1;
            utility_i32_t *prev = trace[step - 1U];
            utility_i32_t k = x - y;
            utility_i32_t prev_k;
            utility_i32_t prev_x;
            utility_i32_t prev_y;

            if (k == -di || (k != di && prev[(k - 1) + dprev] < prev[(k + 1) + dprev])) {
                prev_k = k + 1;
            } else {
                prev_k = k - 1;
            }
            prev_x = prev[prev_k + dprev];
            prev_y = prev_x - prev_k;

            while (x > prev_x && y > prev_y) {
                ops[op_count++] = DIFF_OP_EQUAL;
                x--;
                y--;
            }

            if (prev_k == k + 1) {
                ops[op_count++] = DIFF_OP_INSERT;
                y--;
            } else {
                ops[op_count++] = DIFF_OP_DELETE;
                x--;
            }
        }
        while (x > 0 && y > 0) {
            ops[op_count++] = DIFF_OP_EQUAL;
            x--;
            y--;
        }
    }

    /* Reverse ops in-place into forward order */
    {
        size_t lo = 0U;
        size_t hi = (op_count > 0U) ? (op_count - 1U) : 0U;
        while (lo < hi) {
            unsigned char tmp = ops[lo];
            ops[lo] = ops[hi];
            ops[hi] = tmp;
            lo++;
            hi--;
        }
    }

    *out_mid_ops = ops;
    *out_mid_op_count = op_count;
    *out_edit_dist = found_d;
    return UTILITY_SUCCESS;
}

utility_error_t utility_diff_unified(
    utility_slice_t old_text,
    utility_slice_t new_text,
    const utility_diff_opts_t *opts,
    utility_arena_t *scratch_arena,
    utility_arena_t *out_arena,
    utility_slice_t *out_diff,
    utility_diff_stats_t *out_stats,
    utility_diag_t *diag
) {
    utility_diff_opts_t eff_opts;
    utility_arena_mark_t scratch_mark;
    utility_arena_mark_t out_mark;
    diff_line_t *old_lines = NULL;
    diff_line_t *new_lines = NULL;
    size_t old_count = 0U;
    size_t new_count = 0U;
    size_t prefix = 0U;
    size_t suffix = 0U;
    size_t n_mid = 0U;
    size_t m_mid = 0U;
    unsigned char *mid_ops = NULL;
    size_t mid_op_count = 0U;
    size_t edit_dist = 0U;
    unsigned char *full_ops = NULL;
    size_t total_ops = 0U;
    diff_hunk_span_t *hunks = NULL;
    size_t hunk_count = 0U;
    size_t lines_added = 0U;
    size_t lines_deleted = 0U;
    utility_slice_t old_label;
    utility_slice_t new_label;
    size_t total_bytes = 0U;
    utility_error_t rc;
    void *mem = NULL;

    if (diag) {
        utility_diag_clear(diag);
    }
    if (!scratch_arena || !out_arena || !out_diff) {
        diff_set_diag(diag, UTILITY_ERROR_NULL_POINTER, 0U, 0U, 0U, "null arena or output pointer");
        return UTILITY_ERROR_NULL_POINTER;
    }
    *out_diff = utility_slice_empty();
    if (out_stats) {
        memset(out_stats, 0, sizeof(*out_stats));
    }

    /* Reject aliased arenas */
    if (scratch_arena == out_arena) {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, 0U, 0U, 0U, "scratch_arena must not alias out_arena");
        return UTILITY_ERROR_INVALID_INPUT;
    }

    utility_diff_opts_defaults(&eff_opts);
    if (opts) {
        eff_opts = *opts;
        if (eff_opts.max_edit_distance == 0U) {
            eff_opts.max_edit_distance = UTILITY_DIFF_DEFAULT_MAX_EDIT_DIST;
        }
        if (eff_opts.max_lines == 0U) {
            eff_opts.max_lines = UTILITY_DIFF_DEFAULT_MAX_LINES;
        }
    }
    if (eff_opts.context_lines > UTILITY_DIFF_MAX_CONTEXT) {
        diff_set_diag(diag, UTILITY_ERR_SEC_BOMB_CAP, 0U, 0U, 0U, "context_lines exceeds cap");
        return UTILITY_ERR_SEC_BOMB_CAP;
    }
    if (eff_opts.max_edit_distance > UTILITY_DIFF_HARD_MAX_EDIT_DIST) {
        diff_set_diag(diag, UTILITY_ERR_SEC_BOMB_CAP, 0U, 0U, 0U, "max_edit_distance exceeds hard cap");
        return UTILITY_ERR_SEC_BOMB_CAP;
    }
    if (eff_opts.max_lines > UTILITY_DIFF_HARD_MAX_LINES) {
        diff_set_diag(diag, UTILITY_ERR_SEC_BOMB_CAP, 0U, 0U, 0U, "max_lines exceeds 0x3FFFFFFF hard cap");
        return UTILITY_ERR_SEC_BOMB_CAP;
    }

    old_label = (eff_opts.old_label.len > 0U && eff_opts.old_label.data)
                    ? eff_opts.old_label
                    : utility_slice_from_cstr("a");
    new_label = (eff_opts.new_label.len > 0U && eff_opts.new_label.data)
                    ? eff_opts.new_label
                    : utility_slice_from_cstr("b");

    if (!utility_slice_is_valid(old_label) || !utility_slice_is_valid(new_label)) {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, 0U, 0U, 0U, "invalid diff header label");
        return UTILITY_ERROR_INVALID_INPUT;
    }

    scratch_mark = utility_arena_mark(scratch_arena);
    out_mark = utility_arena_mark(out_arena);

    rc = diff_split_lines(old_text, eff_opts.max_lines, scratch_arena, &old_lines, &old_count, diag);
    if (rc != UTILITY_SUCCESS) {
        goto fail_rewind;
    }
    rc = diff_split_lines(new_text, eff_opts.max_lines, scratch_arena, &new_lines, &new_count, diag);
    if (rc != UTILITY_SUCCESS) {
        goto fail_rewind;
    }

    /* Pre-trim identical leading and trailing {content, eol} lines */
    while (prefix < old_count && prefix < new_count &&
           diff_line_eq(&old_lines[prefix], &new_lines[prefix])) {
        prefix++;
    }
    while (suffix < (old_count - prefix) && suffix < (new_count - prefix) &&
           diff_line_eq(&old_lines[old_count - 1U - suffix], &new_lines[new_count - 1U - suffix])) {
        suffix++;
    }

    n_mid = old_count - prefix - suffix;
    m_mid = new_count - prefix - suffix;

    /* Identical inputs -> empty diff slice */
    if (n_mid == 0U && m_mid == 0U) {
        if (out_stats) {
            out_stats->old_lines     = old_count;
            out_stats->new_lines     = new_count;
            out_stats->hunks_emitted = 0U;
            out_stats->lines_added   = 0U;
            out_stats->lines_deleted = 0U;
            out_stats->edit_distance = 0U;
            out_stats->identical     = 1U;
            out_stats->reserved      = 0U;
        }
        (void)utility_arena_reset_to(scratch_arena, scratch_mark);
        return UTILITY_SUCCESS;
    }

    rc = diff_run_myers_mid(
        old_lines + prefix, n_mid,
        new_lines + prefix, m_mid,
        eff_opts.max_edit_distance,
        scratch_arena,
        &mid_ops, &mid_op_count, &edit_dist, diag
    );
    if (rc != UTILITY_SUCCESS) {
        goto fail_rewind;
    }

    /* Assemble full op stream: prefix EQUALs + mid_ops + suffix EQUALs */
    {
        size_t tmp_sum = 0U;
        if (utility_sec_add_size(prefix, mid_op_count, &tmp_sum) != UTILITY_SUCCESS ||
            utility_sec_add_size(tmp_sum, suffix, &total_ops) != UTILITY_SUCCESS) {
            rc = UTILITY_ERR_SEC_OVERFLOW;
            diff_set_diag(diag, rc, 0U, 0U, 0U, "total op count overflow");
            goto fail_rewind;
        }
        rc = utility_arena_alloc_align(scratch_arena, total_ops, 1U, &mem);
        if (rc != UTILITY_SUCCESS) {
            diff_set_diag(diag, rc, 0U, 0U, 0U, "scratch arena exhausted assembling ops");
            goto fail_rewind;
        }
        full_ops = (unsigned char *)mem;
        if (prefix > 0U) {
            memset(full_ops, (int)DIFF_OP_EQUAL, prefix);
        }
        if (mid_op_count > 0U) {
            memcpy(full_ops + prefix, mid_ops, mid_op_count);
        }
        if (suffix > 0U) {
            memset(full_ops + prefix + mid_op_count, (int)DIFF_OP_EQUAL, suffix);
        }
    }

    /* Pass 1: count merged hunks and tally added/deleted lines */
    {
        size_t i = 0U;
        size_t max_hunks_possible = 0U;
        while (i < total_ops) {
            if (full_ops[i] == DIFF_OP_EQUAL) {
                i++;
                continue;
            }
            max_hunks_possible++;
            while (i < total_ops && full_ops[i] != DIFF_OP_EQUAL) {
                if (full_ops[i] == DIFF_OP_INSERT) {
                    lines_added++;
                } else if (full_ops[i] == DIFF_OP_DELETE) {
                    lines_deleted++;
                }
                i++;
            }
        }
        rc = utility_arena_calloc(scratch_arena, max_hunks_possible, sizeof(diff_hunk_span_t), &mem);
        if (rc != UTILITY_SUCCESS) {
            diff_set_diag(diag, rc, 0U, 0U, 0U, "scratch arena exhausted allocating hunks");
            goto fail_rewind;
        }
        hunks = (diff_hunk_span_t *)mem;
    }

    /* Pass 2: build merged hunk ranges with context radius */
    {
        size_t i = 0U;
        while (i < total_ops) {
            size_t c_start;
            size_t c_end;
            size_t h_start;
            size_t h_end;
            if (full_ops[i] == DIFF_OP_EQUAL) {
                i++;
                continue;
            }
            c_start = i;
            while (i < total_ops && full_ops[i] != DIFF_OP_EQUAL) {
                i++;
            }
            c_end = i;

            h_start = (c_start > eff_opts.context_lines) ? (c_start - eff_opts.context_lines) : 0U;
            h_end = (total_ops - c_end > eff_opts.context_lines) ? (c_end + eff_opts.context_lines) : total_ops;

            if (hunk_count > 0U && h_start <= hunks[hunk_count - 1U].op_end) {
                hunks[hunk_count - 1U].op_end = h_end;
            } else {
                hunks[hunk_count].op_start = h_start;
                hunks[hunk_count].op_end   = h_end;
                hunk_count++;
            }
        }
    }

    /* Pass 3: compute exact (old_idx, old_count, new_idx, new_count) per hunk */
    {
        size_t oi = 0U;
        size_t ni = 0U;
        size_t op_i = 0U;
        size_t hi;
        for (hi = 0U; hi < hunk_count; hi++) {
            size_t oc = 0U;
            size_t nc = 0U;
            while (op_i < hunks[hi].op_start) {
                if (full_ops[op_i] == DIFF_OP_EQUAL) {
                    oi++;
                    ni++;
                } else if (full_ops[op_i] == DIFF_OP_DELETE) {
                    oi++;
                } else {
                    ni++;
                }
                op_i++;
            }
            hunks[hi].old_idx = oi;
            hunks[hi].new_idx = ni;
            while (op_i < hunks[hi].op_end) {
                if (full_ops[op_i] == DIFF_OP_EQUAL) {
                    oi++;
                    ni++;
                    oc++;
                    nc++;
                } else if (full_ops[op_i] == DIFF_OP_DELETE) {
                    oi++;
                    oc++;
                } else {
                    ni++;
                    nc++;
                }
                op_i++;
            }
            hunks[hi].old_count = oc;
            hunks[hi].new_count = nc;
        }
    }

    /* Pass 4: compute exact unified diff byte length */
    {
        size_t hi;
        /* "--- " + old_label + "\n" + "+++ " + new_label + "\n" */
        if (utility_sec_add_size(total_bytes, 4U, &total_bytes) != UTILITY_SUCCESS ||
            utility_sec_add_size(total_bytes, old_label.len, &total_bytes) != UTILITY_SUCCESS ||
            utility_sec_add_size(total_bytes, 1U, &total_bytes) != UTILITY_SUCCESS ||
            utility_sec_add_size(total_bytes, 4U, &total_bytes) != UTILITY_SUCCESS ||
            utility_sec_add_size(total_bytes, new_label.len, &total_bytes) != UTILITY_SUCCESS ||
            utility_sec_add_size(total_bytes, 1U, &total_bytes) != UTILITY_SUCCESS) {
            rc = UTILITY_ERR_SEC_OVERFLOW;
            goto fail_rewind;
        }

        for (hi = 0U; hi < hunk_count; hi++) {
            size_t old_hdr = (hunks[hi].old_count == 0U) ? hunks[hi].old_idx : (hunks[hi].old_idx + 1U);
            size_t new_hdr = (hunks[hi].new_count == 0U) ? hunks[hi].new_idx : (hunks[hi].new_idx + 1U);
            size_t oi = hunks[hi].old_idx;
            size_t ni = hunks[hi].new_idx;
            size_t op_i;
            /* "@@ -" + old_hdr + "," + old_cnt + " +" + new_hdr + "," + new_cnt + " @@\n" = 12 fixed bytes */
            size_t hdr_bytes = 12U
                + diff_u64_decimal_len(old_hdr)
                + diff_u64_decimal_len(hunks[hi].old_count)
                + diff_u64_decimal_len(new_hdr)
                + diff_u64_decimal_len(hunks[hi].new_count);

            if (utility_sec_add_size(total_bytes, hdr_bytes, &total_bytes) != UTILITY_SUCCESS) {
                rc = UTILITY_ERR_SEC_OVERFLOW;
                goto fail_rewind;
            }
            for (op_i = hunks[hi].op_start; op_i < hunks[hi].op_end; op_i++) {
                if (full_ops[op_i] == DIFF_OP_EQUAL) {
                    rc = diff_calc_diff_line_bytes(old_lines[oi].content, old_lines[oi].eol, &total_bytes);
                    oi++;
                    ni++;
                } else if (full_ops[op_i] == DIFF_OP_DELETE) {
                    rc = diff_calc_diff_line_bytes(old_lines[oi].content, old_lines[oi].eol, &total_bytes);
                    oi++;
                } else {
                    rc = diff_calc_diff_line_bytes(new_lines[ni].content, new_lines[ni].eol, &total_bytes);
                    ni++;
                }
                if (rc != UTILITY_SUCCESS) {
                    goto fail_rewind;
                }
            }
        }
    }

    /* Pass 5: allocate exact output buffer (+1 NUL) in out_arena and serialize */
    {
        size_t alloc_bytes = 0U;
        diff_writer_t w;
        size_t hi;

        if (utility_sec_add_size(total_bytes, 1U, &alloc_bytes) != UTILITY_SUCCESS) {
            rc = UTILITY_ERR_SEC_OVERFLOW;
            goto fail_rewind;
        }
        rc = utility_arena_alloc_align(out_arena, alloc_bytes, 1U, &mem);
        if (rc != UTILITY_SUCCESS) {
            diff_set_diag(diag, rc, 0U, 0U, 0U, "out_arena exhausted emitting unified diff");
            goto fail_rewind;
        }
        w.buf = (char *)mem;
        w.cap = total_bytes;
        w.len = 0U;

        rc = diff_writer_append_bytes(&w, "--- ", 4U);
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_bytes(&w, old_label.data, old_label.len);
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_char(&w, '\n');
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_bytes(&w, "+++ ", 4U);
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_bytes(&w, new_label.data, new_label.len);
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_char(&w, '\n');
        if (rc != UTILITY_SUCCESS) {
            goto fail_rewind;
        }

        for (hi = 0U; hi < hunk_count; hi++) {
            size_t old_hdr = (hunks[hi].old_count == 0U) ? hunks[hi].old_idx : (hunks[hi].old_idx + 1U);
            size_t new_hdr = (hunks[hi].new_count == 0U) ? hunks[hi].new_idx : (hunks[hi].new_idx + 1U);
            size_t oi = hunks[hi].old_idx;
            size_t ni = hunks[hi].new_idx;
            size_t op_i;

            rc = diff_writer_append_bytes(&w, "@@ -", 4U);
            if (rc == UTILITY_SUCCESS) rc = diff_writer_append_size(&w, old_hdr);
            if (rc == UTILITY_SUCCESS) rc = diff_writer_append_char(&w, ',');
            if (rc == UTILITY_SUCCESS) rc = diff_writer_append_size(&w, hunks[hi].old_count);
            if (rc == UTILITY_SUCCESS) rc = diff_writer_append_bytes(&w, " +", 2U);
            if (rc == UTILITY_SUCCESS) rc = diff_writer_append_size(&w, new_hdr);
            if (rc == UTILITY_SUCCESS) rc = diff_writer_append_char(&w, ',');
            if (rc == UTILITY_SUCCESS) rc = diff_writer_append_size(&w, hunks[hi].new_count);
            if (rc == UTILITY_SUCCESS) rc = diff_writer_append_bytes(&w, " @@\n", 4U);
            if (rc != UTILITY_SUCCESS) {
                goto fail_rewind;
            }

            for (op_i = hunks[hi].op_start; op_i < hunks[hi].op_end; op_i++) {
                if (full_ops[op_i] == DIFF_OP_EQUAL) {
                    rc = diff_writer_append_diff_line(&w, ' ', old_lines[oi].content, old_lines[oi].eol);
                    oi++;
                    ni++;
                } else if (full_ops[op_i] == DIFF_OP_DELETE) {
                    rc = diff_writer_append_diff_line(&w, '-', old_lines[oi].content, old_lines[oi].eol);
                    oi++;
                } else {
                    rc = diff_writer_append_diff_line(&w, '+', new_lines[ni].content, new_lines[ni].eol);
                    ni++;
                }
                if (rc != UTILITY_SUCCESS) {
                    goto fail_rewind;
                }
            }
        }

        w.buf[w.len] = '\0';
        out_diff->data = w.buf;
        out_diff->len  = w.len;
    }

    if (out_stats) {
        out_stats->old_lines     = old_count;
        out_stats->new_lines     = new_count;
        out_stats->hunks_emitted = hunk_count;
        out_stats->lines_added   = lines_added;
        out_stats->lines_deleted = lines_deleted;
        out_stats->edit_distance = edit_dist;
        out_stats->identical     = 0U;
        out_stats->reserved      = 0U;
    }

    (void)utility_arena_reset_to(scratch_arena, scratch_mark);
    return UTILITY_SUCCESS;

fail_rewind:
    (void)utility_arena_reset_to(scratch_arena, scratch_mark);
    (void)utility_arena_reset_to(out_arena, out_mark);
    *out_diff = utility_slice_empty();
    if (out_stats) {
        memset(out_stats, 0, sizeof(*out_stats));
    }
    return rc;
}

/* ============================================================================
 * Confined Unified Patch Parser & Applier
 * ========================================================================== */

static utility_slice_t patch_strip_header_timestamp(utility_slice_t path_with_ts) {
    size_t tab_idx = 0U;
    if (utility_slice_find_byte(path_with_ts, (unsigned char)'\t', &tab_idx)) {
        utility_slice_t out = utility_slice_empty();
        (void)utility_slice_sub(path_with_ts, 0U, tab_idx, &out);
        return out;
    }
    return path_with_ts;
}

static int patch_is_no_newline_line(utility_slice_t content) {
    return (content.len == DIFF_NO_NEWLINE_LEN &&
            memcmp(content.data, g_no_newline_marker, DIFF_NO_NEWLINE_LEN) == 0);
}

static int patch_starts_with_cstr(utility_slice_t s, const char *prefix) {
    return utility_slice_starts_with(s, utility_slice_from_cstr(prefix));
}

static utility_error_t patch_parse_hunk_header(
    utility_slice_t line,
    size_t line_no,
    patch_hunk_t *out_hunk,
    utility_diag_t *diag
) {
    size_t pos = 0U;
    size_t old_start = 0U;
    size_t old_count = 1U;
    size_t new_start = 0U;
    size_t new_count = 1U;
    size_t range_check = 0U;
    utility_error_t rc;

    if (!patch_starts_with_cstr(line, "@@ -")) {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, line_no, 1U, 0U, "malformed hunk header");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    pos = 4U;

    rc = diff_parse_decimal(line.data, line.len, &pos, &old_start);
    if (rc != UTILITY_SUCCESS) {
        diff_set_diag(diag, rc, line_no, pos + 1U, 0U, "invalid old_start in hunk header");
        return rc;
    }
    if (pos < line.len && line.data[pos] == ',') {
        pos++;
        rc = diff_parse_decimal(line.data, line.len, &pos, &old_count);
        if (rc != UTILITY_SUCCESS) {
            diff_set_diag(diag, rc, line_no, pos + 1U, 0U, "invalid old_count in hunk header");
            return rc;
        }
    }

    if (pos + 2U > line.len || line.data[pos] != ' ' || line.data[pos + 1U] != '+') {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, line_no, pos + 1U, 0U, "expected ' +' in hunk header");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    pos += 2U;

    rc = diff_parse_decimal(line.data, line.len, &pos, &new_start);
    if (rc != UTILITY_SUCCESS) {
        diff_set_diag(diag, rc, line_no, pos + 1U, 0U, "invalid new_start in hunk header");
        return rc;
    }
    if (pos < line.len && line.data[pos] == ',') {
        pos++;
        rc = diff_parse_decimal(line.data, line.len, &pos, &new_count);
        if (rc != UTILITY_SUCCESS) {
            diff_set_diag(diag, rc, line_no, pos + 1U, 0U, "invalid new_count in hunk header");
            return rc;
        }
    }

    if (pos + 3U > line.len ||
        line.data[pos] != ' ' || line.data[pos + 1U] != '@' || line.data[pos + 2U] != '@') {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, line_no, pos + 1U, 0U, "missing closing ' @@' in hunk header");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    pos += 3U;
    if (pos < line.len && line.data[pos] != ' ') {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, line_no, pos + 1U, 0U, "unexpected trailing token after '@@'");
        return UTILITY_ERROR_INVALID_INPUT;
    }

    /* Validate hunk coordinate semantics & checked additions */
    if (old_start == 0U && old_count > 0U) {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, line_no, 1U, 0U, "old_start == 0 invalid when old_count > 0");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (new_start == 0U && new_count > 0U) {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, line_no, 1U, 0U, "new_start == 0 invalid when new_count > 0");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (old_count == 0U && new_count == 0U) {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, line_no, 1U, 0U, "empty hunk (old_count == 0 && new_count == 0)");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (utility_sec_add_size(old_start, old_count, &range_check) != UTILITY_SUCCESS ||
        utility_sec_add_size(new_start, new_count, &range_check) != UTILITY_SUCCESS) {
        diff_set_diag(diag, UTILITY_ERR_SEC_OVERFLOW, line_no, 1U, 0U, "hunk coordinate range overflow");
        return UTILITY_ERR_SEC_OVERFLOW;
    }

    memset(out_hunk, 0, sizeof(*out_hunk));
    out_hunk->old_start      = old_start;
    out_hunk->old_count      = old_count;
    out_hunk->new_start      = new_start;
    out_hunk->new_count      = new_count;
    /* Pure insertion (-0,0 -> 0; -K,0 -> K); normal hunk (-K,N -> K-1) */
    out_hunk->old_idx        = (old_count == 0U) ? old_start : (old_start - 1U);
    out_hunk->header_line_no = line_no;
    return UTILITY_SUCCESS;
}

static int patch_hunk_matches_at(
    const diff_line_t *base_lines,
    size_t base_count,
    const patch_hunk_line_t *hlines,
    const patch_hunk_t *hunk,
    size_t trim_lead,
    size_t trim_trail,
    size_t cand_base_pos,
    size_t *out_matched_old_count
) {
    size_t li;
    size_t end_li = hunk->line_count - trim_trail;
    size_t bpos = cand_base_pos;
    size_t matched_old = 0U;

    for (li = trim_lead; li < end_li; li++) {
        const patch_hunk_line_t *hl = &hlines[hunk->line_offset + li];
        if (hl->kind == DIFF_HLINE_ADD) {
            continue;
        }
        if (bpos >= base_count) {
            return 0;
        }
        if (!diff_line_matches_patch(&base_lines[bpos], hl)) {
            return 0;
        }
        bpos++;
        matched_old++;
    }

    if (out_matched_old_count) {
        *out_matched_old_count = matched_old;
    }
    return 1;
}

static int patch_try_match_hunk(
    const diff_line_t *base_lines,
    size_t base_count,
    const patch_hunk_line_t *hlines,
    patch_hunk_t *hunk,
    size_t max_fuzz,
    size_t min_base_pos
) {
    size_t orig_lead_ctx = 0U;
    size_t orig_trail_ctx = 0U;
    size_t f;

    while (orig_lead_ctx < hunk->line_count &&
           hlines[hunk->line_offset + orig_lead_ctx].kind == DIFF_HLINE_CTX) {
        orig_lead_ctx++;
    }
    while (orig_trail_ctx < (hunk->line_count - orig_lead_ctx) &&
           hlines[hunk->line_offset + hunk->line_count - 1U - orig_trail_ctx].kind == DIFF_HLINE_CTX) {
        orig_trail_ctx++;
    }

    for (f = 0U; f <= max_fuzz; f++) {
        size_t trim_lead = 0U;
        size_t trim_trail = 0U;
        size_t target_pos;
        size_t max_delta;
        size_t delta;
        size_t matched_old = 0U;

        if (f > 0U) {
            size_t max_trim_lead;
            size_t max_trim_trail;

            if (orig_lead_ctx == 0U && orig_trail_ctx == 0U) {
                break;
            }
            /*
             * Minimum-context guard: any side that originally carried context
             * MUST keep at least 1 surviving context line after fuzz trimming.
             */
            max_trim_lead  = (orig_lead_ctx  > 1U) ? (orig_lead_ctx  - 1U) : 0U;
            max_trim_trail = (orig_trail_ctx > 1U) ? (orig_trail_ctx - 1U) : 0U;
            trim_lead  = (f < max_trim_lead)  ? f : max_trim_lead;
            trim_trail = (f < max_trim_trail) ? f : max_trim_trail;

            if (trim_lead == 0U && trim_trail == 0U) {
                continue;
            }
        }

        if (utility_sec_add_size(hunk->old_idx, trim_lead, &target_pos) != UTILITY_SUCCESS) {
            continue;
        }

        /* Pure insertions (old_count == 0) never wander blindly; must land at exact target_pos */
        max_delta = (hunk->old_count == 0U) ? 0U : UTILITY_DIFF_MAX_OFFSET_SEARCH;

        for (delta = 0U; delta <= max_delta; delta++) {
            int dir;
            for (dir = 0; dir < 2; dir++) {
                size_t cand = 0U;
                if (delta == 0U && dir == 1) {
                    continue;
                }
                if (dir == 0) {
                    if (utility_sec_add_size(target_pos, delta, &cand) != UTILITY_SUCCESS) {
                        continue;
                    }
                } else {
                    if (delta > target_pos) {
                        continue;
                    }
                    cand = target_pos - delta;
                }
                if (cand < min_base_pos || cand > base_count) {
                    continue;
                }
                if (patch_hunk_matches_at(base_lines, base_count, hlines, hunk,
                                          trim_lead, trim_trail, cand, &matched_old)) {
                    hunk->applied          = 1U;
                    hunk->apply_base_start = cand;
                    hunk->apply_base_end   = cand + matched_old;
                    hunk->trim_lead        = trim_lead;
                    hunk->trim_trail       = trim_trail;
                    hunk->fuzz_used        = f;
                    return 1;
                }
            }
        }
    }

    return 0;
}

static utility_error_t patch_emit_rejects(
    utility_slice_t old_hdr_raw,
    utility_slice_t new_hdr_raw,
    const patch_hunk_t *hunks,
    size_t hunk_count,
    const patch_hunk_line_t *hlines,
    utility_arena_t *out_arena,
    utility_slice_t *out_rejects
) {
    size_t total_bytes = 0U;
    size_t hi;
    size_t alloc_bytes = 0U;
    void *mem = NULL;
    diff_writer_t w;
    utility_error_t rc;

    /* Header: "--- <old>\n+++ <new>\n" */
    if (utility_sec_add_size(total_bytes, 4U, &total_bytes) != UTILITY_SUCCESS ||
        utility_sec_add_size(total_bytes, old_hdr_raw.len, &total_bytes) != UTILITY_SUCCESS ||
        utility_sec_add_size(total_bytes, 1U, &total_bytes) != UTILITY_SUCCESS ||
        utility_sec_add_size(total_bytes, 4U, &total_bytes) != UTILITY_SUCCESS ||
        utility_sec_add_size(total_bytes, new_hdr_raw.len, &total_bytes) != UTILITY_SUCCESS ||
        utility_sec_add_size(total_bytes, 1U, &total_bytes) != UTILITY_SUCCESS) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }

    for (hi = 0U; hi < hunk_count; hi++) {
        size_t li;
        size_t hdr_bytes;
        if (hunks[hi].applied) {
            continue;
        }
        hdr_bytes = 12U
            + diff_u64_decimal_len(hunks[hi].old_start)
            + diff_u64_decimal_len(hunks[hi].old_count)
            + diff_u64_decimal_len(hunks[hi].new_start)
            + diff_u64_decimal_len(hunks[hi].new_count);
        if (utility_sec_add_size(total_bytes, hdr_bytes, &total_bytes) != UTILITY_SUCCESS) {
            return UTILITY_ERR_SEC_OVERFLOW;
        }
        for (li = 0U; li < hunks[hi].line_count; li++) {
            const patch_hunk_line_t *hl = &hlines[hunks[hi].line_offset + li];
            rc = diff_calc_diff_line_bytes(hl->content, hl->eol, &total_bytes);
            if (rc != UTILITY_SUCCESS) {
                return rc;
            }
        }
    }

    if (utility_sec_add_size(total_bytes, 1U, &alloc_bytes) != UTILITY_SUCCESS) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }
    rc = utility_arena_alloc_align(out_arena, alloc_bytes, 1U, &mem);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }
    w.buf = (char *)mem;
    w.cap = total_bytes;
    w.len = 0U;

    rc = diff_writer_append_bytes(&w, "--- ", 4U);
    if (rc == UTILITY_SUCCESS) rc = diff_writer_append_bytes(&w, old_hdr_raw.data, old_hdr_raw.len);
    if (rc == UTILITY_SUCCESS) rc = diff_writer_append_char(&w, '\n');
    if (rc == UTILITY_SUCCESS) rc = diff_writer_append_bytes(&w, "+++ ", 4U);
    if (rc == UTILITY_SUCCESS) rc = diff_writer_append_bytes(&w, new_hdr_raw.data, new_hdr_raw.len);
    if (rc == UTILITY_SUCCESS) rc = diff_writer_append_char(&w, '\n');
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    for (hi = 0U; hi < hunk_count; hi++) {
        size_t li;
        if (hunks[hi].applied) {
            continue;
        }
        rc = diff_writer_append_bytes(&w, "@@ -", 4U);
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_size(&w, hunks[hi].old_start);
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_char(&w, ',');
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_size(&w, hunks[hi].old_count);
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_bytes(&w, " +", 2U);
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_size(&w, hunks[hi].new_start);
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_char(&w, ',');
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_size(&w, hunks[hi].new_count);
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_bytes(&w, " @@\n", 4U);
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
        for (li = 0U; li < hunks[hi].line_count; li++) {
            const patch_hunk_line_t *hl = &hlines[hunks[hi].line_offset + li];
            char prefix = (hl->kind == DIFF_HLINE_CTX) ? ' ' : ((hl->kind == DIFF_HLINE_DEL) ? '-' : '+');
            rc = diff_writer_append_diff_line(&w, prefix, hl->content, hl->eol);
            if (rc != UTILITY_SUCCESS) {
                return rc;
            }
        }
    }

    w.buf[w.len] = '\0';
    out_rejects->data = w.buf;
    out_rejects->len  = w.len;
    return UTILITY_SUCCESS;
}

static utility_error_t patch_emit_output(
    const diff_line_t *base_lines,
    size_t base_count,
    const patch_hunk_t *hunks,
    size_t hunk_count,
    const patch_hunk_line_t *hlines,
    utility_arena_t *out_arena,
    utility_slice_t *out_patched
) {
    size_t total_bytes = 0U;
    size_t bpos = 0U;
    size_t hi;
    size_t alloc_bytes = 0U;
    void *mem = NULL;
    diff_writer_t w;
    utility_error_t rc;

    /* Pass 1: exact patched output byte count */
    for (hi = 0U; hi < hunk_count; hi++) {
        size_t li;
        size_t end_li;
        if (!hunks[hi].applied) {
            continue;
        }
        while (bpos < hunks[hi].apply_base_start) {
            size_t eol_len = (base_lines[bpos].eol == DIFF_EOL_CRLF) ? 2U :
                             ((base_lines[bpos].eol == DIFF_EOL_LF) ? 1U : 0U);
            if (utility_sec_add_size(total_bytes, base_lines[bpos].content.len, &total_bytes) != UTILITY_SUCCESS ||
                utility_sec_add_size(total_bytes, eol_len, &total_bytes) != UTILITY_SUCCESS) {
                return UTILITY_ERR_SEC_OVERFLOW;
            }
            bpos++;
        }
        end_li = hunks[hi].line_count - hunks[hi].trim_trail;
        for (li = hunks[hi].trim_lead; li < end_li; li++) {
            const patch_hunk_line_t *hl = &hlines[hunks[hi].line_offset + li];
            if (hl->kind == DIFF_HLINE_DEL) {
                continue;
            }
            {
                size_t eol_len = (hl->eol == DIFF_EOL_CRLF) ? 2U :
                                 ((hl->eol == DIFF_EOL_LF) ? 1U : 0U);
                if (utility_sec_add_size(total_bytes, hl->content.len, &total_bytes) != UTILITY_SUCCESS ||
                    utility_sec_add_size(total_bytes, eol_len, &total_bytes) != UTILITY_SUCCESS) {
                    return UTILITY_ERR_SEC_OVERFLOW;
                }
            }
        }
        bpos = hunks[hi].apply_base_end;
    }
    while (bpos < base_count) {
        size_t eol_len = (base_lines[bpos].eol == DIFF_EOL_CRLF) ? 2U :
                         ((base_lines[bpos].eol == DIFF_EOL_LF) ? 1U : 0U);
        if (utility_sec_add_size(total_bytes, base_lines[bpos].content.len, &total_bytes) != UTILITY_SUCCESS ||
            utility_sec_add_size(total_bytes, eol_len, &total_bytes) != UTILITY_SUCCESS) {
            return UTILITY_ERR_SEC_OVERFLOW;
        }
        bpos++;
    }

    if (total_bytes == 0U) {
        *out_patched = utility_slice_empty();
        return UTILITY_SUCCESS;
    }

    if (utility_sec_add_size(total_bytes, 1U, &alloc_bytes) != UTILITY_SUCCESS) {
        return UTILITY_ERR_SEC_OVERFLOW;
    }
    rc = utility_arena_alloc_align(out_arena, alloc_bytes, 1U, &mem);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }
    w.buf = (char *)mem;
    w.cap = total_bytes;
    w.len = 0U;

    /* Pass 2: serialize untouched base spans + applied hunk spans */
    bpos = 0U;
    for (hi = 0U; hi < hunk_count; hi++) {
        size_t li;
        size_t end_li;
        if (!hunks[hi].applied) {
            continue;
        }
        while (bpos < hunks[hi].apply_base_start) {
            rc = diff_writer_append_bytes(&w, base_lines[bpos].content.data, base_lines[bpos].content.len);
            if (rc == UTILITY_SUCCESS) rc = diff_writer_append_eol(&w, base_lines[bpos].eol);
            if (rc != UTILITY_SUCCESS) {
                return rc;
            }
            bpos++;
        }
        end_li = hunks[hi].line_count - hunks[hi].trim_trail;
        for (li = hunks[hi].trim_lead; li < end_li; li++) {
            const patch_hunk_line_t *hl = &hlines[hunks[hi].line_offset + li];
            if (hl->kind == DIFF_HLINE_DEL) {
                continue;
            }
            rc = diff_writer_append_bytes(&w, hl->content.data, hl->content.len);
            if (rc == UTILITY_SUCCESS) rc = diff_writer_append_eol(&w, hl->eol);
            if (rc != UTILITY_SUCCESS) {
                return rc;
            }
        }
        bpos = hunks[hi].apply_base_end;
    }
    while (bpos < base_count) {
        rc = diff_writer_append_bytes(&w, base_lines[bpos].content.data, base_lines[bpos].content.len);
        if (rc == UTILITY_SUCCESS) rc = diff_writer_append_eol(&w, base_lines[bpos].eol);
        if (rc != UTILITY_SUCCESS) {
            return rc;
        }
        bpos++;
    }

    w.buf[w.len] = '\0';
    out_patched->data = w.buf;
    out_patched->len  = w.len;
    return UTILITY_SUCCESS;
}

utility_error_t utility_diff_patch_apply(
    utility_slice_t base_text,
    utility_slice_t patch_text,
    const utility_patch_opts_t *opts,
    const utility_sec_symlink_table_t *symlinks,
    utility_arena_t *scratch_arena,
    utility_arena_t *out_arena,
    utility_slice_t *out_patched,
    utility_slice_t *out_rejects,
    utility_patch_result_t *out_result,
    utility_diag_t *diag
) {
    utility_patch_opts_t eff_opts;
    utility_arena_mark_t scratch_mark;
    utility_arena_mark_t out_mark;
    diff_line_t *base_lines = NULL;
    size_t base_count = 0U;
    diff_line_t *patch_lines = NULL;
    size_t patch_line_count = 0U;
    size_t idx = 0U;
    utility_slice_t old_hdr_raw = utility_slice_empty();
    utility_slice_t new_hdr_raw = utility_slice_empty();
    utility_slice_t resolved_old = utility_slice_empty();
    utility_slice_t resolved_new = utility_slice_empty();
    utility_slice_t chosen_target = utility_slice_empty();
    utility_u32_t file_action = UTILITY_DIFF_ACTION_MODIFY;
    patch_hunk_t *hunks = NULL;
    size_t hunk_count = 0U;
    patch_hunk_line_t *hlines = NULL;
    size_t hline_count = 0U;
    size_t min_next_old_idx = 0U;
    size_t hunks_applied = 0U;
    size_t hunks_rejected = 0U;
    size_t max_fuzz_used = 0U;
    utility_error_t rc;
    void *mem = NULL;

    if (diag) {
        utility_diag_clear(diag);
    }
    if (out_patched) {
        *out_patched = utility_slice_empty();
    }
    if (out_rejects) {
        *out_rejects = utility_slice_empty();
    }
    if (out_result) {
        memset(out_result, 0, sizeof(*out_result));
    }

    if (!scratch_arena || !out_arena) {
        diff_set_diag(diag, UTILITY_ERROR_NULL_POINTER, 0U, 0U, 0U, "null arena pointer");
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (scratch_arena == out_arena) {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, 0U, 0U, 0U, "scratch_arena must not alias out_arena");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (!symlinks) {
        diff_set_diag(diag, UTILITY_ERR_SEC_SYMLINK_ESCAPE, 0U, 0U, 0U, "missing symlink table (fail closed)");
        return UTILITY_ERR_SEC_SYMLINK_ESCAPE;
    }

    utility_patch_opts_defaults(&eff_opts);
    if (opts) {
        eff_opts = *opts;
        if (eff_opts.max_lines == 0U) {
            eff_opts.max_lines = UTILITY_DIFF_DEFAULT_MAX_LINES;
        }
        if (eff_opts.max_hunks == 0U) {
            eff_opts.max_hunks = UTILITY_DIFF_DEFAULT_MAX_HUNKS;
        }
    }
    if (eff_opts.max_fuzz > UTILITY_DIFF_MAX_FUZZ) {
        diff_set_diag(diag, UTILITY_ERR_SEC_BOMB_CAP, 0U, 0U, 0U, "max_fuzz exceeds hard cap (2)");
        return UTILITY_ERR_SEC_BOMB_CAP;
    }
    if (eff_opts.max_lines > UTILITY_DIFF_HARD_MAX_LINES) {
        diff_set_diag(diag, UTILITY_ERR_SEC_BOMB_CAP, 0U, 0U, 0U, "max_lines exceeds 0x3FFFFFFF hard cap");
        return UTILITY_ERR_SEC_BOMB_CAP;
    }
    if (eff_opts.max_hunks > UTILITY_DIFF_HARD_MAX_HUNKS) {
        diff_set_diag(diag, UTILITY_ERR_SEC_BOMB_CAP, 0U, 0U, 0U, "max_hunks exceeds hard cap");
        return UTILITY_ERR_SEC_BOMB_CAP;
    }

    scratch_mark = utility_arena_mark(scratch_arena);
    out_mark = utility_arena_mark(out_arena);

    /* Fail-closed NUL scan & line split on both base_text and patch_text */
    rc = diff_split_lines(base_text, eff_opts.max_lines, scratch_arena, &base_lines, &base_count, diag);
    if (rc != UTILITY_SUCCESS) {
        goto fail_hard;
    }
    rc = diff_split_lines(patch_text, eff_opts.max_lines, scratch_arena, &patch_lines, &patch_line_count, diag);
    if (rc != UTILITY_SUCCESS) {
        goto fail_hard;
    }
    if (patch_line_count == 0U) {
        rc = UTILITY_ERROR_INVALID_INPUT;
        diff_set_diag(diag, rc, 0U, 0U, 0U, "empty patch input");
        goto fail_hard;
    }

    /* Locate single-file header pair ("--- " immediately followed by "+++ ") */
    while (idx < patch_line_count) {
        utility_slice_t c = patch_lines[idx].content;
        if (patch_starts_with_cstr(c, "--- ")) {
            break;
        }
        if (patch_starts_with_cstr(c, "+++ ") || patch_starts_with_cstr(c, "@@ ")) {
            rc = UTILITY_ERROR_INVALID_INPUT;
            diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "missing '--- ' header before '+++ ' or hunk");
            goto fail_hard;
        }
        idx++;
    }
    if (idx + 1U >= patch_line_count ||
        !patch_starts_with_cstr(patch_lines[idx].content, "--- ") ||
        !patch_starts_with_cstr(patch_lines[idx + 1U].content, "+++ ")) {
        rc = UTILITY_ERROR_INVALID_INPUT;
        diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "missing unified '--- '/'+++ ' file header pair");
        goto fail_hard;
    }

    /* Extract paths & strip optional tab-separated timestamps */
    {
        utility_slice_t old_tail = utility_slice_empty();
        utility_slice_t new_tail = utility_slice_empty();
        int old_is_devnull;
        int new_is_devnull;

        (void)utility_slice_sub(patch_lines[idx].content, 4U, patch_lines[idx].content.len - 4U, &old_tail);
        (void)utility_slice_sub(patch_lines[idx + 1U].content, 4U, patch_lines[idx + 1U].content.len - 4U, &new_tail);
        old_hdr_raw = patch_strip_header_timestamp(old_tail);
        new_hdr_raw = patch_strip_header_timestamp(new_tail);

        old_is_devnull = utility_slice_eq_cstr(old_hdr_raw, "/dev/null");
        new_is_devnull = utility_slice_eq_cstr(new_hdr_raw, "/dev/null");

        if (old_is_devnull && new_is_devnull) {
            rc = UTILITY_ERROR_INVALID_INPUT;
            diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "both patch headers are /dev/null");
            goto fail_hard;
        }

        if (old_is_devnull) {
            file_action = UTILITY_DIFF_ACTION_CREATE;
            rc = utility_diff_resolve_target_path(new_hdr_raw, eff_opts.strip_components, symlinks,
                                                  scratch_arena, &resolved_new, diag);
            if (rc != UTILITY_SUCCESS) {
                goto fail_hard;
            }
            if (base_count > 0U) {
                rc = UTILITY_ERROR_INVALID_INPUT;
                diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "cannot apply /dev/null creation patch to non-empty base");
                goto fail_hard;
            }
            chosen_target = resolved_new;
        } else if (new_is_devnull) {
            file_action = UTILITY_DIFF_ACTION_DELETE;
            rc = utility_diff_resolve_target_path(old_hdr_raw, eff_opts.strip_components, symlinks,
                                                  scratch_arena, &resolved_old, diag);
            if (rc != UTILITY_SUCCESS) {
                goto fail_hard;
            }
            chosen_target = resolved_old;
        } else {
            file_action = UTILITY_DIFF_ACTION_MODIFY;
            rc = utility_diff_resolve_target_path(old_hdr_raw, eff_opts.strip_components, symlinks,
                                                  scratch_arena, &resolved_old, diag);
            if (rc != UTILITY_SUCCESS) {
                goto fail_hard;
            }
            rc = utility_diff_resolve_target_path(new_hdr_raw, eff_opts.strip_components, symlinks,
                                                  scratch_arena, &resolved_new, diag);
            if (rc != UTILITY_SUCCESS) {
                goto fail_hard;
            }
            chosen_target = resolved_new;
        }
    }
    idx += 2U;

    /* Allocate hunk table & hunk line table in scratch_arena (bounded by patch_line_count) */
    {
        size_t max_possible_hunks = (patch_line_count < eff_opts.max_hunks) ? patch_line_count : eff_opts.max_hunks;
        if (max_possible_hunks == 0U) {
            max_possible_hunks = 1U;
        }
        rc = utility_arena_calloc(scratch_arena, max_possible_hunks, sizeof(patch_hunk_t), &mem);
        if (rc != UTILITY_SUCCESS) {
            diff_set_diag(diag, rc, 0U, 0U, 0U, "scratch arena exhausted allocating hunk table");
            goto fail_hard;
        }
        hunks = (patch_hunk_t *)mem;

        rc = utility_arena_calloc(scratch_arena, patch_line_count, sizeof(patch_hunk_line_t), &mem);
        if (rc != UTILITY_SUCCESS) {
            diff_set_diag(diag, rc, 0U, 0U, 0U, "scratch arena exhausted allocating hunk lines");
            goto fail_hard;
        }
        hlines = (patch_hunk_line_t *)mem;
    }

    /* Parse all hunks strictly (checking multi-file headers ONLY when rem_old == 0 && rem_new == 0) */
    {
        size_t rem_old = 0U;
        size_t rem_new = 0U;
        int in_hunk = 0;
        int last_had_noeol = 0;
        patch_hunk_t *cur = NULL;

        while (idx < patch_line_count) {
            utility_slice_t c = patch_lines[idx].content;
            unsigned char peol = patch_lines[idx].eol;

            if (!in_hunk || (rem_old == 0U && rem_new == 0U)) {
                /*
                 * Check for trailing "\ No newline at end of file" belonging to the
                 * final line of the just-finished hunk.
                 */
                if (patch_is_no_newline_line(c)) {
                    if (in_hunk && cur && cur->line_count > 0U && !last_had_noeol) {
                        hlines[hline_count - 1U].eol = DIFF_EOL_NONE;
                        last_had_noeol = 1;
                        idx++;
                        continue;
                    }
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "orphan or duplicate '\\ No newline' marker");
                    goto fail_hard;
                }

                /* Outside active hunk: enforce single-file boundary */
                if (patch_starts_with_cstr(c, "--- ") ||
                    patch_starts_with_cstr(c, "+++ ") ||
                    patch_starts_with_cstr(c, "diff ")) {
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "multi-file patch rejected (single-file enforced)");
                    goto fail_hard;
                }

                if (!patch_starts_with_cstr(c, "@@ ")) {
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "unexpected line outside hunk");
                    goto fail_hard;
                }

                if (hunk_count >= eff_opts.max_hunks) {
                    rc = UTILITY_ERR_SEC_BOMB_CAP;
                    diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "hunk count exceeds max_hunks cap");
                    goto fail_hard;
                }

                cur = &hunks[hunk_count];
                rc = patch_parse_hunk_header(c, idx + 1U, cur, diag);
                if (rc != UTILITY_SUCCESS) {
                    goto fail_hard;
                }

                /* Enforce monotonic non-overlapping order (allows consecutive hunks after old_count == 0) */
                if (hunk_count > 0U && cur->old_idx < min_next_old_idx) {
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "out-of-order or overlapping hunk");
                    goto fail_hard;
                }
                if (utility_sec_add_size(cur->old_idx, cur->old_count, &min_next_old_idx) != UTILITY_SUCCESS) {
                    rc = UTILITY_ERR_SEC_OVERFLOW;
                    diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "hunk span overflow");
                    goto fail_hard;
                }

                cur->line_offset = hline_count;
                cur->line_count  = 0U;
                rem_old = cur->old_count;
                rem_new = cur->new_count;
                in_hunk = 1;
                last_had_noeol = 0;
                hunk_count++;
                idx++;
                continue;
            }

            /* Active hunk body (rem_old > 0 || rem_new > 0) */
            if (patch_is_no_newline_line(c)) {
                if (!cur || cur->line_count == 0U || last_had_noeol) {
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "leading or duplicate '\\ No newline' marker");
                    goto fail_hard;
                }
                hlines[hline_count - 1U].eol = DIFF_EOL_NONE;
                last_had_noeol = 1;
                idx++;
                continue;
            }

            if (c.len == 0U) {
                rc = UTILITY_ERROR_INVALID_INPUT;
                diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "empty unprefixed line inside hunk");
                goto fail_hard;
            }

            {
                char tag = c.data[0];
                patch_hunk_line_t *hl = &hlines[hline_count];
                utility_slice_t body = utility_slice_empty();

                (void)utility_slice_sub(c, 1U, c.len - 1U, &body);
                hl->content = body;
                hl->eol     = (peol == DIFF_EOL_NONE) ? DIFF_EOL_LF : peol;
                hl->pad0    = 0U;
                hl->pad1    = 0U;

                if (tag == ' ') {
                    if (rem_old == 0U || rem_new == 0U) {
                        rc = UTILITY_ERROR_INVALID_INPUT;
                        diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "hunk context line exceeds declared counts");
                        goto fail_hard;
                    }
                    hl->kind = DIFF_HLINE_CTX;
                    rem_old--;
                    rem_new--;
                } else if (tag == '-') {
                    if (rem_old == 0U) {
                        rc = UTILITY_ERROR_INVALID_INPUT;
                        diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "hunk deletion line exceeds old_count");
                        goto fail_hard;
                    }
                    hl->kind = DIFF_HLINE_DEL;
                    rem_old--;
                } else if (tag == '+') {
                    if (rem_new == 0U) {
                        rc = UTILITY_ERROR_INVALID_INPUT;
                        diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "hunk addition line exceeds new_count");
                        goto fail_hard;
                    }
                    hl->kind = DIFF_HLINE_ADD;
                    rem_new--;
                } else {
                    rc = UTILITY_ERROR_INVALID_INPUT;
                    diff_set_diag(diag, rc, idx + 1U, 1U, 0U, "invalid hunk line prefix");
                    goto fail_hard;
                }

                hline_count++;
                cur->line_count++;
                last_had_noeol = 0;
                idx++;
            }
        }

        if (hunk_count == 0U) {
            rc = UTILITY_ERROR_INVALID_INPUT;
            diff_set_diag(diag, rc, 0U, 0U, 0U, "patch contains zero hunks");
            goto fail_hard;
        }
        if (rem_old != 0U || rem_new != 0U) {
            rc = UTILITY_ERR_TRUNCATED;
            diff_set_diag(diag, rc, patch_line_count, 1U, 0U, "truncated hunk body");
            goto fail_hard;
        }
    }

    /* Match all hunks against base_lines in monotonic order */
    {
        size_t hi;
        size_t min_base_pos = 0U;
        for (hi = 0U; hi < hunk_count; hi++) {
            if (patch_try_match_hunk(base_lines, base_count, hlines, &hunks[hi],
                                     eff_opts.max_fuzz, min_base_pos)) {
                hunks_applied++;
                min_base_pos = hunks[hi].apply_base_end;
                if (hunks[hi].fuzz_used > max_fuzz_used) {
                    max_fuzz_used = hunks[hi].fuzz_used;
                }
            } else {
                hunks_rejected++;
            }
        }
    }

    /*
     * Two-Stage Output Emission into out_arena:
     *   1. Copy resolved target_path into out_arena.
     *   2. If hunks_rejected > 0 && out_rejects != NULL: emit plain-text .rej.
     *   3. Emit out_patched ONLY when NOT DRY_RUN and either hunks_rejected == 0
     *      or ALLOW_PARTIAL is enabled.
     *   4. On clean-parse hunk rejection (hunks_rejected > 0), rewind ONLY
     *      scratch_arena and preserve out_arena so callers can inspect results.
     */
    {
        utility_slice_t out_target_copy = utility_slice_empty();
        int is_dry_run = ((eff_opts.flags & UTILITY_PATCH_DRY_RUN) != 0U) ? 1 : 0;
        int allow_partial = ((eff_opts.flags & UTILITY_PATCH_ALLOW_PARTIAL) != 0U) ? 1 : 0;

        rc = utility_arena_dup_slice(out_arena, chosen_target, &out_target_copy);
        if (rc != UTILITY_SUCCESS) {
            diff_set_diag(diag, rc, 0U, 0U, 0U, "out_arena exhausted copying target path");
            goto fail_hard;
        }

        if (hunks_rejected > 0U && out_rejects != NULL) {
            rc = patch_emit_rejects(old_hdr_raw, new_hdr_raw, hunks, hunk_count, hlines,
                                    out_arena, out_rejects);
            if (rc != UTILITY_SUCCESS) {
                diff_set_diag(diag, rc, 0U, 0U, 0U, "out_arena exhausted emitting reject report");
                goto fail_hard;
            }
        }

        if (out_patched != NULL) {
            if (is_dry_run || (hunks_rejected > 0U && !allow_partial)) {
                *out_patched = utility_slice_empty();
            } else {
                rc = patch_emit_output(base_lines, base_count, hunks, hunk_count, hlines,
                                       out_arena, out_patched);
                if (rc != UTILITY_SUCCESS) {
                    diff_set_diag(diag, rc, 0U, 0U, 0U, "out_arena exhausted emitting patched output");
                    goto fail_hard;
                }
            }
        }

        if (out_result) {
            out_result->target_path    = out_target_copy;
            out_result->hunks_total    = hunk_count;
            out_result->hunks_applied  = hunks_applied;
            out_result->hunks_rejected = hunks_rejected;
            out_result->fuzz_used      = max_fuzz_used;
            out_result->file_action    = file_action;
            out_result->reserved       = 0U;
        }
    }

    (void)utility_arena_reset_to(scratch_arena, scratch_mark);
    if (hunks_rejected > 0U) {
        diff_set_diag(diag, UTILITY_ERROR_INVALID_INPUT, 0U, 0U, 0U, "one or more patch hunks rejected");
        return UTILITY_ERROR_INVALID_INPUT;
    }
    return UTILITY_SUCCESS;

fail_hard:
    (void)utility_arena_reset_to(scratch_arena, scratch_mark);
    (void)utility_arena_reset_to(out_arena, out_mark);
    if (out_patched) {
        *out_patched = utility_slice_empty();
    }
    if (out_rejects) {
        *out_rejects = utility_slice_empty();
    }
    if (out_result) {
        memset(out_result, 0, sizeof(*out_result));
    }
    return rc;
}
