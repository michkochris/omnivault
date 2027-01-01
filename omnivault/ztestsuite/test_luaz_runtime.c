/******************************************************************************
- Filename:    ztestsuite/test_luaz_runtime.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-31
- Description: Phase 3 Verification Suite for Clean-Room `luaz` Micro-Lua VM,
               Virtual-Stack C89 API, Metatables, Closures, Cyclic Table
               Teardown (ASan detect_leaks=1), and Built-In `ffi.cdef` Bridge.
               Covers: [LUAZ-01..08], [LCDEF-01..04], [NEG-G05..06].
               Pure ANSI C89, zero libdl, zero external libs.
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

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

static int run_lua_capture(
    const char *src,
    const luaz_module_desc_t *mod,
    char *out_buf,
    size_t out_cap,
    luaz_status_t *out_st
) {
    luaz_prog_t *prog = NULL;
    luaz_state_t *L;
    char err_buf[256];
    size_t olen = 0U;
    luaz_status_t st;

    st = luaz_prog_compile(src, strlen(src), "<test>", &prog, err_buf, sizeof(err_buf));
    if (st != LUAZ_OK) {
        if (out_st) *out_st = st;
        if (out_buf && out_cap > 0U) {
            size_t n = strlen(err_buf);
            if (n >= out_cap) n = out_cap - 1U;
            memcpy(out_buf, err_buf, n);
            out_buf[n] = '\0';
        }
        return 0;
    }
    if (mod) {
        st = luaz_prog_register_module(prog, mod);
        if (st != LUAZ_OK) {
            luaz_prog_destroy(prog);
            if (out_st) *out_st = st;
            return 0;
        }
    }
    L = luaz_state_new(prog);
    if (!L) {
        luaz_prog_destroy(prog);
        if (out_st) *out_st = LUAZ_ERR_OOM;
        return 0;
    }
    luaz_state_set_output_buf(L, out_buf, out_cap, &olen);
    st = luaz_state_run(L);
    if (out_st) *out_st = st;
    if (st != LUAZ_OK && out_buf && out_cap > 0U) {
        const char *em = luaz_state_get_error(L);
        size_t n = strlen(em);
        if (n >= out_cap) n = out_cap - 1U;
        memcpy(out_buf, em, n);
        out_buf[n] = '\0';
    }
    luaz_state_destroy(L);
    luaz_prog_destroy(prog);
    return (st == LUAZ_OK) ? 1 : 0;
}

/* Host C89 module fixture for [LUAZ-05..07] & [NEG-G05..06] */
#define TEST_TAG_A ((utility_u64_t)0xAA11223344556677UL)
#define TEST_TAG_B ((utility_u64_t)0xBB99887766554433UL)

static int g_boot_called = 0;
static int g_fini_called = 0;

static luaz_status_t mod_add_fn(luaz_state_t *L) {
    utility_i64_t a = 0, b = 0;
    if (luaz_to_i64(L, 1, &a) != LUAZ_OK || luaz_to_i64(L, 2, &b) != LUAZ_OK) {
        luaz_state_set_error(L, "add expects two ints");
        return LUAZ_ERR_TYPE;
    }
    return luaz_push_i64(L, a + b);
}

static luaz_status_t mod_cstr_fn(luaz_state_t *L) {
    const char *s = NULL;
    luaz_status_t st = luaz_to_cstr(L, 1, &s);
    if (st != LUAZ_OK) {
        luaz_state_set_error(L, st == LUAZ_ERR_NUL_BYTE ? "embedded NUL rejected" : "cstr type error");
        return st;
    }
    return luaz_push_i64(L, (utility_i64_t)strlen(s));
}

static luaz_status_t mod_make_a(luaz_state_t *L) {
    return luaz_push_opaque(L, TEST_TAG_A, (void *)0x1234UL);
}

static luaz_status_t mod_use_b(luaz_state_t *L) {
    void *p = NULL;
    luaz_status_t st = luaz_to_opaque(L, 1, TEST_TAG_B, &p);
    if (st != LUAZ_OK) {
        luaz_state_set_error(L, "opaque tag mismatch rejected");
        return st;
    }
    return luaz_push_i64(L, 1);
}

static luaz_status_t mod_boot(luaz_state_t *L) {
    (void)L;
    g_boot_called++;
    return LUAZ_OK;
}

static luaz_status_t mod_fini(luaz_state_t *L) {
    (void)L;
    g_fini_called++;
    return LUAZ_OK;
}

