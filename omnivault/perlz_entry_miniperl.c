/******************************************************************************
- Filename:    perlz_entry_miniperl.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Stage-1 miniperl Entrypoint — pure-Perl runtime with ZERO XS
               extensions and ZERO libdl dependency.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "perlz_internal.h"

static utility_i32_t pz_miniperl_xs_init(perlz_prog_t *prog) {
    (void)prog;
    return PERLZ_OK;
}

int main(int argc, char **argv) {
    return perlz_main_with_xs_init(argc, argv, pz_miniperl_xs_init);
}
