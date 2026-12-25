/******************************************************************************
- Filename:    omni_guard.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-25
- Description: Layer 1/2 C++20 RAII Scope Guards, noexcept FFI Boundary Gates,
               and Compile-Time ABI Layout Locks (C89 <-> C++20 Seam).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef OMNI_GUARD_H
#define OMNI_GUARD_H

#include "utility_security.h"
#include "utility_tri_pkg.h"
#include "utility_config.h"
#include "omni_echelon_shm.h"

#ifdef __cplusplus
#include <cstddef>
#include <string>
#include <unistd.h>

namespace omnivault {
namespace guard {

/* Compile-time C89 <-> C++20 ABI Layout Locks */
static_assert(sizeof(echelon_fd_msg_t) == 24U, "echelon_fd_msg_t ABI size mismatch");
static_assert(offsetof(echelon_fd_msg_t, magic) == 0U, "echelon_fd_msg_t.magic offset mismatch");
static_assert(offsetof(echelon_fd_msg_t, op) == 4U, "echelon_fd_msg_t.op offset mismatch");

static_assert(offsetof(echelon_shm_entry_t, name) == 0U, "echelon_shm_entry_t.name offset mismatch");
static_assert(offsetof(echelon_shm_entry_t, pid) == 64U, "echelon_shm_entry_t.pid offset mismatch");
static_assert(offsetof(echelon_shm_entry_t, state) == 68U, "echelon_shm_entry_t.state offset mismatch");
static_assert(offsetof(echelon_shm_entry_t, start_ticks) == 72U, "echelon_shm_entry_t.start_ticks offset mismatch");

static_assert(offsetof(echelon_shm_buffer_t, magic) == 0U, "echelon_shm_buffer_t.magic offset mismatch");
static_assert(offsetof(echelon_shm_buffer_t, version) == 4U, "echelon_shm_buffer_t.version offset mismatch");
static_assert(offsetof(echelon_shm_buffer_t, generation) == 8U, "echelon_shm_buffer_t.generation offset mismatch");

static_assert(offsetof(utility_rpm_sig_info_t, sig_offset) == 0U, "utility_rpm_sig_info_t.sig_offset mismatch");
static_assert(offsetof(utility_rpm_sig_info_t, hdr_offset) == 16U, "utility_rpm_sig_info_t.hdr_offset mismatch");
static_assert(offsetof(utility_tri_cfg_t, debian_dir) == 0U, "utility_tri_cfg_t.debian_dir mismatch");
static_assert(sizeof(utility_pkg_record_t) == 560U, "utility_pkg_record_t ABI size mismatch");
static_assert(sizeof(utility_installed_record_t) == 496U, "utility_installed_record_t ABI size mismatch");

/* RAII File Descriptor Guard */
class OmniFdGuard {
public:
    explicit OmniFdGuard(int fd = -1) noexcept : fd_(fd) {}
    ~OmniFdGuard() noexcept {
        if (fd_ >= 0) {
            (void)::close(fd_);
            fd_ = -1;
        }
    }
    OmniFdGuard(const OmniFdGuard &) = delete;
    OmniFdGuard &operator=(const OmniFdGuard &) = delete;

    int get() const noexcept { return fd_; }
    int release() noexcept {
        int out = fd_;
        fd_ = -1;
        return out;
    }

private:
    int fd_;
};

/* RAII Secret Buffer Zeroize Guard (delegates to Layer 0 utility_sec_zeroize) */
class OmniZeroizeGuard {
public:
    OmniZeroizeGuard(void *ptr, std::size_t len) noexcept : ptr_(ptr), len_(len) {}
    ~OmniZeroizeGuard() noexcept {
        if (ptr_ && len_ > 0U) {
            utility_sec_zeroize(ptr_, len_);
        }
    }
    OmniZeroizeGuard(const OmniZeroizeGuard &) = delete;
    OmniZeroizeGuard &operator=(const OmniZeroizeGuard &) = delete;

private:
    void *ptr_;
    std::size_t len_;
};

/* RAII Staging Directory Guard (auto-removes on scope exit unless committed) */
class OmniTempDirGuard {
public:
    explicit OmniTempDirGuard(std::string path) noexcept
        : path_(std::move(path)), committed_(false) {}
    ~OmniTempDirGuard() noexcept {
        if (!committed_ && !path_.empty()) {
            (void)::rmdir(path_.c_str());
        }
    }
    OmniTempDirGuard(const OmniTempDirGuard &) = delete;
    OmniTempDirGuard &operator=(const OmniTempDirGuard &) = delete;

    void commit() noexcept { committed_ = true; }
    const std::string &path() const noexcept { return path_; }

private:
    std::string path_;
    bool committed_;
};

} /* namespace guard */
} /* namespace omnivault */

extern "C" {
#endif

typedef utility_error_t (*omni_ffi_callback_fn)(void *ctx);

/* noexcept FFI gate translating any C++ exception into utility_error_t */
utility_error_t omni_guard_ffi_invoke(omni_ffi_callback_fn fn, void *ctx)
#ifdef __cplusplus
    noexcept
#endif
;

utility_error_t omni_guard_verify_abi(void)
#ifdef __cplusplus
    noexcept
#endif
;

#ifdef __cplusplus
}
#endif

#endif /* OMNI_GUARD_H */
