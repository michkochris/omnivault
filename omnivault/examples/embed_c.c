/*
 * examples/embed_c.c — Pure ANSI C89 ABI Litmus Test (< 40 lines of logic)
 * Compiles one immutable perlz_prog_t, registers a C host callback, captures
 * output via write_fn + userdata, and runs it concurrently on two OS pthreads.
 */
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include "perlz_api_abi.h"

typedef struct { char buf[128]; size_t len; } cap_t;

static void on_write(void *ud, const char *s, size_t n) {
    cap_t *c = (cap_t *)ud;
    if (c->len + n < sizeof(c->buf)) {
        memcpy(c->buf + c->len, s, n);
        c->len += n;
        c->buf[c->len] = '\0';
    }
}

static utility_i32_t host_add(perlz_call_t *call, void *ud) {
    utility_i64_t a = 0, b = 0;
    (void)ud;
    if (perlz_call_arg_i64(call, 0U, &a) != PERLZ_OK ||
        perlz_call_arg_i64(call, 1U, &b) != PERLZ_OK) return PERLZ_ERR_TYPE;
    return perlz_call_ret_i64(call, a + b);
}

typedef struct { const perlz_prog_t *prog; cap_t cap; utility_i32_t rc; } job_t;

static void *run_worker(void *arg) {
    job_t *j = (job_t *)arg;
    perlz_cfg_t cfg;
    perlz_cfg_init(&cfg);
    cfg.write_fn = on_write;
    cfg.userdata = &j->cap;
    j->rc = perlz_run(j->prog, &cfg, NULL);
    return NULL;
}

int main(void) {
    const char *src = "say 'sum=', host_add(20, 22);";
    perlz_prog_t *prog = NULL;
    job_t j1, j2;
    pthread_t t1, t2;

    if (perlz_compile(NULL, src, strlen(src), &prog, NULL) != PERLZ_OK) return 1;
    if (perlz_prog_register_fn(prog, "host_add", host_add, NULL) != PERLZ_OK) return 1;
    memset(&j1, 0, sizeof(j1)); j1.prog = prog;
    memset(&j2, 0, sizeof(j2)); j2.prog = prog;

    pthread_create(&t1, NULL, run_worker, &j1);
    pthread_create(&t2, NULL, run_worker, &j2);
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    perlz_prog_destroy(prog);

    if (j1.rc != PERLZ_OK || j2.rc != PERLZ_OK) return 1;
    if (strcmp(j1.cap.buf, "sum=42\n") != 0 || strcmp(j2.cap.buf, "sum=42\n") != 0) return 1;
    printf("EMBED_C_EXAMPLE: PASS (2 threads -> %s", j1.cap.buf);
    return 0;
}
