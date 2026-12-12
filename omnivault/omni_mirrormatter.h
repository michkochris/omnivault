/******************************************************************************
- Filename:    omni_mirrormatter.h
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Direct symlink() and link() primitives with sysroot jail containment checks
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_MIRRORMATTER_H
#define OMNI_MIRRORMATTER_H

#include "omni_matter.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int                       symbolic;    /* 1 = ln -s, 0 = hardlink */
    int                       force;       /* 1 = unlink existing link_path first */
    const char               *sysroot;     /* Optional jail root */
    omni_matter_journal_fn journal_fn;
    void                     *journal_ctx;
} omni_ln_opts_t;

omni_matter_status_t omni_mirrormatter_link(
    const omni_ln_opts_t *opts,
    const char              *target_path,
    const char              *link_path
);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_MIRRORMATTER_H */
