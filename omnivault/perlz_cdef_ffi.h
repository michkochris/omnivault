/******************************************************************************
- Filename:    perlz_cdef_ffi.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Tier 3 XS Module `FFI::C89` bridging Layer 0 `utility_cdef_ffi`
               into `perlz` (runtime C89 struct/union/bitfield/enum layout,
               sizeof, offsetof, and strictly bounds-checked pack/unpack).
               Pure ANSI C89, zero libdl, zero libffi, zero <ctype.h>.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef PERLZ_CDEF_FFI_H
#define PERLZ_CDEF_FFI_H

#include "perlz_xs_interface.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PERLZ_CDEF_REG_TAG ((utility_u64_t)0x4646494344454631UL)

PERLZ_API extern const perlz_xs_module_desc_t perlz_xs_mod_FFIC89_desc_v1;

#ifdef __cplusplus
}
#endif

#endif /* PERLZ_CDEF_FFI_H */
