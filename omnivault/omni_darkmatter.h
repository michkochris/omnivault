/******************************************************************************
- Filename:    omni_darkmatter.h
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Clean-room ISO C89 ar archive header parser replacing runtime /usr/bin/ar shellouts
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_DARKMATTER_H
#define OMNI_DARKMATTER_H

#include "omni_archive_contracts.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Lists ar archive members by invoking cb with member metadata and a bounded
 * read-only member_stream. Any unread bytes and 2-byte alignment padding are
 * automatically drained between members.
 * Declared canonically in omni_archive_contracts.h:
 *   omni_matter_status_t omni_darkmatter_iterate(
 *       omni_stream_t    *ar_stream,
 *       omni_ar_member_cb cb,
 *       void                *user_ctx
 *   );
 */

/*
 * Convenience helper: opens an ar file on disk and extracts all members into
 * out_dir (jail-checked when sysroot is non-NULL).
 */
omni_matter_status_t omni_darkmatter_extract_file(
    const char *ar_path,
    const char *out_dir,
    const char *sysroot,
    uint64_t    max_total_bytes
);

/*
 * Assembles member_paths into a Debian-compliant ar archive at out_ar_path.
 * Emits "!<arch>\n", 60-byte headers for each member, and odd-length '\n' pads.
 */
omni_matter_status_t omni_darkmatter_create_ar(
    const char *out_ar_path,
    const char *member_paths[],
    int         member_count
);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_DARKMATTER_H */
