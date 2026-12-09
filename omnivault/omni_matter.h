/******************************************************************************
- Filename:    omni_matter.h
- Author:      <michkochris@gmail.com>
- Date:        2026-11-28
- Description: Shared Layer-0 C89 contracts: status codes, narrow stream interface, and normalized entry descriptors for runepkg and arch-utils
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef OMNI_MATTER_H
#define OMNI_MATTER_H

#include "omni_portable.h"
#include <stddef.h>
#include <sys/types.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define OMNI_MAX_SYMLINK_DEPTH 40
#define OMNI_RAW_CHUNK_SIZE    16384

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Unified status codes shared across all omni_*matter modules and libarchutils.
 * Strict C89: no trailing comma on final enumerator.
 */
typedef enum {
    OMNI_MATTER_OK              =   0,
    OMNI_MATTER_ERR_INVAL       =  -1,
    OMNI_MATTER_ERR_NOMEM       =  -2,
    OMNI_MATTER_ERR_IO          =  -3,
    OMNI_MATTER_ERR_NOTFOUND    =  -4,
    OMNI_MATTER_ERR_EXISTS      =  -5,
    OMNI_MATTER_ERR_PERM        =  -6,
    OMNI_MATTER_ERR_BOUNDARY    =  -7,
    OMNI_MATTER_ERR_SYMLOOP     =  -8,
    OMNI_MATTER_ERR_LIMIT       =  -9,
    OMNI_MATTER_ERR_FORMAT      = -10,
    OMNI_MATTER_ERR_UNSUPPORTED = -11,
    OMNI_MATTER_ERR_CORRUPT     = -12,
    OMNI_MATTER_ERR_NOTDIR      = -13,
    OMNI_MATTER_ERR_ISDIR       = -14,
    OMNI_MATTER_ERR_NOTEMPTY    = -15,
    OMNI_MATTER_ERR_OVERFLOW    = -16
} omni_matter_status_t;

/*
 * Magic-byte detected container / stream / binary formats.
 */
typedef enum {
    OMNI_FMT_UNKNOWN   = 0,
    OMNI_FMT_AR        = 1,
    OMNI_FMT_TAR_USTAR = 2,
    OMNI_FMT_TAR_GNU   = 3,
    OMNI_FMT_TAR_PAX   = 4,
    OMNI_FMT_GZIP      = 5,
    OMNI_FMT_XZ        = 6,
    OMNI_FMT_ZSTD      = 7,
    OMNI_FMT_ELF       = 8,
    OMNI_FMT_RAW       = 9
} omni_format_t;

/*
 * Normalized archive / filesystem entry types.
 */
typedef enum {
    OMNI_ENTRY_REG      = 0,
    OMNI_ENTRY_DIR      = 1,
    OMNI_ENTRY_SYMLINK  = 2,
    OMNI_ENTRY_HARDLINK = 3,
    OMNI_ENTRY_CHR      = 4,
    OMNI_ENTRY_BLK      = 5,
    OMNI_ENTRY_FIFO     = 6
} omni_entry_type_t;

/*
 * Normalized entry descriptor passed from archive parsers (darkmatter/submatter/oddmatter)
 * to filesystem & metadata engines (neomatter/mirrormatter/spinmatter).
 */
typedef struct {
    char                 path[PATH_MAX];
    char                 linkname[PATH_MAX];
    omni_entry_type_t type;
    mode_t               mode;
    uid_t                uid;
    gid_t                gid;
    uint64_t             size;
    long                 mtime_sec;
    long                 mtime_nsec;
    unsigned int         dev_major;
    unsigned int         dev_minor;
    int                  has_md5;
    unsigned char        md5[16];
    int                  has_sha256;
    unsigned char        sha256[32];
} omni_entry_t;

/*
 * Narrow reentrant I/O stream vtable (Structural Boundary #2).
 * Decouples rawmatter, fluxmatter, darkmatter, submatter, and oddmatter.
 */
typedef struct omni_stream omni_stream_t;

typedef ssize_t (*omni_stream_read_fn)(void *ctx, void *buf, size_t len);
typedef ssize_t (*omni_stream_write_fn)(void *ctx, const void *buf, size_t len);
typedef int     (*omni_stream_close_fn)(void *ctx);

struct omni_stream {
    omni_stream_read_fn  read_fn;
    omni_stream_write_fn write_fn;
    omni_stream_close_fn close_fn;
    void                   *ctx;
    uint64_t                bytes_read;
    uint64_t                bytes_written;
    uint64_t                max_bytes; /* 0 = unlimited */
    int                     last_errno;
};

/*
 * Optional journal / progress callback used by voidmatter / neomatter
 * so core modules never depend on global logging or omni_config.
 */
typedef void (*omni_matter_journal_fn)(void *ctx, const char *action, const char *path);

const char *omni_matter_strerror(omni_matter_status_t status);
omni_matter_status_t omni_matter_errno_to_status(int err_num);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_MATTER_H */
