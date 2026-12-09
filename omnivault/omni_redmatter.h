/******************************************************************************
- Filename:    omni_redmatter.h
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Emergency host/sysroot repair engine diagnosing broken/looping symlinks and corrupted dpkg status stanzas
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_REDMATTER_H
#define OMNI_REDMATTER_H

#include "omni_matter.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int total_symlinks;
    int broken_symlinks;
    int looping_symlinks;
    int jail_escapes;
    int dpkg_status_present;
    int dpkg_status_repaired;
} omni_redmatter_report_t;

/*
 * Recursively scans sysroot for broken, looping, or jail-escaping symlinks
 * using omni_truematter_readlink_f (zero external find/readlink shellouts).
 */
omni_matter_status_t omni_redmatter_scan_symlinks(
    const char                 *sysroot,
    omni_redmatter_report_t *out_report,
    omni_matter_journal_fn   journal_fn,
    void                       *journal_ctx
);

/*
 * Audits <sysroot>/var/lib/dpkg/status for truncated or missing-Package-header
 * stanzas; if repair != 0, atomically rewrites a clean status file (backing up
 * the original to status.redmatter.bak) and ensures /var/lib/dpkg/info exists.
 */
omni_matter_status_t omni_redmatter_audit_dpkg_status(
    const char                 *sysroot,
    int                         repair,
    omni_redmatter_report_t *out_report
);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_REDMATTER_H */
