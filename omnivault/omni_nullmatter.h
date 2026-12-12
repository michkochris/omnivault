/******************************************************************************
- Filename:    omni_nullmatter.h
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Zero-external-binary rescue router and multi-call applet dispatcher for runepkg and arch-utils
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_NULLMATTER_H
#define OMNI_NULLMATTER_H

#include "omni_matter.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *sysroot;     /* Optional sysroot jail applied to applet paths */
    uint64_t    max_bytes;   /* Optional stream/copy bomb limit (0 = unlimited) */
    int         verbose;
} omni_nullmatter_ctx_t;

typedef int (*omni_nullmatter_fn)(
    const omni_nullmatter_ctx_t *ctx,
    int                             argc,
    char                          **argv
);

typedef struct {
    const char       *name;
    const char       *summary;
    const char       *flags[16];
    int               flag_count;
    omni_nullmatter_fn fn;
} omni_applet_desc_t;

/*
 * Returns 1 if utility_name is a registered built-in utility applet, 0 otherwise.
 */
int omni_nullmatter_is_applet(const char *utility_name);

/*
 * Retrieves the array of registered applet descriptors and total count.
 */
int omni_nullmatter_get_applets(const omni_applet_desc_t **out_applets);

/*
 * Retrieves valid command line flags for a specified utility applet.
 * Returns total flag count on success, or -1 if applet is unknown.
 */
int omni_nullmatter_get_applet_flags(
    const char   *utility_name,
    const char ***out_flags
);

/*
 * Dispatches utility_name with (argc, argv) where argv[0] is the utility name.
 * Returns standard POSIX exit code (0 on success, non-zero on error).
 */
int omni_nullmatter_dispatch(
    const omni_nullmatter_ctx_t *ctx,
    const char                     *utility_name,
    int                             argc,
    char                          **argv
);

/*
 * Prints the list of all registered clean-room applets to stdout.
 */
void omni_nullmatter_print_applets(void);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_NULLMATTER_H */
