/******************************************************************************
- Filename:    massive_test.cc
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: CCC Grouped Lexing & Parsing Corpus — C++20 / C89 FFI Source
               Exercises ccc_cc lexing, namespaces, classes, extern "C" FFI
               boundaries, and systems C++20 constructs (-fno-exceptions).
- LICENSE:     GPLv3
 ******************************************************************************/

#include <stdint.h>
#include "massive_test.h"

#define CCC_MT_CXX_TIER 20

#if (16 + 16) == 32
#define CCC_MT_CXX_EXPR_OK 1
#endif

namespace ccc_workbench {

class OptimizerPass {
public:
    explicit OptimizerPass(uint32_t level) : level_(level) {}
    uint32_t level() const noexcept { return level_; }
private:
    uint32_t level_;
};

struct PassMetrics {
    uint64_t nodes_visited;
    uint64_t folds_applied;
};

} /* namespace ccc_workbench */

extern "C" int ccc_mt_ffi_entry(const char *src, unsigned long len) {
    ccc_workbench::OptimizerPass pass(3U);
    (void)pass;
    return ccc_mt_checksum(src, len);
}

extern "C" ccc_mt_u64_t ccc_mt_ffi_mix(ccc_mt_u64_t a, ccc_mt_u64_t b) {
    return ccc_mt_mix64(a, b);
}
