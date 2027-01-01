/******************************************************************************
- Filename:    test_omni_ffi_guard.cc
- Author:      <michkochris@gmail.com>
- Date:        2026-12-25
- Description: C++20 SEC-07 Verification Harness:
               - Compile-time static_assert ABI locks (omnivault_guard.h)
               - noexcept FFI boundary exception translation
               - RAII OmniZeroizeGuard secret wipe verification
               - omni_security *_host isolation & broker policy enforcement
- LICENSE:     GPLv3
 ******************************************************************************/

#include "omnivault_guard.h"
#include "omnivault_security.h"
#include <cstdio>
#include <cstring>
#include <stdexcept>

static utility_error_t throwing_cb(void *) {
    throw std::runtime_error("simulated C++ failure across FFI seam");
}

static utility_error_t ok_cb(void *) {
    return UTILITY_SUCCESS;
}

int main() {
    bool ok = true;

    /* 1. ABI verification + noexcept FFI exception translation */
    if (omni_guard_verify_abi() != UTILITY_SUCCESS) ok = false;
    if (omni_guard_ffi_invoke(ok_cb, nullptr) != UTILITY_SUCCESS) ok = false;
    if (omni_guard_ffi_invoke(throwing_cb, nullptr) != UTILITY_ERROR) ok = false;

    /* 2. RAII OmniZeroizeGuard secret scrubbing */
    unsigned char secret[64];
    std::memset(secret, 0xCC, sizeof(secret));
    {
        omnivault::guard::OmniZeroizeGuard zguard(secret, sizeof(secret));
    }
    for (std::size_t i = 0; i < sizeof(secret); ++i) {
        if (secret[i] != 0U) {
            ok = false;
        }
    }

    /* 3. omni_security *_host isolation check */
    utility_tri_cfg_t cfg;
    utility_tri_cfg_init(&cfg);
    (void)utility_tri_cfg_set_kv(&cfg, "deb_host", "no", nullptr);
    if (omni_sec_check_host_isolation(&cfg, UTILITY_DISTRO_DEBIAN, "/") != UTILITY_ERR_LIVE_ROOT_BLOCKED) {
        ok = false;
    }
    if (omni_sec_check_host_isolation(&cfg, UTILITY_DISTRO_DEBIAN, "/tmp/alt_root") != UTILITY_SUCCESS) {
        ok = false;
    }

    /* 4. Broker policy fail-closed for non-root without matching rule */
    utility_sec_peercred_t nonroot{};
    nonroot.pid = 1234;
    nonroot.uid = 1000U;
    nonroot.gid = 1000U;
    if (omni_sec_eval_broker_policy(&nonroot, "/nonexistent/broker.conf", "install") != UTILITY_ERR_SEC_PEERCRED) {
        ok = false;
    }

    /* 5. Hardened tri-distro vercmp_ex & config confinement across FFI boundary */
    int vcmp = 0;
    if (omnivault::guard::vercmp_ex(DEB_PKG, "1.0", "1.0-0", vcmp) != UTILITY_SUCCESS || vcmp != 0) ok = false;
    if (omnivault::guard::vercmp_ex(DEB_PKG, "1.0-~", "1.0", vcmp) != UTILITY_SUCCESS || vcmp >= 0) ok = false;
    if (omnivault::guard::vercmp_ex(RPM_PKG, "2.0^git1~pre1", "2.0^git1", vcmp) != UTILITY_SUCCESS || vcmp >= 0) ok = false;
    if (omnivault::guard::vercmp_ex(ARCH_PKG, "1.0~rc1", "1.0", vcmp) != UTILITY_SUCCESS || vcmp <= 0) ok = false;
    if (omnivault::guard::vercmp_ex(DEB_PKG, nullptr, "1.0", vcmp) != UTILITY_ERROR_NULL_POINTER) ok = false;
    if (omnivault::guard::vercmp_ex(static_cast<utility_distro_id_t>(99), "1.0", "1.0", vcmp) != UTILITY_ERROR_INVALID_INPUT) ok = false;
    if (omnivault::guard::vercmp_ex(DEB_PKG, "99999999999999999999999:1.0", "1.0", vcmp) != UTILITY_ERR_SEC_OVERFLOW) ok = false;
    if (omnivault::guard::cfg_is_faulted(&cfg)) ok = false;
    if (utility_tri_cfg_check_confinement(&cfg, "/srv/lib/arch-utils_dir_evil") != UTILITY_ERR_SEC_TRAVERSAL) ok = false;
    if (utility_tri_cfg_check_confinement(&cfg, "/srv/lib/arch-utils_dir/download_dir") != UTILITY_SUCCESS) ok = false;

    /* 6. Layer 0 utility_resolver options & CLI rescue-root confinement FFI seam */
    utility_resolver_opts_t ropts;
    utility_resolver_opts_init(&ropts);
    if (ropts.mode != UTILITY_RESOLVE_MODE_MINIMAL || ropts.max_depth != UTILITY_RESOLVER_DEFAULT_DEPTH) ok = false;
    if (utility_tri_cfg_set_cli_root(&cfg, "/etc") != UTILITY_ERR_SEC_TRAVERSAL) ok = false;
    if (utility_tri_cfg_set_cli_root(&cfg, "relative/path") != UTILITY_ERROR_INVALID_INPUT) ok = false;
    if (utility_tri_cfg_set_cli_root(&cfg, "/tmp/arch_utils_ffi_rescue") != UTILITY_SUCCESS) ok = false;

    /* 7. Layer 0 lockdown CLI command registry & fixed-width context ABI check */
    utility_nullmatter_ctx_t nctx{};
    nctx.max_bytes = UTILITY_CMD_DEFAULT_MAX_BYTES;
    nctx.verbose = 0;
    nctx.reserved = 0;
    if (nctx.max_bytes != (64U * 1024U * 1024U)) ok = false;
    if (!utility_nullmatter_is_applet("diff") || !utility_nullmatter_is_applet("patch") ||
        !utility_nullmatter_is_applet("grep") || !utility_nullmatter_is_applet("egrep") ||
        !utility_nullmatter_is_applet("fgrep") || !utility_nullmatter_is_applet("expr")) {
        ok = false;
    }

    /* 8. Layer 0 utility_psychic ("doctor") noexcept FFI & fail-closed live-root seam */
    utility_psychic_opts_t popts{};
    utility_psychic_report_t prep{};
    utility_psychic_opts_init(&popts);
    popts.flags = UTILITY_PSYCHIC_FLAG_QUIET;
    if (popts.distro_id != UTILITY_PSYCHIC_DISTRO_AUTO || popts.reserved != 0U) ok = false;
    /* Live "/" repair without dual latch MUST fail closed with rc=2 */
    if (omnivault::guard::psychic_repair(popts, prep) != 2 || prep.fatal_errors == 0U) ok = false;
    /* Live "/" --merge-split MUST fail closed with rc=2 even with ALLOW_LIVE */
    popts.flags = UTILITY_PSYCHIC_FLAG_QUIET | UTILITY_PSYCHIC_FLAG_ALLOW_LIVE | UTILITY_PSYCHIC_FLAG_MERGE_SPLIT;
    if (omnivault::guard::psychic_repair(popts, prep) != 2 || prep.fatal_errors == 0U) ok = false;

    /* 9. Layer 0 Gen 2b Compiler Plumbing (intern/symtab/diag) FFI seam check */
    {
        utility_arena_t pa;
        utility_intern_t pi;
        utility_symtab_t pst;
        utility_diag_bag_t pbag;
        utility_sym_id_t pid = UTILITY_SYM_INVALID;
        utility_sym_entry_t pe{}, pout{};
        if (utility_arena_init_heap(&pa, 16384U, 262144U) != UTILITY_SUCCESS) ok = false;
        if (utility_intern_init(&pi, 0U, 0U) != UTILITY_SUCCESS) ok = false;
        if (utility_symtab_init(&pst, &pa, 16U, 64U) != UTILITY_SUCCESS) ok = false;
        if (utility_diag_bag_init(&pbag, &pa, &pi, 8U) != UTILITY_SUCCESS) ok = false;
        if (utility_intern_cstr(&pi, "typedef_ffi", &pid) != UTILITY_SUCCESS || pid == UTILITY_SYM_INVALID) ok = false;
        pe.sym_id = pid;
        pe.ns = UTILITY_SYM_NS_ORDINARY;
        pe.kind = 1U;
        if (utility_symtab_define(&pst, &pe) != UTILITY_SUCCESS) ok = false;
        if (!utility_symtab_lookup(&pst, pid, UTILITY_SYM_NS_ORDINARY, &pout) || pout.kind != 1U) ok = false;
        utility_intern_destroy(&pi);
        utility_arena_destroy(&pa);
    }

    /* 10. Layer 0 Glue ABI & luaz LZGL Descriptor FFI Seam Check */
    {
        char ebuf[16];
        luaz_module_desc_t ldesc{};
        utility_glue_copy_err(ebuf, sizeof(ebuf), "cpp_exception_overflow_msg");
        if (ebuf[15] != '\0' || std::strcmp(ebuf, "cpp_exception_o") != 0) ok = false;
        ldesc.abi_magic = LUAZ_ABI_MAGIC;
        ldesc.abi_version = LUAZ_ABI_VERSION_1;
        ldesc.struct_size = static_cast<utility_u32_t>(sizeof(luaz_module_desc_t));
        if (ldesc.abi_magic != 0x4C5A474CUL || ldesc.struct_size != 56U) ok = false;
        if (sizeof(ccc_ir_inst_t) != 64U || sizeof(utility_bridge_slot_t) != 48U) ok = false;
    }

    if (ok) {
        std::printf("[SEC-07]  C89 <-> C++20 FFI static_assert & noexcept : PASS\n");
        return 0;
    }
    std::printf("[SEC-07]  C89 <-> C++20 FFI static_assert & noexcept : FAIL\n");
    return 1;
}
