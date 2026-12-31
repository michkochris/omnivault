/******************************************************************************
- Filename:    utility_diagnostic.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Layer 0 Gen 2b Multi-File Diagnostic Collector & Plain-Text
               Formatter (Pure ANSI C89, Zero Direct Heap, Zero <stdio.h>,
               Zero <ctype.h>, Zero getenv).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "utility_diagnostic.h"
#include <string.h>

static void diag_buf_append(char *buf, size_t cap, size_t *pos, const char *s, size_t len)
{
    size_t avail;
    size_t n;

    if (cap == 0U || *pos + 1U >= cap) {
        return;
    }
    avail = (cap - 1U) - *pos;
    n = (len < avail) ? len : avail;
    if (n > 0U) {
        memcpy(buf + *pos, s, n);
        *pos += n;
    }
}

static void diag_buf_append_cstr(char *buf, size_t cap, size_t *pos, const char *s)
{
    if (s == NULL) {
        return;
    }
    diag_buf_append(buf, cap, pos, s, strlen(s));
}

static void diag_buf_append_u32(char *buf, size_t cap, size_t *pos, utility_u32_t v, size_t min_digits)
{
    char tmp[16];
    size_t n = 0U;

    if (v == 0U) {
        tmp[n++] = '0';
    } else {
        while (v > 0U && n < sizeof(tmp)) {
            tmp[n++] = (char)('0' + (v % 10U));
            v /= 10U;
        }
    }
    while (n < min_digits && n < sizeof(tmp)) {
        tmp[n++] = '0';
    }
    while (n > 0U) {
        char ch = tmp[--n];
        diag_buf_append(buf, cap, pos, &ch, 1U);
    }
}

static const char *diag_sev_label(utility_u32_t sev)
{
    if (sev == UTILITY_DIAG_SEV_NOTE)  return "note";
    if (sev == UTILITY_DIAG_SEV_WARN)  return "warning";
    if (sev == UTILITY_DIAG_SEV_ERROR) return "error";
    if (sev == UTILITY_DIAG_SEV_FATAL) return "fatal";
    return "error";
}

static char diag_sev_prefix(utility_u32_t sev)
{
    if (sev == UTILITY_DIAG_SEV_NOTE)  return 'N';
    if (sev == UTILITY_DIAG_SEV_WARN)  return 'W';
    if (sev == UTILITY_DIAG_SEV_FATAL) return 'F';
    return 'E';
}

utility_error_t utility_diag_bag_init(
    utility_diag_bag_t *bag,
    utility_arena_t *arena,
    const utility_intern_t *intern,
    utility_u32_t max_diags
)
{
    void *raw_items = NULL;
    utility_error_t rc;

    if (bag == NULL || arena == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }

    memset(bag, 0, sizeof(*bag));

    if (max_diags == 0U) {
        max_diags = UTILITY_DIAG_DEFAULT_MAX_DIAGS;
    }
    if (max_diags > UTILITY_DIAG_HARD_MAX_DIAGS) {
        return UTILITY_ERROR_SIZE_LIMIT;
    }

    rc = utility_arena_calloc(arena, (size_t)max_diags, sizeof(utility_diag_item_t), &raw_items);
    if (rc != UTILITY_SUCCESS) {
        return rc;
    }

    bag->arena            = arena;
    bag->intern           = intern;
    bag->items            = (utility_diag_item_t *)raw_items;
    bag->max_diags        = max_diags;
    bag->count            = 0U;
    bag->suppressed_count = 0U;
    bag->error_count      = 0U;
    bag->warn_count       = 0U;

    return UTILITY_SUCCESS;
}

utility_error_t utility_diag_bag_emit(
    utility_diag_bag_t *bag,
    utility_u32_t severity,
    utility_u32_t code,
    utility_sym_id_t file_id,
    utility_u32_t line,
    utility_u32_t col,
    utility_u32_t span_len,
    utility_u32_t parent_idx,
    const char *msg_cstr,
    utility_u32_t *out_idx
)
{
    utility_slice_t src_msg;
    utility_slice_t dup_msg;
    utility_diag_item_t *item;
    utility_u32_t idx;
    utility_error_t rc;

    if (out_idx != NULL) {
        *out_idx = UTILITY_DIAG_NO_PARENT;
    }
    if (bag == NULL || bag->arena == NULL || bag->items == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (severity > UTILITY_DIAG_SEV_FATAL) {
        return UTILITY_ERROR_INVALID_INPUT;
    }
    if (parent_idx != UTILITY_DIAG_NO_PARENT && parent_idx >= bag->count) {
        return UTILITY_ERROR_INVALID_INPUT;
    }

    if (severity >= UTILITY_DIAG_SEV_ERROR) {
        bag->error_count++;
    } else if (severity == UTILITY_DIAG_SEV_WARN) {
        bag->warn_count++;
    }

    if (bag->count >= bag->max_diags) {
        bag->suppressed_count++;
        return UTILITY_ERROR_SIZE_LIMIT;
    }

    src_msg = (msg_cstr != NULL) ? utility_slice_from_cstr(msg_cstr) : utility_slice_from_cstr("");
    rc = utility_arena_dup_slice(bag->arena, src_msg, &dup_msg);
    if (rc != UTILITY_SUCCESS) {
        bag->suppressed_count++;
        return rc;
    }

    idx = bag->count++;
    item = &bag->items[idx];
    item->severity   = severity;
    item->code       = code;
    item->file_id    = file_id;
    item->line       = line;
    item->col        = col;
    item->span_len   = span_len;
    item->parent_idx = parent_idx;
    item->reserved   = 0U;
    item->msg_slice  = dup_msg;

    if (out_idx != NULL) {
        *out_idx = idx;
    }
    return UTILITY_SUCCESS;
}

utility_error_t utility_diag_bag_ingest_diag(
    utility_diag_bag_t *bag,
    utility_u32_t severity,
    utility_sym_id_t file_id,
    utility_u32_t parent_idx,
    const utility_diag_t *src,
    utility_u32_t *out_idx
)
{
    utility_u32_t code_u32;
    const char *msg;

    if (src == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    code_u32 = (src->code < 0) ? (utility_u32_t)(-(int)src->code) : (utility_u32_t)src->code;
    msg = (src->msg != NULL) ? src->msg : "diagnostic error";
    return utility_diag_bag_emit(
        bag,
        severity,
        code_u32,
        file_id,
        (utility_u32_t)src->line,
        (utility_u32_t)src->col,
        1U,
        parent_idx,
        msg,
        out_idx
    );
}

utility_u32_t utility_diag_bag_count(
    const utility_diag_bag_t *bag,
    utility_u32_t min_severity
)
{
    utility_u32_t i;
    utility_u32_t total = 0U;

    if (bag == NULL || bag->items == NULL) {
        return 0U;
    }
    for (i = 0U; i < bag->count; i++) {
        if (bag->items[i].severity >= min_severity) {
            total++;
        }
    }
    return total;
}

int utility_diag_bag_has_errors(const utility_diag_bag_t *bag)
{
    if (bag == NULL) {
        return 0;
    }
    return (bag->error_count > 0U) ? 1 : 0;
}

utility_u32_t utility_diag_bag_suppressed(const utility_diag_bag_t *bag)
{
    if (bag == NULL) {
        return 0U;
    }
    return bag->suppressed_count;
}

utility_error_t utility_diag_bag_get(
    const utility_diag_bag_t *bag,
    utility_u32_t idx,
    utility_diag_item_t *out_item
)
{
    if (bag == NULL || out_item == NULL || bag->items == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (idx >= bag->count) {
        return UTILITY_ERR_NOT_FOUND;
    }
    *out_item = bag->items[idx];
    return UTILITY_SUCCESS;
}

utility_error_t utility_diag_bag_format_line(
    const utility_diag_bag_t *bag,
    utility_u32_t idx,
    char *buf,
    size_t buf_cap,
    size_t *out_len
)
{
    const utility_diag_item_t *item;
    const char *fname = "<unknown>";
    size_t pos = 0U;
    char pfx;

    if (bag == NULL || buf == NULL || bag->items == NULL) {
        return UTILITY_ERROR_NULL_POINTER;
    }
    if (buf_cap == 0U) {
        return UTILITY_ERROR_BUFFER_OVERFLOW;
    }
    if (idx >= bag->count) {
        buf[0] = '\0';
        if (out_len != NULL) *out_len = 0U;
        return UTILITY_ERR_NOT_FOUND;
    }

    item = &bag->items[idx];
    if (bag->intern != NULL && item->file_id != UTILITY_SYM_INVALID) {
        const char *resolved = utility_intern_cstr_by_id(bag->intern, item->file_id);
        if (resolved != NULL && resolved[0] != '\0') {
            fname = resolved;
        }
    }

    diag_buf_append_cstr(buf, buf_cap, &pos, fname);
    diag_buf_append_cstr(buf, buf_cap, &pos, ":");
    diag_buf_append_u32(buf, buf_cap, &pos, item->line, 1U);
    diag_buf_append_cstr(buf, buf_cap, &pos, ":");
    diag_buf_append_u32(buf, buf_cap, &pos, item->col, 1U);
    diag_buf_append_cstr(buf, buf_cap, &pos, ": ");
    diag_buf_append_cstr(buf, buf_cap, &pos, diag_sev_label(item->severity));
    if (item->code > 0U) {
        pfx = diag_sev_prefix(item->severity);
        diag_buf_append_cstr(buf, buf_cap, &pos, "[");
        diag_buf_append(buf, buf_cap, &pos, &pfx, 1U);
        diag_buf_append_u32(buf, buf_cap, &pos, item->code, 4U);
        diag_buf_append_cstr(buf, buf_cap, &pos, "]");
    }
    diag_buf_append_cstr(buf, buf_cap, &pos, ": ");
    if (item->msg_slice.data != NULL && item->msg_slice.len > 0U) {
        diag_buf_append(buf, buf_cap, &pos, item->msg_slice.data, item->msg_slice.len);
    }

    buf[pos] = '\0';
    if (out_len != NULL) {
        *out_len = pos;
    }
    return UTILITY_SUCCESS;
}
