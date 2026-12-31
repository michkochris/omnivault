/******************************************************************************
- Filename:    perlz.hpp
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: Optional Header-Only C++20 RAII Wrapper for perlz_api_abi.h.
               Zero boilerplate cleanup via std::unique_ptr; underlying binary
               boundary remains 100% pure compiler-independent ANSI C89.
- LICENSE:     GPLv3
 ******************************************************************************/

#pragma once

#include <memory>
#include <string>
#include <string_view>
#include "perlz_api_abi.h"

namespace perlz {

struct ProgDeleter {
    void operator()(perlz_prog_t *p) const noexcept {
        perlz_prog_destroy(p);
    }
};

using Program = std::unique_ptr<perlz_prog_t, ProgDeleter>;

inline utility_i32_t eval(
    std::string_view code,
    std::string &captured_out,
    perlz_result_t *out_res = nullptr
) noexcept {
    perlz_cfg_t cfg;
    perlz_cfg_init(&cfg);
    cfg.userdata = &captured_out;
    cfg.write_fn = [](void *ud, const char *s, size_t n) noexcept {
        static_cast<std::string *>(ud)->append(s, n);
    };
    perlz_result_t local_res;
    perlz_result_t *res = out_res ? out_res : &local_res;
    return perlz_eval_buf(&cfg, code.data(), code.size(), res);
}

inline utility_i32_t compile(
    std::string_view code,
    Program &out_prog,
    perlz_result_t *out_res = nullptr
) noexcept {
    perlz_prog_t *raw = nullptr;
    perlz_result_t local_res;
    perlz_result_t *res = out_res ? out_res : &local_res;
    utility_i32_t rc = perlz_compile(nullptr, code.data(), code.size(), &raw, res);
    if (rc == PERLZ_OK) {
        out_prog.reset(raw);
    }
    return rc;
}

inline utility_i32_t register_fn(
    Program &prog,
    const char *name,
    perlz_host_fn fn,
    void *userdata = nullptr
) noexcept {
    return perlz_prog_register_fn(prog.get(), name, fn, userdata);
}

inline utility_i32_t run(
    const Program &prog,
    std::string &captured_out,
    perlz_result_t *out_res = nullptr
) noexcept {
    perlz_cfg_t cfg;
    perlz_cfg_init(&cfg);
    cfg.userdata = &captured_out;
    cfg.write_fn = [](void *ud, const char *s, size_t n) noexcept {
        static_cast<std::string *>(ud)->append(s, n);
    };
    perlz_result_t local_res;
    perlz_result_t *res = out_res ? out_res : &local_res;
    return perlz_run(prog.get(), &cfg, res);
}

} /* namespace perlz */
