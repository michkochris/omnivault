/******************************************************************************
- Filename:    luaz_coroutine_engine.h
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Clean-Room Zero-setjmp/longjmp Cooperative Coroutine Engine for
               `luaz` (`coroutine.create`, `resume`, `yield`, `status`, `wrap`).
               Every `luaz_coro_t` is tracked on `L->obj_head` so abandoned
               suspended coroutines pass ASan detect_leaks=1 with 0 leaks.
               Pure ANSI C89, zero external libs, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef LUAZ_COROUTINE_ENGINE_H
#define LUAZ_COROUTINE_ENGINE_H

#include "luaz_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

luaz_status_t luaz_register_coroutine_lib(luaz_state_t *L);

#ifdef __cplusplus
}
#endif

#endif /* LUAZ_COROUTINE_ENGINE_H */
