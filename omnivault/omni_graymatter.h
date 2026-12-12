/******************************************************************************
- Filename:    omni_graymatter.h
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Static C89 <-> C++ ABI FFI bridge exposing the clean-room matter core to C++17 runepkg and runas
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_GRAYMATTER_H
#define OMNI_GRAYMATTER_H

#include "omni_matter.h"
#include "omni_redmatter.h"

#define OMNI_GRAYMATTER_ABI_VERSION 1U

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned int abi_version;
    const char  *sysroot;
    uint64_t     max_bytes;
    int          preserve_owners;
} omni_graymatter_ctx_t;

unsigned int omni_graymatter_abi_version(void);

int omni_graymatter_extract_deb(
    const omni_graymatter_ctx_t *ctx,
    const char                     *deb_path,
    const char                     *control_out_dir,
    const char                     *data_out_dir
);

int omni_graymatter_bootstrap_rootfs(
    const omni_graymatter_ctx_t *ctx,
    const char                     *target_root,
    const char                     *deb_arch,
    const char                     *gnu_triplet
);

int omni_graymatter_repair_sysroot(
    const omni_graymatter_ctx_t *ctx,
    const char                     *sysroot,
    int                             repair_dpkg,
    omni_redmatter_report_t     *out_report
);

int omni_graymatter_sha256_file(const char *path, char out_hex[65]);
int omni_graymatter_md5_file(const char *path, char out_hex[33]);

int omni_graymatter_dispatch_applet(
    const omni_graymatter_ctx_t *ctx,
    const char                     *utility_name,
    int                             argc,
    char                          **argv
);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_GRAYMATTER_H */
