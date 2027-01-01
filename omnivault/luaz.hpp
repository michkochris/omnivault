/******************************************************************************
- Filename:    luaz.hpp
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: Header-Only C++20 RAII Wrapper for Clean-Room `luaz` Micro-Lua
               C89 ABI (`luaz_stack_interface.h`).
               - Move-only RAII `luaz::Program` & `luaz::State` (zero leaks)
               - `luaz::Error` inheriting `std::runtime_error`
               - `luaz::StackGuard` restoring top on scope exit
               - Zero libstdc++ leaked into `libluaz.{a,so}` (header-only!)
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef OMNIVAULT_LUAZ_HPP
#define OMNIVAULT_LUAZ_HPP

#include "luaz_stack_interface.h"
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace luaz {

class Error : public std::runtime_error {
public:
    explicit Error(luaz_status_t code, const std::string &msg)
        : std::runtime_error(msg), code_(code) {}
    luaz_status_t code() const noexcept { return code_; }
private:
    luaz_status_t code_;
};

class Program {
public:
    Program() noexcept = default;
    ~Program() { reset(); }

    Program(const Program &) = delete;
    Program &operator=(const Program &) = delete;

    Program(Program &&other) noexcept : prog_(other.prog_) {
        other.prog_ = nullptr;
    }
    Program &operator=(Program &&other) noexcept {
        if (this != &other) {
            reset();
            prog_ = other.prog_;
            other.prog_ = nullptr;
        }
        return *this;
    }

    static Program compile(std::string_view source, std::string_view chunk_name = "<cpp>") {
        luaz_prog_t *raw = nullptr;
        char err[256];
        err[0] = '\0';
        std::string cname(chunk_name);
        luaz_status_t st = luaz_prog_compile(
            source.data(), source.size(), cname.c_str(), &raw, err, sizeof(err)
        );
        if (st != LUAZ_OK || !raw) {
            throw Error(st, err[0] ? std::string(err) : std::string("luaz syntax error"));
        }
        return Program(raw);
    }

    void register_module(const luaz_module_desc_t *desc) {
        luaz_status_t st = luaz_prog_register_module(prog_, desc);
        if (st != LUAZ_OK) {
            throw Error(st, "luaz_prog_register_module failed");
        }
    }

    const luaz_prog_t *get() const noexcept { return prog_; }
    explicit operator bool() const noexcept { return prog_ != nullptr; }

    void reset() noexcept {
        if (prog_) {
            luaz_prog_destroy(prog_);
            prog_ = nullptr;
        }
    }

private:
    explicit Program(luaz_prog_t *p) noexcept : prog_(p) {}
    luaz_prog_t *prog_ = nullptr;
};

class StackGuard {
public:
    explicit StackGuard(luaz_state_t *L) noexcept : L_(L), saved_(L ? luaz_gettop(L) : 0) {}
    ~StackGuard() {
        if (L_) {
            (void)luaz_settop(L_, saved_);
        }
    }
    StackGuard(const StackGuard &) = delete;
    StackGuard &operator=(const StackGuard &) = delete;
private:
    luaz_state_t *L_;
    int saved_;
};

class State {
public:
    explicit State(const Program &prog) : L_(luaz_state_new(prog.get())) {
        if (!L_) {
            throw Error(LUAZ_ERR_OOM, "luaz_state_new failed");
        }
    }
    ~State() { reset(); }

    State(const State &) = delete;
    State &operator=(const State &) = delete;

    State(State &&other) noexcept : L_(other.L_) { other.L_ = nullptr; }
    State &operator=(State &&other) noexcept {
        if (this != &other) {
            reset();
            L_ = other.L_;
            other.L_ = nullptr;
        }
        return *this;
    }

    void add_search_path(std::string_view dir) {
        std::string d(dir);
        luaz_status_t st = luaz_state_add_search_path(L_, d.c_str());
        if (st != LUAZ_OK) throw Error(st, "luaz_state_add_search_path failed");
    }

    void set_io_policy(bool allow_io) noexcept {
        luaz_state_set_io_policy(L_, allow_io ? 1 : 0);
    }

    void register_module(const luaz_module_desc_t *desc) {
        luaz_status_t st = luaz_register_module(L_, desc);
        if (st != LUAZ_OK) throw Error(st, "luaz_register_module failed");
    }

    std::string run_capture(std::size_t max_out = 4096) {
        std::string buf(max_out, '\0');
        std::size_t out_len = 0;
        luaz_state_set_output_buf(L_, buf.data(), buf.size(), &out_len);
        luaz_status_t st = luaz_state_run(L_);
        if (st != LUAZ_OK) {
            const char *emsg = luaz_state_get_error(L_);
            throw Error(st, (emsg && emsg[0]) ? std::string(emsg) : std::string("luaz runtime error"));
        }
        buf.resize(out_len);
        return buf;
    }

    void run() {
        luaz_status_t st = luaz_state_run(L_);
        if (st != LUAZ_OK) {
            const char *emsg = luaz_state_get_error(L_);
            throw Error(st, (emsg && emsg[0]) ? std::string(emsg) : std::string("luaz runtime error"));
        }
    }

    luaz_state_t *get() const noexcept { return L_; }

    void reset() noexcept {
        if (L_) {
            luaz_state_destroy(L_);
            L_ = nullptr;
        }
    }

private:
    luaz_state_t *L_ = nullptr;
};

} /* namespace luaz */

#endif /* OMNIVAULT_LUAZ_HPP */
