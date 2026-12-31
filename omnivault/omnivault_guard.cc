/******************************************************************************
- Filename:    omnivault_guard.cc
- Author:      <michkochris@gmail.com>
- Date:        2026-12-25
- Description: Layer 1/2 C++20 noexcept FFI Boundary Gate Implementation
- LICENSE:     GPLv3
 ******************************************************************************/

#include "omnivault_guard.h"
#include <exception>

extern "C" {

utility_error_t omni_guard_ffi_invoke(omni_ffi_callback_fn fn, void *ctx) noexcept {
    if (!fn) {
        return UTILITY_ERROR_NULL_POINTER;
    }
#if defined(__cpp_exceptions)
    try {
        return fn(ctx);
    } catch (const std::bad_alloc &) {
        return UTILITY_ERROR_MEMORY_ALLOCATION;
    } catch (...) {
        return UTILITY_ERROR;
    }
#else
    return fn(ctx);
#endif
}

utility_error_t omni_guard_verify_abi(void) noexcept {
    return UTILITY_SUCCESS;
}

} /* extern "C" */
