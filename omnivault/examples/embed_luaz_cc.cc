/******************************************************************************
- Filename:    examples/embed_luaz_cc.cc
- Author:      <michkochris@gmail.com>
- Date:        2027-01-01
- Description: C++20 RAII Embedding Verification for `luaz.hpp` ([FLUAZ-04]).
               Compiled with `g++ -std=c++20 -Wall -Wextra -Werror -O2`
               (WITHOUT `-fno-exceptions`) against pure C89 `libluaz.a`.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "luaz.hpp"
#include <iostream>
#include <string>

int main() {
    /* 1. Happy path: RAII Program + State + coroutine + capture */
    {
        auto prog = luaz::Program::compile(
            "local co = coroutine.create(function(x) coroutine.yield(x + 10); return x + 20 end)\n"
            "local ok1, v1 = coroutine.resume(co, 5)\n"
            "local ok2, v2 = coroutine.resume(co)\n"
            "print('CPP20_LUAZ:' .. tostring(v1) .. ':' .. tostring(v2))\n",
            "embed_ok.lua"
        );
        luaz::State st(prog);
        {
            luaz::StackGuard guard(st.get());
            (void)luaz_push_i64(st.get(), 99);
        }
        std::string out = st.run_capture();
        if (out.find("CPP20_LUAZ:15:25") == std::string::npos) {
            std::cerr << "FAIL: unexpected output: " << out << "\n";
            return 1;
        }
    }

    /* 2. Exception path: Lua runtime error -> C++20 luaz::Error caught cleanly */
    {
        bool caught = false;
        try {
            auto prog = luaz::Program::compile("error('boom_from_luaz')", "embed_err.lua");
            luaz::State st(prog);
            st.run();
        } catch (const luaz::Error &e) {
            if (std::string(e.what()).find("boom_from_luaz") != std::string::npos) {
                caught = true;
            }
        }
        if (!caught) {
            std::cerr << "FAIL: expected luaz::Error exception\n";
            return 2;
        }
    }

    std::cout << "[PASS] [FLUAZ-04]: C++20 luaz.hpp RAII wrapper + exception handling verified\n";
    return 0;
}
