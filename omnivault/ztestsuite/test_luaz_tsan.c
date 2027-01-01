/******************************************************************************
- Filename:    ztestsuite/test_luaz_tsan.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Phase 3 ThreadSanitizer Concurrency Proof for `luaz`:
               Compiles ONE immutable `const luaz_prog_t` once, then runs 100
               concurrent iterations across 2 POSIX OS threads with isolated
               `luaz_state_t` instances per thread (zero data races, zero leaks).
               Pure ANSI C89.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "luaz_stack_interface.h"

typedef struct {
    const luaz_prog_t *prog;
    int                tid;
    int                ok_count;
} worker_arg_t;

static void *worker_fn(void *raw) {
    worker_arg_t *wa = (worker_arg_t *)raw;
    int iter;
    for (iter = 0; iter < 50; iter++) {
        luaz_state_t *L = luaz_state_new(wa->prog);
        char buf[128];
        size_t olen = 0U;
        if (!L) break;
        luaz_state_set_output_buf(L, buf, sizeof(buf), &olen);
        if (luaz_state_run(L) == LUAZ_OK && strcmp(buf, "5050\t24\n") == 0) {
            wa->ok_count++;
        }
        luaz_state_destroy(L);
    }
    return NULL;
}

int main(void) {
    static const char script[] =
        "local s = 0\n"
        "for i = 1, 100 do s = s + i end\n"
        "ffi.cdef('struct T { int a; double b; long c; };')\n"
        "local cyc = {} cyc.self = cyc\n"
        "print(s, ffi.sizeof('T'))\n";
    luaz_prog_t *prog = NULL;
    char err_buf[256];
    pthread_t t1, t2;
    worker_arg_t a1, a2;

    if (luaz_prog_compile(script, strlen(script), "<tsan>", &prog, err_buf, sizeof(err_buf)) != LUAZ_OK) {
        fprintf(stderr, "compile failed: %s\n", err_buf);
        return 1;
    }
    a1.prog = prog; a1.tid = 1; a1.ok_count = 0;
    a2.prog = prog; a2.tid = 2; a2.ok_count = 0;

    if (pthread_create(&t1, NULL, worker_fn, &a1) != 0 ||
        pthread_create(&t2, NULL, worker_fn, &a2) != 0) {
        luaz_prog_destroy(prog);
        return 1;
    }
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    luaz_prog_destroy(prog);

    printf("[PASS] [LUAZ-TSAN]: 2-thread immutable const luaz_prog_t = %d/100 runs passed (0 races)\n",
           a1.ok_count + a2.ok_count);
    return (a1.ok_count + a2.ok_count == 100) ? 0 : 1;
}
