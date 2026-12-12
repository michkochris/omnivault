/******************************************************************************
- Filename:    omni_oddmatter.h
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Extended tar format handler for GNU longnames (L/K) and POSIX PAX (x/g) extended headers
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_ODDMATTER_H
#define OMNI_ODDMATTER_H

#include "omni_matter.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int      has_path;
    char     path[PATH_MAX];
    int      has_linkname;
    char     linkname[PATH_MAX];
    int      has_size;
    uint64_t size;
    int      has_uid;
    uid_t    uid;
    int      has_gid;
    gid_t    gid;
    int      has_mtime;
    long     mtime_sec;
    long     mtime_nsec;
} omni_odd_overrides_t;

typedef struct {
    omni_odd_overrides_t global_ov;
    omni_odd_overrides_t next_ov;
} omni_oddmatter_state_t;

void omni_oddmatter_init(omni_oddmatter_state_t *state);

/*
 * Parses POSIX PAX extended header payload ("<len> <key>=<value>\n").
 * If is_global != 0 ('g'), updates global defaults; otherwise ('x'), updates next_ov.
 */
omni_matter_status_t omni_oddmatter_parse_pax(
    omni_oddmatter_state_t *state,
    int                        is_global,
    const unsigned char       *buf,
    size_t                     len
);

/*
 * Parses GNU tar 'L' (long path) or 'K' (long linkname) extended payload.
 */
omni_matter_status_t omni_oddmatter_parse_gnu_long(
    omni_oddmatter_state_t *state,
    char                       typeflag,
    const unsigned char       *buf,
    size_t                     len
);

/*
 * Applies active global and per-entry overrides to entry, then resets next_ov.
 */
void omni_oddmatter_apply_and_reset(
    omni_oddmatter_state_t *state,
    omni_entry_t           *entry
);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_ODDMATTER_H */
