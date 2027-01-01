/******************************************************************************
- Filename:    perlz_dynaloader_posix.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Stage-2 ONLY POSIX DynaLoader implementation.
               - Strictly uses dlopen(path, RTLD_NOW | RTLD_LOCAL) (NEVER
                 RTLD_GLOBAL or RTLD_LAZY).
               - Resolves ONLY `perlz_xs_module_desc_v1` via dlsym.
               - Enforces all 7 ABI validation invariants before registration;
                 immediately dlclose()s on any failure.
               - Tracks dlclose() + fini_fn in reverse load order on teardown.
               Pure ANSI C89, zero <ctype.h>, zero //, zero %zu/%lld.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

#include "perlz_dynaloader_posix.h"

static void pz_dl_close_handle(void *dl_handle) {
    if (dl_handle != NULL) {
        (void)dlclose(dl_handle);
    }
}

static int pz_dl_path_safe(const char *path) {
    if (path == NULL || path[0] == '\0') return 0;
    if (strlen(path) > 4096U) return 0;
    if (strstr(path, "..") != NULL) return 0;
    return 1;
}

static utility_i32_t pz_dl_open_and_validate(
    const char *so_path,
    void **out_handle,
    const perlz_xs_module_desc_t **out_desc
) {
    void *h;
    void *sym;
    const perlz_xs_module_desc_t *desc;
    perlz_status_t vrc;

    *out_handle = NULL;
    *out_desc = NULL;

    if (!pz_dl_path_safe(so_path)) {
        return PERLZ_ERR_INVALID;
    }

    (void)dlerror();
    h = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (h == NULL) {
        return PERLZ_ERR_DLOPEN;
    }

    (void)dlerror();
    sym = dlsym(h, "perlz_xs_module_desc_v1");
    if (sym == NULL) {
        (void)dlclose(h);
        return PERLZ_ERR_ABI;
    }

    /* ISO C89 compliant object-pointer cast (descriptor is a data symbol) */
    desc = (const perlz_xs_module_desc_t *)sym;
    vrc = perlz_xs_validate_desc(desc);
    if (vrc != PERLZ_OK) {
        (void)dlclose(h);
        return vrc;
    }

    *out_handle = h;
    *out_desc = desc;
    return PERLZ_OK;
}

utility_i32_t perlz_dynaloader_load_into_prog(perlz_prog_t *prog, const char *so_path) {
    void *h = NULL;
    const perlz_xs_module_desc_t *desc = NULL;
    utility_i32_t rc;

    if (prog == NULL || so_path == NULL) return PERLZ_ERR_INVALID;

    rc = pz_dl_open_and_validate(so_path, &h, &desc);
    if (rc != PERLZ_OK) return rc;

    rc = perlz_xs_register_module(&prog->xs_reg, desc);
    if (rc != PERLZ_OK) {
        (void)dlclose(h);
        return rc;
    }
    rc = perlz_xs_reg_track_dl(&prog->xs_reg, h, pz_dl_close_handle, desc->fini_fn);
    if (rc != PERLZ_OK) {
        if (desc->fini_fn != NULL) (void)desc->fini_fn(NULL);
        (void)dlclose(h);
        return rc;
    }
    return PERLZ_OK;
}

static perlz_status_t pz_dl_xsub_load_module(perlz_thr_t *thr, perlz_frame_t *frame) {
    const char *so_path = NULL;
    void *h = NULL;
    const perlz_xs_module_desc_t *desc = NULL;
    perlz_xs_reg_t *reg;
    perlz_status_t rc;

    if (thr == NULL || frame == NULL) return PERLZ_ERR_INVALID;
    if ((thr->cfg.flags & PERLZ_CFG_FLAG_ALLOW_IO) == 0U) {
        return PERLZ_ERR_PERM;
    }
    if (perlz_frame_argc(frame) != 1U) {
        return PERLZ_ERR_ARITY;
    }
    rc = perlz_frame_arg_cstr(thr, frame, 0U, &so_path);
    if (rc != PERLZ_OK) return rc;

    rc = pz_dl_open_and_validate(so_path, &h, &desc);
    if (rc != PERLZ_OK) return rc;

    reg = perlz_thr_dyn_xs_reg(thr);
    if (reg == NULL) {
        (void)dlclose(h);
        return PERLZ_ERR_OOM;
    }

    rc = perlz_xs_register_module(reg, desc);
    if (rc != PERLZ_OK) {
        (void)dlclose(h);
        return rc;
    }
    rc = perlz_xs_reg_track_dl(reg, h, pz_dl_close_handle, desc->fini_fn);
    if (rc != PERLZ_OK) {
        if (desc->fini_fn != NULL) (void)desc->fini_fn(thr);
        (void)dlclose(h);
        return rc;
    }

    return perlz_frame_ret_i64(thr, frame, 1L);
}

static const perlz_xs_fn_t pz_dl_fns[] = {
    { "DynaLoader::_dl_load_module", pz_dl_xsub_load_module, 1U, 1U }
};

const perlz_xs_module_desc_t perlz_xs_mod_DynaLoader_desc_v1 = {
    PERLZ_XS_ABI_MAGIC,
    PERLZ_XS_ABI_VERSION_1,
    (utility_u32_t)sizeof(perlz_xs_module_desc_t),
    "DynaLoader",
    pz_dl_fns,
    1U,
    NULL,
    NULL
};
