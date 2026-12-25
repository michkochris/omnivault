/******************************************************************************
- Filename:    test_omni_ffi_guard.cc
- Author:      <michkochris@gmail.com>
- Date:        2026-12-25
- Description: C++20 SEC-07 Verification Harness:
               - Compile-time static_assert ABI locks (omni_guard.h)
               - noexcept FFI boundary exception translation
               - RAII OmniZeroizeGuard secret wipe verification
               - omni_security *_host isolation & broker policy enforcement
- LICENSE:     GPLv3
 ******************************************************************************/

#include "omni_guard.h"
#include "omni_security.h"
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

    if (ok) {
        std::printf("[SEC-07]  C89 <-> C++20 FFI static_assert & noexcept : PASS\n");
        return 0;
    }
    std::printf("[SEC-07]  C89 <-> C++20 FFI static_assert & noexcept : FAIL\n");
    return 1;
}
