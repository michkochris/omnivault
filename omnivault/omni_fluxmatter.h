/******************************************************************************
- Filename:    omni_fluxmatter.h
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Unified decompression stream dispatcher bridging raw, gzip (zlib), xz (liblzma), and zstd (libzstd) streams
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_FLUXMATTER_H
#define OMNI_FLUXMATTER_H

#include "omni_archive_contracts.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Returns 1 if support for the requested compression format was compiled in,
 * 0 otherwise. OMNI_FMT_RAW is always supported.
 */
int omni_fluxmatter_has_codec(omni_format_t fmt);

/*
 * Detects compression format from a filename suffix (e.g. ".gz", ".xz", ".zst").
 * Returns OMNI_FMT_RAW if uncompressed (e.g. ".tar") or unknown.
 */
omni_format_t omni_fluxmatter_format_from_name(const char *filename);

/*
 * Decompresses an entire input stream to an output stream using the specified
 * codec and bomb cap (used by gzip -dc / xz -dc / zstd -dc applets).
 */
omni_matter_status_t omni_fluxmatter_decompress_stream(
    omni_stream_t *in_stream,
    omni_stream_t *out_stream,
    omni_format_t  fmt,
    uint64_t          max_out_bytes
);

/*
 * Compresses an entire input stream to an output stream using the specified
 * codec (used by package build and tar compression routines).
 * If the codec is not compiled in or OMNI_FMT_RAW is requested, passes
 * stream data directly uncompressed.
 */
omni_matter_status_t omni_fluxmatter_compress_stream(
    omni_stream_t *in_stream,
    omni_stream_t *out_stream,
    omni_format_t  fmt
);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_FLUXMATTER_H */
