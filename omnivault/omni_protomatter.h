/******************************************************************************
- Filename:    omni_protomatter.h
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Target rootfs / chroot / /mnt/runepkg bootstrapper creating Debian-compliant usrmerge FHS skeletons with zero shellouts
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_PROTOMATTER_H
#define OMNI_PROTOMATTER_H

#include "omni_matter.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *deb_arch;    /* e.g. "amd64", "arm64", "riscv64" */
    const char *gnu_triplet; /* e.g. "x86_64-linux-gnu", "aarch64-linux-gnu" */
    int         usr_merge;   /* 1 = create /bin->usr/bin, /sbin->usr/sbin, /lib->usr/lib */
    int         seed_dpkg;   /* 1 = create /var/lib/dpkg/status and /var/lib/dpkg/info */
} omni_proto_opts_t;

/*
 * Bootstraps a clean-room bare-metal target rootfs / chroot skeleton inside
 * target_root using only neomatter, mirrormatter, and spinmatter.
 */
omni_matter_status_t omni_protomatter_bootstrap_rootfs(
    const char                 *target_root,
    const omni_proto_opts_t *opts
);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_PROTOMATTER_H */
