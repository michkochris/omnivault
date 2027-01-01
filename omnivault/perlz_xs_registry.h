/******************************************************************************
- Filename:    perlz_xs_registry.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Unified Tier 3 XS Registry, Bounds-Checked Call-Frame Runtime,
               and Zero-libdl Dynamic Teardown Hooks for perlz.
               Shared identically by Stage-1 (empty), Stage-1.5 (static XS),
               and Stage-2 (DynaLoader .so). Pure ANSI C89, zero libdl.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef PERLZ_XS_REGISTRY_H
#define PERLZ_XS_REGISTRY_H

#include "perlz_xs_interface.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PERLZ_XS_MAX_MODULES 32U
#define PERLZ_XS_MAX_FNS     256U

typedef void (*perlz_dl_close_fn)(void *handle);

typedef struct {
    void              *handle;
    perlz_dl_close_fn  close_fn;
    perlz_xs_hook_fn   fini_fn;
} perlz_xs_dl_rec_t;

struct perlz_xs_reg_s {
    const perlz_xs_module_desc_t *modules[PERLZ_XS_MAX_MODULES];
    utility_u32_t                 module_count;
    perlz_xs_fn_t                 fns[PERLZ_XS_MAX_FNS];
    utility_u32_t                 fn_count;
    perlz_xs_dl_rec_t             dl_recs[PERLZ_XS_MAX_MODULES];
    utility_u32_t                 dl_count;
};

void perlz_xs_reg_init(perlz_xs_reg_t *reg);
void perlz_xs_reg_destroy(perlz_xs_reg_t *reg);

/* Read-only lock-free lookup during multi-threaded execution */
const perlz_xs_fn_t *perlz_xs_reg_lookup(
    const perlz_xs_reg_t *reg,
    const char *name,
    size_t len
);

/* Record a Stage-2 dynamic handle for deterministic fini_fn + dlclose teardown */
perlz_status_t perlz_xs_reg_track_dl(
    perlz_xs_reg_t *reg,
    void *handle,
    perlz_dl_close_fn close_fn,
    perlz_xs_hook_fn fini_fn
);

/* Program-level helpers for Stage-1.5 static and Stage-2 DynaLoader */
PERLZ_API perlz_xs_reg_t *perlz_prog_xs_reg(perlz_prog_t *prog);
PERLZ_API perlz_status_t  perlz_prog_register_xs_module(
    perlz_prog_t *prog,
    const perlz_xs_module_desc_t *desc
);
PERLZ_API perlz_status_t  perlz_prog_track_dl_handle(
    perlz_prog_t *prog,
    void *handle,
    perlz_dl_close_fn close_fn,
    perlz_xs_hook_fn fini_fn
);

/* Thread-level access to active program's dynamic XS registry (Stage-2 DynaLoader) */
PERLZ_API perlz_xs_reg_t *perlz_thr_dyn_xs_reg(perlz_thr_t *thr);

/* Diagnostic string name for Tier 3 perlz_status_t codes */
const char *perlz_xs_status_name(perlz_status_t st);

#ifdef __cplusplus
}
#endif

#endif /* PERLZ_XS_REGISTRY_H */
