/******************************************************************************
- Filename:    omni_archive_contracts.h
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Stage-2 clean-room C89 interface contracts locking the narrow boundaries for darkmatter (ar), fluxmatter (gz/xz/zst), submatter/oddmatter (tar), and exomatter (.deb)
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_ARCHIVE_CONTRACTS_H
#define OMNI_ARCHIVE_CONTRACTS_H

#include "omni_matter.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * 1. omni_darkmatter (ar archive stream parser)
 * ========================================================================== */
typedef struct {
    char     name[64];
    uint64_t size;
    mode_t   mode;
    long     mtime;
    uid_t    uid;
    gid_t    gid;
} omni_ar_member_t;

typedef omni_matter_status_t (*omni_ar_member_cb)(
    const omni_ar_member_t *member,
    omni_stream_t          *member_stream,
    void                      *user_ctx
);

/* Iterates all ar members directly from an abstract stream (zero /usr/bin/ar). */
omni_matter_status_t omni_darkmatter_iterate(
    omni_stream_t    *ar_stream,
    omni_ar_member_cb cb,
    void                *user_ctx
);

/* ============================================================================
 * 2. omni_fluxmatter (pluggable decompression stream dispatcher)
 * ========================================================================== */
typedef struct {
    omni_format_t fmt;
    uint64_t         max_out_bytes; /* Decompression bomb cap */
} omni_flux_opts_t;

/* Wraps compressed_in into a decompressed omni_stream_t (raw/gz/xz/zst). */
omni_matter_status_t omni_fluxmatter_open_decompress(
    omni_stream_t          *compressed_in,
    const omni_flux_opts_t *opts,
    omni_stream_t          *out_stream
);

/* ============================================================================
 * 3. omni_submatter & omni_oddmatter (USTAR + GNU/PAX tar streaming)
 * ========================================================================== */
typedef omni_matter_status_t (*omni_tar_entry_cb)(
    const omni_entry_t *entry,
    omni_stream_t      *payload_stream, /* NULL for non-regular entries */
    void                  *user_ctx
);

typedef struct {
    const char *sysroot;         /* Optional jail root for path validation */
    uint64_t    max_entry_bytes; /* Per-entry size cap */
    uint64_t    max_total_bytes; /* Cumulative archive extraction cap */
    int         strip_leading_dot;
} omni_tar_opts_t;

/* Single-pass streaming tar reader emitting normalized omni_entry_t descriptors. */
omni_matter_status_t omni_submatter_iterate(
    omni_stream_t         *tar_stream,
    const omni_tar_opts_t *opts,
    omni_tar_entry_cb      cb,
    void                     *user_ctx
);

/* ============================================================================
 * 4. omni_exomatter (.deb container orchestrator)
 * ========================================================================== */
typedef struct {
    const char *sysroot;
    const char *control_out_dir;
    const char *data_out_dir;
    uint64_t    max_total_bytes;
    int         preserve_owners;
} omni_deb_extract_opts_t;

omni_matter_status_t omni_exomatter_extract_deb(
    const char                       *deb_path,
    const omni_deb_extract_opts_t *opts
);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_ARCHIVE_CONTRACTS_H */
