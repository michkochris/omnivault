/******************************************************************************
- Filename:    omni_voidmatter.h
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Non-symlink-following safe recursive directory/file removal engine with root-protection and journal callbacks
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_VOIDMATTER_H
#define OMNI_VOIDMATTER_H

#include "omni_matter.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int                       recursive;   /* 1 = rm -r */
    int                       force;       /* 1 = ignore ENOENT */
    const char               *sysroot;     /* Optional jail root; refuses to delete sysroot itself or "/" */
    omni_matter_journal_fn journal_fn;  /* Optional rollback/audit journal callback */
    void                     *journal_ctx;
} omni_rm_opts_t;

omni_matter_status_t omni_voidmatter_remove(
    const omni_rm_opts_t *opts,
    const char              *path
);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_VOIDMATTER_H */
