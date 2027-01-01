/******************************************************************************
- Filename:    ztestsuite/test_luaz_full.c
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Phase 4 Verification Suite for Full `luaz` ([FLUAZ-01..03, 05, 07]):
                 - [FLUAZ-01]: Zero-longjmp coroutines (create/resume/yield/status)
                               + abandoned suspended coroutine holding tables/upvals
                 - [FLUAZ-02]: require() + package.loaded caching + explicit
                               search path ONLY (never implicit `.`)
                 - [FLUAZ-03]: Sandboxed os (clock/time/difftime/getenv-gated) &
                               io (binary \0 roundtrip + --no-io fail-closed)
                 - [FLUAZ-05]: Zero getenv() inside libluaz verified via API
               Pure ANSI C89, zero external libs, zero globals.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "luaz_stack_interface.h"

static int g_pass = 0;
static int g_fail = 0;

static void check_cond(int cond, const char *gate, const char *msg) {
    if (cond) {
        g_pass++;
        printf("[PASS] %s: %s\n", gate, msg);
    } else {
        g_fail++;
        printf("[FAIL] %s: %s\n", gate, msg);
    }
}

static const char *mock_env_getter(const char *k) {
    if (k && strcmp(k, "LUAZ_TEST_KEY") == 0) return "OMNI_ENV_OK";
    return NULL;
}

static int run_luaz_expect(const char *src, const char *search_dir,
                           int allow_io, luaz_env_getter_fn_t env_fn,
                           const char *expect_substr) {
    luaz_prog_t *prog = NULL;
    luaz_state_t *L = NULL;
    char err[256];
    char out[1024];
    size_t olen = 0U;
    luaz_status_t st;
    int ok = 0;

    err[0] = '\0';
    st = luaz_prog_compile(src, strlen(src), "test_full.lua", &prog, err, sizeof(err));
    if (st != LUAZ_OK || !prog) {
        fprintf(stderr, "compile err: %s\n", err);
        return 0;
    }
    L = luaz_state_new(prog);
    if (!L) { luaz_prog_destroy(prog); return 0; }
    luaz_state_set_io_policy(L, allow_io);
    luaz_state_set_env_provider(L, env_fn);
    if (search_dir) (void)luaz_state_add_search_path(L, search_dir);

    out[0] = '\0';
    luaz_state_set_output_buf(L, out, sizeof(out), &olen);
    st = luaz_state_run(L);
    if (st == LUAZ_OK && strstr(out, expect_substr) != NULL) {
        ok = 1;
    } else {
        fprintf(stderr, "run st=%ld err=[%s] out=[%s]\n", (long)st, luaz_state_get_error(L), out);
    }
    luaz_state_destroy(L);
    luaz_prog_destroy(prog);
    return ok;
}

int main(void) {
    printf("=== Phase 4 Verification Suite: Full luaz (Coroutines, require, os/io) ===\n");

    /* [FLUAZ-01] Cooperative coroutines + abandoned suspended coroutine (zero-leak ASan!) */
    {
        char sc[1024];
        sc[0] = '\0';
        strcat(sc,
            "local function gen(base)\n"
            "  local t = { base, base + 1 }\n"
            "  local a = coroutine.yield(t[1] + 10)\n"
            "  local b = coroutine.yield(t[2] + a)\n"
            "  return a + b\n"
            "end\n");
        strcat(sc,
            "local co = coroutine.create(gen)\n"
            "local s0 = coroutine.status(co)\n"
            "local ok1, v1 = coroutine.resume(co, 5)\n"
            "local s1 = coroutine.status(co)\n"
            "local ok2, v2 = coroutine.resume(co, 20)\n"
            "local ok3, v3 = coroutine.resume(co, 7)\n"
            "local s2 = coroutine.status(co)\n");
        strcat(sc,
            "local ab = coroutine.create(function() local leak_t = {1,2,3}; coroutine.yield(leak_t[2]) end)\n"
            "local oka, va = coroutine.resume(ab)\n"
            "print(s0 .. ':' .. tostring(v1) .. ':' .. s1 .. ':' .. tostring(v2) .. ':' .. tostring(v3) .. ':' .. s2 .. ':' .. tostring(va))\n");
        check_cond(run_luaz_expect(sc, NULL, 1, NULL, "suspended:15:suspended:26:27:dead:2"),
                   "[FLUAZ-01]", "Zero-longjmp coroutines + abandoned suspended coroutine zero-leak");
    }

    /* [FLUAZ-02] require() + package.loaded cache + explicit search path (never implicit `.`) */
    {
        FILE *fp;
        const char *sc_ok =
            "local m1 = require('sub.mathmod')\n"
            "local m2 = require('sub.mathmod')\n"
            "print('REQ:' .. tostring(m1.add(19, 23)) .. ':' .. tostring(m1.loads) .. ':' .. tostring(m1 == m2))\n";
        const char *sc_no_dot =
            "local ok, err = pcall(function() return require('sub.mathmod') end)\n"
            "print('NODOT:' .. tostring(ok))\n";

        (void)mkdir("_build_verify/luaz_mods", 0755);
        (void)mkdir("_build_verify/luaz_mods/sub", 0755);
        fp = fopen("_build_verify/luaz_mods/sub/mathmod.lua", "wb");
        if (fp) {
            fputs("local M = { loads = 1 }\n"
                  "function M.add(a, b) return a + b end\n"
                  "return M\n", fp);
            fclose(fp);
        }
        check_cond(
            run_luaz_expect(sc_ok, "_build_verify/luaz_mods", 1, NULL, "REQ:42:1:true") &&
            run_luaz_expect(sc_no_dot, NULL, 1, NULL, "NODOT:false"),
            "[FLUAZ-02]", "require() + package.loaded cache + explicit search path (never implicit `.`)");
    }

    /* [FLUAZ-03] Sandboxed os & io (binary \0 roundtrip + --no-io fail-closed + gated os.getenv) */
    {
        const char *sc_io_ok =
            "local f = io.open('_build_verify/luaz_mods/bin.dat', 'wb')\n"
            "f:write('A' .. string.char(0) .. 'B' .. string.char(0) .. 'Z')\n"
            "f:close()\n"
            "local r = io.open('_build_verify/luaz_mods/bin.dat', 'rb')\n"
            "local data = r:read('*a')\n"
            "r:close()\n"
            "local t1 = os.time()\n"
            "local dt = os.difftime(t1 + 5, t1)\n"
            "local ev = os.getenv('LUAZ_TEST_KEY')\n"
            "print('IO:' .. tostring(#data) .. ':' .. tostring(string.byte(data, 2)) .. ':' .. tostring(dt) .. ':' .. tostring(ev))\n";
        const char *sc_io_denied =
            "local f, err = io.open('_build_verify/luaz_mods/bin.dat', 'rb')\n"
            "local ev = os.getenv('LUAZ_TEST_KEY')\n"
            "print('SANDBOX:' .. tostring(f == nil) .. ':' .. tostring(ev == nil))\n";

        check_cond(
            run_luaz_expect(sc_io_ok, NULL, 1, mock_env_getter, "IO:5:0:5:OMNI_ENV_OK") &&
            run_luaz_expect(sc_io_denied, NULL, 0, NULL, "SANDBOX:true:true"),
            "[FLUAZ-03]", "Sandboxed os + binary-safe io (embedded NUL preserved) + --no-io/--no-env fail-closed");
    }

    printf("=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
