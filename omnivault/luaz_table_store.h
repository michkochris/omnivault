/******************************************************************************
- Filename:    luaz_table_store.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: State-Owned Array + Open-Addressed Hash Table & Metatable Store
               for Clean-Room `luaz` Micro-Lua VM.
               Pure ANSI C89, zero <ctype.h>, zero external libs.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef LUAZ_TABLE_STORE_H
#define LUAZ_TABLE_STORE_H

#include "luaz_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

luaz_table_t *luaz_tbl_new(luaz_state_t *L);

luaz_val_t    luaz_tbl_rawget(const luaz_table_t *t, const luaz_val_t *key);
luaz_status_t luaz_tbl_rawset(luaz_table_t *t, const luaz_val_t *key, const luaz_val_t *val);

luaz_val_t    luaz_tbl_rawget_cstr(const luaz_table_t *t, const char *key);
luaz_status_t luaz_tbl_rawset_cstr(luaz_state_t *L, luaz_table_t *t, const char *key, const luaz_val_t *val);

luaz_val_t    luaz_tbl_rawget_i(const luaz_table_t *t, utility_i64_t idx);
luaz_status_t luaz_tbl_rawset_i(luaz_table_t *t, utility_i64_t idx, const luaz_val_t *val);

size_t        luaz_tbl_len(const luaz_table_t *t);

/* Returns 1 if a next (key, val) pair was found, 0 at end of table */
int           luaz_tbl_next(const luaz_table_t *t, const luaz_val_t *prev_key,
                            luaz_val_t *out_key, luaz_val_t *out_val);

/* Lookup metamethod on table's metatable (returns LUAZ_TNIL if absent) */
luaz_val_t    luaz_tbl_get_mm(const luaz_table_t *t, const char *mm_name);

#ifdef __cplusplus
}
#endif

#endif /* LUAZ_TABLE_STORE_H */
