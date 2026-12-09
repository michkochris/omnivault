/******************************************************************************
- Filename:    omni_graymatter.c
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Clean-room ISO C89 FFI facade connecting the low-level matter rescue core to C++17 runepkg and runas
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#include <string.h>

#include "omni_digest.h"
#include "omni_exomatter.h"
#include "omni_graymatter.h"
#include "omni_nullmatter.h"
#include "omni_protomatter.h"

unsigned int omni_graymatter_abi_version(void) {
    return OMNI_GRAYMATTER_ABI_VERSION;
}

static int validate_ctx(const omni_graymatter_ctx_t *ctx) {
    if (!ctx) {
        return 1;
    }
    return (ctx->abi_version == 0U || ctx->abi_version == OMNI_GRAYMATTER_ABI_VERSION) ? 1 : 0;
}

int omni_graymatter_extract_deb(
    const omni_graymatter_ctx_t *ctx,
    const char                     *deb_path,
    const char                     *control_out_dir,
    const char                     *data_out_dir
) {
    omni_deb_extract_opts_t eopts;

    if (!validate_ctx(ctx)) {
        return (int)OMNI_MATTER_ERR_INVAL;
    }
    memset(&eopts, 0, sizeof(eopts));
    eopts.sysroot         = ctx ? ctx->sysroot : NULL;
    eopts.control_out_dir = control_out_dir;
    eopts.data_out_dir    = data_out_dir;
    eopts.max_total_bytes = ctx ? ctx->max_bytes : 0;
    eopts.preserve_owners = ctx ? ctx->preserve_owners : 0;

    return (int)omni_exomatter_extract_deb(deb_path, &eopts);
}

int omni_graymatter_bootstrap_rootfs(
    const omni_graymatter_ctx_t *ctx,
    const char                     *target_root,
    const char                     *deb_arch,
    const char                     *gnu_triplet
) {
    omni_proto_opts_t popts;

    if (!validate_ctx(ctx)) {
        return (int)OMNI_MATTER_ERR_INVAL;
    }
    memset(&popts, 0, sizeof(popts));
    popts.deb_arch    = deb_arch;
    popts.gnu_triplet = gnu_triplet;
    popts.usr_merge   = 1;
    popts.seed_dpkg   = 1;

    return (int)omni_protomatter_bootstrap_rootfs(target_root, &popts);
}

int omni_graymatter_repair_sysroot(
    const omni_graymatter_ctx_t *ctx,
    const char                     *sysroot,
    int                             repair_dpkg,
    omni_redmatter_report_t     *out_report
) {
    omni_redmatter_report_t local_rep;
    omni_redmatter_report_t *rep;
    omni_matter_status_t st1;
    omni_matter_status_t st2;

    if (!validate_ctx(ctx)) {
        return (int)OMNI_MATTER_ERR_INVAL;
    }
    rep = out_report ? out_report : &local_rep;
    st1 = omni_redmatter_scan_symlinks(sysroot, rep, NULL, NULL);
    st2 = omni_redmatter_audit_dpkg_status(sysroot, repair_dpkg, rep);

    if (st1 != OMNI_MATTER_OK) {
        return (int)st1;
    }
    return (int)st2;
}

int omni_graymatter_sha256_file(const char *path, char out_hex[65]) {
    return (int)omni_digest_file_sha256(path, out_hex);
}

int omni_graymatter_md5_file(const char *path, char out_hex[33]) {
    return (int)omni_digest_file_md5(path, out_hex);
}

int omni_graymatter_dispatch_applet(
    const omni_graymatter_ctx_t *ctx,
    const char                     *utility_name,
    int                             argc,
    char                          **argv
) {
    omni_nullmatter_ctx_t nctx;

    if (!validate_ctx(ctx)) {
        return 1;
    }
    memset(&nctx, 0, sizeof(nctx));
    nctx.sysroot   = ctx ? ctx->sysroot : NULL;
    nctx.max_bytes = ctx ? ctx->max_bytes : 0;
    return omni_nullmatter_dispatch(&nctx, utility_name, argc, argv);
}
