/******************************************************************************
- Filename:    perlz_file_io.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Bounded, Binary-Safe, Thread-Local File & Stdin I/O for perlz
               (Phase 4a):
               - Gated behind PERLZ_CFG_FLAG_ALLOW_IO (OFF by default -> fails
                 closed with PERLZ_ERR_PERM).
               - Strict mode allowlist ("r","w","a","rb","wb","ab") — ZERO
                 Perl 5 shell/pipe open("|cmd") footguns.
               - Binary-safe bounded fread() line reading (NEVER fgets()+strlen)
                 preserving embedded NULs, long lines, and EOF without '\n',
                 metered against max_thr_mem with tiny musl-safe stack frames.
               - Strictly thread-local FILE* table (PERLZ_MAX_OPEN_FILES = 16),
                 unconditionally fclose()'d on thread teardown / error / abort,
                 and blocked from channel sends.
               Pure ANSI C89, zero <ctype.h>, zero //, zero %zu/%lld.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_internal.h"

static int pz_io_mode_normalize(const char *mode, size_t len, char out_buf[4]) {
    if (!mode || len == 0U || len > 2U) return 0;
    if (len == 1U) {
        if (mode[0] == 'r' || mode[0] == '<') { out_buf[0] = 'r'; out_buf[1] = 'b'; out_buf[2] = '\0'; return 1; }
        if (mode[0] == 'w' || mode[0] == '>') { out_buf[0] = 'w'; out_buf[1] = 'b'; out_buf[2] = '\0'; return 1; }
        if (mode[0] == 'a')                   { out_buf[0] = 'a'; out_buf[1] = 'b'; out_buf[2] = '\0'; return 1; }
        return 0;
    }
    if (len == 2U && mode[0] == '>' && mode[1] == '>') {
        out_buf[0] = 'a'; out_buf[1] = 'b'; out_buf[2] = '\0'; return 1;
    }
    if (len == 2U && mode[1] == 'b' && (mode[0] == 'r' || mode[0] == 'w' || mode[0] == 'a')) {
        out_buf[0] = mode[0]; out_buf[1] = 'b'; out_buf[2] = '\0'; return 1;
    }
    return 0;
}

void perlz_io_close_all(perlz_thr_t *thr) {
    utility_u32_t i;
    if (!thr) return;
    for (i = 0U; i < PERLZ_MAX_OPEN_FILES; i++) {
        if (thr->open_files[i] != NULL) {
            (void)fclose(thr->open_files[i]);
            thr->open_files[i] = NULL;
        }
    }
}

int perlz_io_open(
    perlz_thr_t *thr,
    const char *mode, size_t mode_len,
    const char *path, size_t path_len,
    perlz_val_t *out_fh
) {
    utility_u32_t slot = PERLZ_MAX_OPEN_FILES;
    utility_u32_t i;
    char mode_buf[4];
    char *path_copy;
    FILE *fp;

    if (!thr || !out_fh) return -1;
    if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        thr->abi_fault_override = PERLZ_ERR_PERM;
        return -1;
    }
    if (!pz_io_mode_normalize(mode, mode_len, mode_buf)) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        return -1;
    }
    if (!path || path_len == 0U || path_len > 4096U || memchr(path, '\0', path_len) != NULL) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        return -1;
    }
    for (i = 0U; i < PERLZ_MAX_OPEN_FILES; i++) {
        if (thr->open_files[i] == NULL) {
            slot = i;
            break;
        }
    }
    if (slot >= PERLZ_MAX_OPEN_FILES) {
        thr->fault = UTILITY_ERR_SEC_BOMB_CAP;
        return -1;
    }

    path_copy = (char *)perlz_thr_alloc(thr, path_len + 1U);
    if (!path_copy) return -1;
    memcpy(path_copy, path, path_len);
    path_copy[path_len] = '\0';

    fp = fopen(path_copy, mode_buf);
    perlz_thr_free(thr, path_copy, path_len + 1U);
    if (!fp) {
        *out_fh = perlz_val_undef();
        return 0;
    }

    thr->open_files[slot] = fp;
    out_fh->tag = (utility_u32_t)PERLZ_VAL_FH;
    out_fh->flags = PERLZ_VFLAG_NONE;
    out_fh->u.i = (utility_i64_t)slot;
    return 0;
}

int perlz_io_close(perlz_thr_t *thr, utility_i64_t fd_slot, int *out_ok) {
    if (!thr || !out_ok) return -1;
    *out_ok = 0;
    if (fd_slot < 0 || (utility_u64_t)fd_slot >= (utility_u64_t)PERLZ_MAX_OPEN_FILES) {
        return 0;
    }
    if (thr->open_files[(utility_u32_t)fd_slot] != NULL) {
        (void)fclose(thr->open_files[(utility_u32_t)fd_slot]);
        thr->open_files[(utility_u32_t)fd_slot] = NULL;
        *out_ok = 1;
    }
    return 0;
}

/*
 * Binary-safe bounded fread() line reader (NEVER fgets() + strlen()).
 * Preserves embedded NUL bytes, handles arbitrarily long lines up to
 * max_thr_mem, handles final lines without trailing '\n', and uses only
 * tiny stack locals safe for 128 KB static musl pthread stacks.
 */
