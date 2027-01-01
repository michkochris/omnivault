/******************************************************************************
- Filename:    perlz_entry_staticxs.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Stage-1.5 perlz-static-xs Entrypoint — statically linked Tier 3
               XS modules (FastMath + SliceCodec) with ZERO libdl dependency.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_internal.h"

extern const perlz_xs_module_desc_t perlz_xs_mod_FastMath_desc_v1;
extern const perlz_xs_module_desc_t perlz_xs_mod_SliceCodec_desc_v1;

static utility_i32_t pz_staticxs_init(perlz_prog_t *prog) {
    utility_i32_t rc;
    rc = perlz_prog_register_xs_module(prog, &perlz_xs_mod_FastMath_desc_v1);
    if (rc != PERLZ_OK) return rc;
    return perlz_prog_register_xs_module(prog, &perlz_xs_mod_SliceCodec_desc_v1);
}

int main(int argc, char **argv) {
    return perlz_main_with_xs_init(argc, argv, pz_staticxs_init);
}