static const luaz_fn_entry_t g_test_mod_fns[4] = {
    { "add",    mod_add_fn,  2U, 2U },
    { "cstr",   mod_cstr_fn, 1U, 1U },
    { "make_a", mod_make_a,  0U, 0U },
    { "use_b",  mod_use_b,   1U, 1U }
};

static const luaz_module_desc_t g_test_mod_desc = {
    LUAZ_ABI_MAGIC,
    LUAZ_ABI_VERSION_1,
    (utility_u32_t)sizeof(luaz_module_desc_t),
    0U,
    "HostMod",
    g_test_mod_fns,
    4U,
    0U,
    mod_boot,
    mod_fini
};

struct ref_lz_pkt {
    unsigned short id;
    unsigned int   ver : 4;
    unsigned int   flg : 4;
    double         val;
    unsigned char  tag[4];
};

int main(void) {
    char out[512];
    luaz_status_t st = LUAZ_OK;

    printf("=== Phase 3 Verification Suite: Clean-Room luaz Micro-Lua VM & ffi.cdef ===\n");

    /* [LUAZ-01] Expressions, control flow, numeric & generic for, closures/upvalues */
    {
        static const char s1[] =
            "local function make_acc(start)\n"
            "  local n = start\n"
            "  return function(d)\n"
            "    n = n + d\n"
            "    return n\n"
            "  end\n"
            "end\n"
            "local acc = make_acc(10)\n"
            "local sum = 0\n"
            "for i = 1, 5 do sum = sum + acc(i) end\n"
            "local arr = { 3, 1, 4, 2 }\n"
            "table.sort(arr)\n"
            "print(sum, table.concat(arr, ','))\n";
        check_cond(run_lua_capture(s1, NULL, out, sizeof(out), &st) &&
                   strcmp(out, "85\t1,2,3,4\n") == 0,
                   "[LUAZ-01]", "closures/upvalues + numeric for + table.sort/concat exact");
    }

    /* [LUAZ-02] Tables, pairs/ipairs, metatables (__index, __add, __tostring) & cyclic tables (Lock 4) */
    {
        static const char s2[] =
            "local mt = {\n"
            "  __add = function(a, b) return setmetatable({ x = a.x + b.x }, getmetatable(a)) end,\n"
            "  __tostring = function(a) return 'V(' .. a.x .. ')' end\n"
            "}\n"
            "local v1 = setmetatable({ x = 15 }, mt)\n"
            "local v2 = setmetatable({ x = 27 }, mt)\n"
            "local v3 = v1 + v2\n"
            "local cyc = {}\n"
            "cyc.self = cyc\n"
            "cyc.child = { back = cyc }\n"
            "local ip = 0\n"
            "for i, v in ipairs({10, 20, 30}) do ip = ip + i * v end\n"
            "print(tostring(v3), ip, type(cyc.self))\n";
        check_cond(run_lua_capture(s2, NULL, out, sizeof(out), &st) &&
                   strcmp(out, "V(42)\t140\ttable\n") == 0,
                   "[LUAZ-02]", "metatables (__add/__tostring) + ipairs + cyclic table leak-free");
    }

    /* [LUAZ-03] pcall / xpcall / error without setjmp/longjmp */
    {
        static const char s3[] =
            "local ok, err = pcall(function() error('boom42') end)\n"
            "local ok2, v2 = pcall(function(a, b) return a * b end, 6, 7)\n"
            "local ok3, e3 = xpcall(function() error('bad') end, function(m) return 'TRAP:' .. m end)\n"
            "print(ok, err, ok2, v2, ok3, e3)\n";
        check_cond(run_lua_capture(s3, NULL, out, sizeof(out), &st) &&
                   strcmp(out, "false\tboom42\ttrue\t42\tfalse\tTRAP:bad\n") == 0,
                   "[LUAZ-03]", "pcall/xpcall/error unwind cleanly with zero setjmp/longjmp");
    }

    /* [LUAZ-04] string, math, bit32, varargs (...) */
    {
        static const char s4[] =
            "local function vsum(...)\n"
            "  local n = select('#', ...)\n"
            "  local t = { ... }\n"
            "  local s = 0\n"
            "  for i = 1, n do s = s + t[i] end\n"
            "  return s\n"
            "end\n"
            "print(vsum(10, 20, 30), string.format('%s:%x', string.upper('ok'), bit32.bor(0xA0, 0x05)), math.floor(math.sqrt(81)))\n";
        check_cond(run_lua_capture(s4, NULL, out, sizeof(out), &st) &&
                   strcmp(out, "60\tOK:a5\t9\n") == 0,
                   "[LUAZ-04]", "varargs + select + string.format + bit32 + math exact");
    }

    /* [LUAZ-05..07] Host C89 module descriptor, boot/fini hooks, & [NEG-G05..06] NUL/opaque rejection */
    {
        static const char s5[] =
            "local r = HostMod.add(19, 23)\n"
            "local l = HostMod.cstr('hello')\n"
            "local ok_nul, e_nul = pcall(HostMod.cstr, 'ab\\0cd')\n"
            "local h = HostMod.make_a()\n"
            "local ok_tag, e_tag = pcall(HostMod.use_b, h)\n"
            "print(r, l, ok_nul, e_nul, ok_tag, e_tag)\n";
        g_boot_called = 0;
        g_fini_called = 0;
        check_cond(run_lua_capture(s5, &g_test_mod_desc, out, sizeof(out), &st) &&
                   strcmp(out, "42\t5\tfalse\tembedded NUL rejected\tfalse\topaque tag mismatch rejected\n") == 0,
                   "[LUAZ-05]", "C89 host module + [NEG-G05] embedded NUL + [NEG-G06] opaque tag mismatch rejected");
        check_cond(g_boot_called == 1 && g_fini_called == 1,
                   "[LUAZ-06]", "module boot_fn and fini_fn both executed once deterministically");
    }

    /* [LUAZ-08] Bad ABI descriptor rejected */
    {
        luaz_module_desc_t bad = g_test_mod_desc;
        bad.abi_magic = 0xDEADBEEFUL;
        check_cond(luaz_validate_module_desc(&bad) == LUAZ_ERR_ABI,
                   "[LUAZ-08]", "bad LZGL magic descriptor rejected with LUAZ_ERR_ABI");
    }

    /* [LCDEF-01..04] Built-in ffi.cdef struct/bitfield/enum/embedded-NUL/OOB */
    {
        static const char s6_p1[] =
            "ffi.cdef[[\n"
            "  enum LzCode { LZ_OK = 0, LZ_MAGIC = 1337 };\n"
            "  struct ref_lz_pkt {\n"
            "    unsigned short id;\n"
            "    unsigned int ver : 4;\n"
            "    unsigned int flg : 4;\n"
            "    double val;\n"
            "    unsigned char tag[4];\n"
            "  };\n"
            "]]\n";
        static const char s6_p2[] =
            "local sz = ffi.sizeof('ref_lz_pkt')\n"
            "local off = ffi.offsetof('ref_lz_pkt', 'val')\n"
            "local ev = ffi.enum('LZ_MAGIC')\n"
            "local b = ffi.new('ref_lz_pkt')\n"
            "b = ffi.set(b, 'ref_lz_pkt', 'id', 500)\n"
            "b = ffi.set(b, 'ref_lz_pkt', 'ver', 11)\n"
            "b = ffi.set(b, 'ref_lz_pkt', 'flg', 6)\n"
            "b = ffi.set(b, 'ref_lz_pkt', 'val', 2.75)\n";
        static const char s6_p3[] =
            "b = ffi.set_bytes(b, 'ref_lz_pkt', 'tag', 'A\\0B\\0')\n"
            "local ok_oob, _ = pcall(ffi.get, 'xx', 'ref_lz_pkt', 'val')\n"
            "local tb = ffi.bytes(b, 'ref_lz_pkt', 'tag')\n"
            "print(sz, off, ev, ffi.get(b, 'ref_lz_pkt', 'id'), ffi.get(b, 'ref_lz_pkt', 'ver'), "
            "ffi.get(b, 'ref_lz_pkt', 'flg'), ffi.get(b, 'ref_lz_pkt', 'val'), #tb, ok_oob)\n";
        char s6[1280];
        char exp[128];
        strcpy(s6, s6_p1);
        strcat(s6, s6_p2);
        strcat(s6, s6_p3);
        sprintf(exp, "%lu\t%lu\t1337\t500\t11\t6\t2.75\t4\tfalse\n",
                (unsigned long)sizeof(struct ref_lz_pkt),
                (unsigned long)offsetof(struct ref_lz_pkt, val));
        check_cond(run_lua_capture(s6, NULL, out, sizeof(out), &st) &&
                   strcmp(out, exp) == 0,
                   "[LCDEF-01..04]", "luaz ffi.cdef LP64 sizeof/offsetof/enum/bitfields/embedded-NUL/OOB exact");
    }

    printf("=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