int perlz_io_readline_fp(perlz_thr_t *thr, FILE *fp, perlz_val_t *out_val) {
    char *buf = NULL;
    size_t len = 0U;
    size_t cap = 0U;
    unsigned char byte = 0U;
    size_t got;

    if (!thr || !out_val) return -1;
    if (!fp) {
        *out_val = perlz_val_undef();
        return 0;
    }

    for (;;) {
        got = fread(&byte, 1U, 1U, fp);
        if (got == 0U) {
            if (ferror(fp)) {
                if (buf) perlz_thr_free(thr, buf, cap);
                thr->fault = UTILITY_ERROR;
                return -1;
            }
            break;
        }
        if (len + 2U > cap) {
            size_t ncap = (cap == 0U) ? 128U : (cap * 2U);
            char *nb;
            if (ncap < len + 2U) ncap = len + 2U;
            nb = (char *)perlz_thr_alloc(thr, ncap);
            if (!nb) {
                if (buf) perlz_thr_free(thr, buf, cap);
                return -1;
            }
            if (buf) {
                if (len > 0U) memcpy(nb, buf, len);
                perlz_thr_free(thr, buf, cap);
            }
            buf = nb;
            cap = ncap;
        }
        buf[len++] = (char)byte;
        if (byte == (unsigned char)'\n') break;
    }

    if (len == 0U) {
        if (buf) perlz_thr_free(thr, buf, cap);
        *out_val = perlz_val_undef();
        return 0;
    }

    if (perlz_val_str_owned(thr, buf, len, out_val) != 0) {
        perlz_thr_free(thr, buf, cap);
        return -1;
    }
    perlz_thr_free(thr, buf, cap);
    return 0;
}

int perlz_io_readline_slot(perlz_thr_t *thr, utility_i64_t fd_slot, perlz_val_t *out_val) {
    FILE *fp;
    if (!thr || !out_val) return -1;
    if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        thr->abi_fault_override = PERLZ_ERR_PERM;
        return -1;
    }
    if (fd_slot < 0 || (utility_u64_t)fd_slot >= (utility_u64_t)PERLZ_MAX_OPEN_FILES) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        return -1;
    }
    fp = thr->open_files[(utility_u32_t)fd_slot];
    if (!fp) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        return -1;
    }
    return perlz_io_readline_fp(thr, fp, out_val);
}

int perlz_io_write_slot(
    perlz_thr_t *thr,
    utility_i64_t fd_slot,
    const char *data,
    size_t len,
    int *out_ok
) {
    FILE *fp;
    if (!thr || !out_ok) return -1;
    *out_ok = 0;
    if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        thr->abi_fault_override = PERLZ_ERR_PERM;
        return -1;
    }
    if (fd_slot < 0 || (utility_u64_t)fd_slot >= (utility_u64_t)PERLZ_MAX_OPEN_FILES) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        return -1;
    }
    fp = thr->open_files[(utility_u32_t)fd_slot];
    if (!fp) {
        thr->fault = UTILITY_ERROR_INVALID_INPUT;
        return -1;
    }
    if (len == 0U) {
        *out_ok = 1;
        return 0;
    }
    if (fwrite(data, 1U, len, fp) == len) {
        *out_ok = 1;
    }
    return 0;
}
