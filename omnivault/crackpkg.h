/******************************************************************************
 * Filename:    crackpkg.h
 * Author:      <michkochris@gmail.com>
 * Date:        2026-12-22
 * Description: Root-capable, zero-external-dependency GPLv3 Arch Linux source
 *              builder (makepkg replacement) linked directly against Layer 0
 *              libarchutils.a. Parses PKGBUILD in pure C, fetches & SHA-256
 *              verifies sources, executes prepare/build/check/package cleanly
 *              as root or non-root without fakeroot, verifies ELF e_machine
 *              ArchGate, writes upstream-pacman-compatible USTAR with
 *              .PKGINFO/.BUILDINFO/gzip-.MTREE first, and packs .pkg.tar.{zst,gz,tar}
 *              using Layer 0 clean-room codecs.
 * LICENSE:     GPL v3
 ******************************************************************************/

#ifndef CRACKPKG_H
#define CRACKPKG_H

#include "utility_config.h"
#include "utility_tri_pkg.h"
#include <stdio.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CRACKPKG_MAX_ARRAY   32
#define CRACKPKG_MAX_ARCH     8
#define CRACKPKG_MAX_STR    512

typedef struct {
    char pkgname[128];
    char pkgver[64];
    char pkgrel[32];
    char epoch[16];
    char pkgdesc[256];
    char url[256];
    char install_script[256];

    char arch[CRACKPKG_MAX_ARCH][32];
    size_t arch_count;

    char license[CRACKPKG_MAX_ARCH][64];
    size_t license_count;

    char depends[CRACKPKG_MAX_ARRAY][128];
    size_t depends_count;

    char makedepends[CRACKPKG_MAX_ARRAY][128];
    size_t makedepends_count;

    char backup[CRACKPKG_MAX_ARRAY][256];
    size_t backup_count;

    char source[CRACKPKG_MAX_ARRAY][CRACKPKG_MAX_STR];
    size_t source_count;

    char sha256sums[CRACKPKG_MAX_ARRAY][128];
    size_t sha256sums_count;

    int has_prepare;
    int has_build;
    int has_check;
    int has_package;
} crackpkg_recipe_t;

typedef struct {
    const char *pkgbuild_path;
    const char *pack_dir;
    const char *out_dir;
    const char *work_dir;
    const char *format;          /* "zst" (default), "gz", or "tar" */
    const char *target_spec;     /* Optional --target=<arch>:<triplet> */
    const char *config_path;
    const char *install_root;
    const char *override_pkgname;
    const char *override_pkgver;
    const char *override_pkgrel;
    const char *override_arch;
    int         allow_live_root;
    int         do_install;
    int         skip_checksums;
    int         no_check;
    int         clean_after;
    int         print_srcinfo;
    int         verbose;
} crackpkg_opts_t;

/* Pure-C PKGBUILD parser & .SRCINFO generator (crackpkg_builder.c) */
int crackpkg_parse_pkgbuild(const char *path, crackpkg_recipe_t *out);
void crackpkg_print_srcinfo(const crackpkg_recipe_t *r, FILE *out);

/* Source downloader + Layer 0 SHA-256 verifier (crackpkg_builder.c) */
int crackpkg_fetch_and_verify_sources(
    const crackpkg_recipe_t *r,
    const char *pkgbuild_dir,
    const char *srcdir,
    const utility_tri_cfg_t *cfg,
    int skip_checksums,
    int verbose
);

/* Root-capable isolated subshell builder (crackpkg_builder.c) */
int crackpkg_run_build(
    const crackpkg_recipe_t *r,
    const char *pkgbuild_path,
    const char *srcdir,
    const char *pkgdir,
    const char *carch,
    const char *chost,
    int no_check,
    int verbose
);

/* Native USTAR + gzip-.MTREE + ZSTD/GZIP/TAR packer with ArchGate ELF check (crackpkg_pack.c) */
int crackpkg_pack_dir(
    const crackpkg_recipe_t *r,
    const char *pkgdir,
    const char *install_script_path,
    const char *out_dir,
    const char *format,
    const char *target_arch_override,
    int verbose,
    char *out_pkg_path,
    size_t out_pkg_path_sz
);

/* CLI entry points (crackpkg_cli.c) */
int crackpkg_dispatch_args(int argc, char **argv);
int crackpkg_main(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* CRACKPKG_H */
