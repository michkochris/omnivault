/*
 * examples/embed_cc.cc — C++20 Header-Only RAII Wrapper Litmus Test
 */
#include <cstdio>
#include <string>
#include <thread>
#include "perlz.hpp"

static utility_i32_t host_mul(perlz_call_t *call, void *) noexcept {
    utility_i64_t a = 0, b = 0;
    if (perlz_call_arg_i64(call, 0U, &a) != PERLZ_OK ||
        perlz_call_arg_i64(call, 1U, &b) != PERLZ_OK) return PERLZ_ERR_TYPE;
    return perlz_call_ret_i64(call, a * b);
}

int main() {
    std::string one_shot;
    if (perlz::eval("say 'tier1=', 6 * 7;", one_shot) != PERLZ_OK || one_shot != "tier1=42\n") return 1;

    perlz::Program prog;
    if (perlz::compile("say 'prod=', host_mul(6, 7);", prog) != PERLZ_OK) return 1;
    if (perlz::register_fn(prog, "host_mul", host_mul) != PERLZ_OK) return 1;

    std::string out1, out2;
    utility_i32_t r1 = PERLZ_ERR_RUNTIME, r2 = PERLZ_ERR_RUNTIME;
    std::thread t1([&] { r1 = perlz::run(prog, out1); });
    std::thread t2([&] { r2 = perlz::run(prog, out2); });
    t1.join();
    t2.join();

    if (r1 != PERLZ_OK || r2 != PERLZ_OK || out1 != "prod=42\n" || out2 != "prod=42\n") return 1;
    std::printf("EMBED_CC_EXAMPLE: PASS (RAII + 2 std::threads -> %s", out1.c_str());
    return 0;
}
