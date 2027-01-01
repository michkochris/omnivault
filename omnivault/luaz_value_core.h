/******************************************************************************
- Filename:    luaz_value_core.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Tagged Value Constructors, Binary-Safe Strings, Deterministic
               State-Owned Heap Tracking & Equality/Conversion for `luaz`.
               Pure ANSI C89, zero <ctype.h>, zero external libs.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef LUAZ_VALUE_CORE_H
#define LUAZ_VALUE_CORE_H

#include "luaz_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

luaz_val_t luaz_val_nil(void);
luaz_val_t luaz_val_bool(int b);
luaz_val_t luaz_val_int(utility_i64_t i);
luaz_val_t luaz_val_float(double f);
luaz_val_t luaz_val_str(luaz_str_t *s);
luaz_val_t luaz_val_tbl(luaz_table_t *t);
luaz_val_t luaz_val_closure(luaz_closure_t *cl);
luaz_val_t luaz_val_cfunc(luaz_cfunc_t fn);
luaz_val_t luaz_val_opaque(utility_u64_t tag, void *ptr);

void        luaz_obj_link(luaz_state_t *L, luaz_obj_hdr_t *hdr, luaz_obj_kind_t kind);
void        luaz_obj_free_all(luaz_state_t *L);

luaz_str_t *luaz_str_new(luaz_state_t *L, const char *data, size_t len);
luaz_str_t *luaz_str_from_cstr(luaz_state_t *L, const char *cstr);
luaz_str_t *luaz_str_concat(luaz_state_t *L, const luaz_str_t *a, const luaz_str_t *b);
utility_u32_t luaz_hash_bytes(const char *data, size_t len);

int         luaz_val_truthy(const luaz_val_t *v);
int         luaz_val_rawequal(const luaz_val_t *a, const luaz_val_t *b);
int         luaz_val_to_number(const luaz_val_t *v, double *out_f, utility_i64_t *out_i, int *is_int);
luaz_str_t *luaz_val_to_string(luaz_state_t *L, const luaz_val_t *v);
const char *luaz_type_name(luaz_type_t t);

#ifdef __cplusplus
}
#endif

#endif /* LUAZ_VALUE_CORE_H */
