/******************************************************************************
- Filename:    massive_test.c
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: CCC Grouped Lexing & Parsing Corpus — Pure ANSI C89 Source
               Exercises ccc_c lexing, preprocessor #if eval, structs, typedefs,
               operators, literals, and function definitions.
- LICENSE:     GPLv3
 ******************************************************************************/

#include "massive_test.h"

#define CCC_MT_SEED 0x9E37U

#if (3U * 7U + 21U) == 42U
#define CCC_MT_MATH_VERIFIED 1
#endif

typedef struct ccc_mt_state {
    ccc_mt_u64_t acc;
    int          flags;
} ccc_mt_state_t;

static ccc_mt_u64_t ccc_mt_step(ccc_mt_u64_t x, unsigned int shift) {
    return (x << shift) ^ (x >> (shift & 7U)) ^ (ccc_mt_u64_t)CCC_MT_SEED;
}

int ccc_mt_checksum(const char *buf, unsigned long len) {
    unsigned long i;
    int sum = 0;
    if (!buf) {
        return -1;
    }
    for (i = 0UL; i < len; i++) {
        sum = (sum * 31) + (int)(unsigned char)buf[i];
    }
    return sum;
}

ccc_mt_u64_t ccc_mt_mix64(ccc_mt_u64_t a, ccc_mt_u64_t b) {
    ccc_mt_state_t st;
    st.acc = ccc_mt_step(a, 5U);
    st.flags = 1;
    return st.acc + (b ^ 0x5A5AU);
}
