/******************************************************************************
- Filename:    perlz_entry_fullperl.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Stage-2 Full `perlz` Entrypoint — registers POSIX DynaLoader
               (linked dynamically with -ldl -Wl,--export-dynamic ONLY in
               Stage-2 so loaded .so extensions resolve perlz_frame_* cleanly
               under RTLD_NOW | RTLD_LOCAL).
- LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_dynaloader_posix.h"

static utility_i32_t pz_fullperl_xs_init(perlz_prog_t *prog) {
    return perlz_prog_register_xs_module(prog, &perlz_xs_mod_DynaLoader_desc_v1);
}

int main(int argc, char **argv) {
    return perlz_main_with_xs_init(argc, argv, pz_fullperl_xs_init);
}
