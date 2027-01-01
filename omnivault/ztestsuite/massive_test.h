/******************************************************************************
- Filename:    massive_test.h
- Author:      <michkochris@gmail.com>
- Date:        2026-12-30
- Description: CCC Grouped Lexing & Parsing Corpus — C89/C++ FFI Shared Header
               (Designed to grow over time alongside massive_test.{c,cc,java}).
- LICENSE:     GPLv3
 ******************************************************************************/

#ifndef CCC_MASSIVE_TEST_H
#define CCC_MASSIVE_TEST_H

#define CCC_MT_VERSION_MAJOR 1
#define CCC_MT_VERSION_MINOR 0
#define CCC_MT_MAGIC_MASK    0xFF00U

#if (1UL << 8) + 44U == 300U
#define CCC_MT_CONST_OK 1
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned long ccc_mt_u64_t;

typedef enum ccc_mt_kind {
    CCC_MT_KIND_NONE = 0,
    CCC_MT_KIND_INT  = 1,
    CCC_MT_KIND_STR  = 2
} ccc_mt_kind_t;

typedef struct ccc_mt_token {
    ccc_mt_kind_t kind;
    ccc_mt_u64_t  line;
    ccc_mt_u64_t  col;
    const char   *lexeme;
} ccc_mt_token_t;

int ccc_mt_checksum(const char *buf, unsigned long len);
ccc_mt_u64_t ccc_mt_mix64(ccc_mt_u64_t a, ccc_mt_u64_t b);

#ifdef __cplusplus
}
#endif

#endif /* CCC_MASSIVE_TEST_H */
