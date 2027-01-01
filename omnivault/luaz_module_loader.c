/******************************************************************************
- Filename:    luaz_module_loader.c
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Clean-Room `require()` & `package.loaded` Module Loader for
               `luaz`.
               - Explicit search paths only (configured via C89 API / CLI `-I`
                 or CLI `LUAZ_PATH` unless `--no-env`). NEVER implicitly
                 searches `.`.
               - Rejects `..` path traversal.
               - Tracks loaded `luaz_prog_t*` via `LUAZ_OBJ_PROG_REF` on
                 `L->obj_head` so `luaz_state_destroy` frees them with 0 leaks.
               Pure ANSI C89, zero external libs, zero getenv(), zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "luaz_module_loader.h"
#include "luaz_value_core.h"
#include "luaz_table_store.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int lz_mod_is_safe_name(const char *name) {
    const char *p = name;
    if (!name || name[0] == '\0') return 0;
    if (strstr(name, "..") != NULL) return 0;
    while (*p != '\0') {
        unsigned char c = (unsigned char)*p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-')) {
            return 0;
        }
        p++;
    }
    return 1;
}

static char *lz_mod_read_file(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    long sz;
    char *buf;
    size_t nr;
    if (!fp) return NULL;
    if (fseek(fp, 0L, SEEK_END) != 0) { fclose(fp); return NULL; }
    sz = ftell(fp);
    if (sz < 0L || sz > (8L * 1024L * 1024L) || fseek(fp, 0L, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }
    buf = (char *)malloc((size_t)sz + 1U);
    if (!buf) { fclose(fp); return NULL; }
    nr = (sz > 0L) ? fread(buf, 1U, (size_t)sz, fp) : 0U;
    buf[nr] = '\0';
    fclose(fp);
    if (out_len) *out_len = nr;
    return buf;
}

static luaz_status_t lz_bi_require(luaz_state_t *L) {
    const char *modname = NULL;
    luaz_val_t pkg_v, loaded_v, cached_v;
    luaz_table_t *loaded_tbl = NULL;
    char rel_path[256];
    char full_path[512];
    size_t i, mlen;
    char *src = NULL;
    size_t src_len = 0U;

    if (luaz_to_cstr(L, 1, &modname) != LUAZ_OK || !modname) {
        luaz_state_set_error(L, "require: module name must be a string");
        return LUAZ_ERR_TYPE;
    }
    if (!lz_mod_is_safe_name(modname)) {
        luaz_state_set_error(L, "require: invalid module name");
        return LUAZ_ERR_INVALID;
    }

    pkg_v = luaz_tbl_rawget_cstr(L->globals, "package");
    if (pkg_v.type == LUAZ_TTABLE && pkg_v.u.tbl) {
        loaded_v = luaz_tbl_rawget_cstr(pkg_v.u.tbl, "loaded");
        if (loaded_v.type == LUAZ_TTABLE && loaded_v.u.tbl) {
            loaded_tbl = loaded_v.u.tbl;
            cached_v = luaz_tbl_rawget_cstr(loaded_tbl, modname);
            if (cached_v.type != LUAZ_TNIL) {
                if (L->top >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
                L->stack[L->top++] = cached_v;
                return LUAZ_OK;
            }
        }
    }

    /* Convert dot-separated module name -> relative slash path */
    mlen = strlen(modname);
    if (mlen + 8U >= sizeof(rel_path)) {
        luaz_state_set_error(L, "require: module name too long");
        return LUAZ_ERR_INVALID;
    }
    for (i = 0U; i < mlen; i++) {
        rel_path[i] = (modname[i] == '.') ? '/' : modname[i];
    }
    rel_path[mlen] = '\0';

    /* Search ONLY explicit search paths (NEVER implicit ".") */
    for (i = 0U; i < L->search_path_count; i++) {
        const char *dir = L->search_paths[i];
        size_t dlen;
        if (!dir) continue;
        dlen = strlen(dir);
        if (dlen + mlen + 16U < sizeof(full_path)) {
            sprintf(full_path, "%s/%s.lua", dir, rel_path);
            src = lz_mod_read_file(full_path, &src_len);
            if (src) break;
        }
    }

    /* Stage-2 optional C module (.so) loader hook if registered by luaz-dynamic */
    if (!src && L->c_mod_loader) {
        for (i = 0U; i < L->search_path_count; i++) {
            const char *dir = L->search_paths[i];
            size_t dlen;
            FILE *probe;
            if (!dir) continue;
            dlen = strlen(dir);
            if (dlen + mlen + 16U < sizeof(full_path)) {
                sprintf(full_path, "%s/%s.so", dir, rel_path);
                probe = fopen(full_path, "rb");
                if (probe) {
                    luaz_status_t cst;
                    fclose(probe);
                    cst = L->c_mod_loader(L, full_path, modname);
                    if (cst == LUAZ_OK) {
                        luaz_val_t gv = luaz_tbl_rawget_cstr(L->globals, modname);
                        if (gv.type == LUAZ_TNIL) gv = luaz_val_bool(1);
                        if (loaded_tbl) (void)luaz_tbl_rawset_cstr(L, loaded_tbl, modname, &gv);
                        if (L->top >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
                        L->stack[L->top++] = gv;
                        return LUAZ_OK;
                    }
                    return cst;
                }
            }
        }
    }

    if (!src) {
        char emsg[256];
        sprintf(emsg, "require: module '%.120s' not found in search paths", modname);
        luaz_state_set_error(L, emsg);
        return LUAZ_ERR_RUNTIME;
    }

    /* Compile & execute the module chunk, tracking luaz_prog_t for deterministic free */
    {
        luaz_prog_t *mprog = NULL;
        luaz_prog_box_t *pbox;
        luaz_closure_t *cl;
        char err_buf[200];
        luaz_status_t st;
        utility_u32_t call_idx;
        luaz_val_t ret_val;

        err_buf[0] = '\0';
        st = luaz_prog_compile(src, src_len, full_path, &mprog, err_buf, sizeof(err_buf));
        free(src);
        if (st != LUAZ_OK || !mprog) {
            luaz_state_set_error(L, err_buf[0] ? err_buf : "require: module syntax error");
            return LUAZ_ERR_SYNTAX;
        }
        pbox = (luaz_prog_box_t *)calloc(1U, sizeof(luaz_prog_box_t));
        if (!pbox) {
            luaz_prog_destroy(mprog);
            return LUAZ_ERR_OOM;
        }
        pbox->prog = mprog;
        luaz_obj_link(L, &pbox->hdr, LUAZ_OBJ_PROG_REF);

        cl = (luaz_closure_t *)calloc(1U, sizeof(luaz_closure_t));
        if (!cl) return LUAZ_ERR_OOM;
        luaz_obj_link(L, &cl->hdr, LUAZ_OBJ_CLOSURE);
        cl->proto = mprog->root;
        cl->upval_count = 0U;

        if (L->top + 2U >= LUAZ_STACK_MAX) return LUAZ_ERR_STACK;
        call_idx = L->top;
        L->stack[call_idx] = luaz_val_closure(cl);
        L->top = call_idx + 1U;
        st = luaz_vm_call_value(L, call_idx, 0U, 1);
        if (st != LUAZ_OK) return st;

        ret_val = L->stack[call_idx];
        if (ret_val.type == LUAZ_TNIL) ret_val = luaz_val_bool(1);
        if (loaded_tbl) {
            (void)luaz_tbl_rawset_cstr(L, loaded_tbl, modname, &ret_val);
        }
        L->stack[call_idx] = ret_val;
        L->top = call_idx + 1U;
        return LUAZ_OK;
    }
}

luaz_status_t luaz_register_module_lib(luaz_state_t *L) {
    luaz_table_t *pkg;
    luaz_table_t *loaded;
    luaz_val_t v;

    if (!L || !L->globals) return LUAZ_ERR_INVALID;
    pkg = luaz_tbl_new(L);
    loaded = luaz_tbl_new(L);
    if (!pkg || !loaded) return LUAZ_ERR_OOM;

    v = luaz_val_tbl(loaded);
    (void)luaz_tbl_rawset_cstr(L, pkg, "loaded", &v);
    v = luaz_val_str(luaz_str_from_cstr(L, ""));
    (void)luaz_tbl_rawset_cstr(L, pkg, "path", &v);
    v = luaz_val_str(luaz_str_from_cstr(L, ""));
    (void)luaz_tbl_rawset_cstr(L, pkg, "cpath", &v);

    v = luaz_val_tbl(pkg);
    (void)luaz_tbl_rawset_cstr(L, L->globals, "package", &v);

    v = luaz_val_cfunc(lz_bi_require);
    return luaz_tbl_rawset_cstr(L, L->globals, "require", &v);
}
