/******************************************************************************
- Filename:    utility_portable.h
- Author:      <michkochris@gmail.com>
- Date:        2025-01-04
- Description: Cross-platform portability definitions and C89/C90 standard compatibility layer
- LICENSE:     GPLv3
-
- GPLv3 is the platinum shield of open source software and freedom.
- Turning code into a permanent public asset that protects builders and users
- from patent warfare and locked-down hardware.
-
 ******************************************************************************/

#ifndef UTILITY_PORTABLE_H
#define UTILITY_PORTABLE_H

#if !defined(_POSIX_C_SOURCE) && !defined(_GNU_SOURCE) && !defined(_XOPEN_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>
#include <fcntl.h>
#include <errno.h>

/* Detect C99 or later, or GCC/Clang with <stdint.h> (Gen 1 compat; future ccc may define __CCC__) */
#if !defined(__CCC__) && ((defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L) || defined(__GNUC__) || defined(__clang__))
#include <stdint.h>
#include <stddef.h>
#else
/* Strict C89/C90 fallback */
#include <stddef.h>

typedef unsigned char      uint8_t;
typedef signed char        int8_t;
typedef unsigned short     uint16_t;
typedef signed short       int16_t;
typedef unsigned int       uint32_t;
typedef signed int         int32_t;

#ifdef _MSC_VER
typedef unsigned __int64   uint64_t;
typedef __int64            int64_t;
#else
typedef unsigned long      uint64_t;
typedef long               int64_t;
#endif
#endif

#ifndef UTILITY_TRUE
#define UTILITY_TRUE  1
#endif

#ifndef UTILITY_FALSE
#define UTILITY_FALSE 0
#endif

#ifndef SIZE_MAX
#define SIZE_MAX ((size_t)-1)
#endif

/*
 * Strict ISO C89/C90 compile-time assertion (use at file scope or top of block).
 */
#ifndef UTILITY_STATIC_ASSERT
#define UTILITY_STATIC_ASSERT_JOIN2(a, b) a##b
#define UTILITY_STATIC_ASSERT_JOIN(a, b)  UTILITY_STATIC_ASSERT_JOIN2(a, b)
#define UTILITY_STATIC_ASSERT(cond, name) \
    typedef char UTILITY_STATIC_ASSERT_JOIN(utility_static_assert_, name)[(cond) ? 1 : -1]
#endif

/*
 * Gen 2 Pure ANSI C89 Fixed-Width Integer Types (Zero <stdint.h> Dependency).
 * Selected via <limits.h> without shift UB or overflow on ILP32/LP64.
 */
typedef unsigned char utility_u8_t;
typedef signed char   utility_i8_t;

#if (USHRT_MAX == 65535U)
typedef unsigned short utility_u16_t;
typedef signed short   utility_i16_t;
#else
typedef unsigned short utility_u16_t;
typedef signed short   utility_i16_t;
#endif

#if (UINT_MAX >= 4294967295UL) && ((UINT_MAX / 65535U) == 65537U)
typedef unsigned int utility_u32_t;
typedef signed int   utility_i32_t;
#else
typedef unsigned long utility_u32_t;
typedef signed long   utility_i32_t;
#endif

#if ((LONG_MAX / 2147483647L) / 2147483647L) >= 2L
/* LP64: plain long is 64-bit in strict ANSI C89 */
typedef unsigned long utility_u64_t;
typedef signed long   utility_i64_t;
#elif defined(_MSC_VER)
typedef unsigned __int64 utility_u64_t;
typedef signed __int64   utility_i64_t;
#elif defined(__GNUC__) || defined(__clang__)
/* ILP32/LLP64 under GCC/Clang: __extension__ silences -std=c89 -Wpedantic */
__extension__ typedef unsigned long long utility_u64_t;
__extension__ typedef signed long long   utility_i64_t;
#else
typedef unsigned long utility_u64_t;
typedef signed long   utility_i64_t;
#endif

UTILITY_STATIC_ASSERT(CHAR_BIT == 8, char_bit_is_8);
UTILITY_STATIC_ASSERT(sizeof(utility_u8_t) == 1, utility_u8_size_1);
UTILITY_STATIC_ASSERT(sizeof(utility_i8_t) == 1, utility_i8_size_1);
UTILITY_STATIC_ASSERT(sizeof(utility_u16_t) == 2, utility_u16_size_2);
UTILITY_STATIC_ASSERT(sizeof(utility_i16_t) == 2, utility_i16_size_2);
UTILITY_STATIC_ASSERT(sizeof(utility_u32_t) == 4, utility_u32_size_4);
UTILITY_STATIC_ASSERT(sizeof(utility_i32_t) == 4, utility_i32_size_4);
UTILITY_STATIC_ASSERT(sizeof(utility_u64_t) == 8, utility_u64_size_8);
UTILITY_STATIC_ASSERT(sizeof(utility_i64_t) == 8, utility_i64_size_8);
UTILITY_STATIC_ASSERT(sizeof(size_t) >= sizeof(void *), utility_size_t_holds_ptr);

/*
 * Strict ISO C89/C90 64-bit constant constructors (zero ULL/LL suffixes).
 * Safe on both 32-bit ILP32 and 64-bit LP64 targets under -std=c89 -Wpedantic.
 */
#ifndef UTILITY_U64_C
#define UTILITY_U64_C(hi, lo) \
    ((((utility_u64_t)((utility_u32_t)(hi))) << 32) | ((utility_u64_t)((utility_u32_t)(lo))))
#endif

#ifndef UTILITY_I64_C
#define UTILITY_I64_C(hi, lo) ((utility_i64_t)UTILITY_U64_C((hi), (lo)))
#endif

/*
 * Pure ANSI C89 Default Alignment Union (zero <stdalign.h> / max_align_t).
 */
union utility_max_align {
    long          l;
    utility_i64_t i64;
    double        d;
    void         *p;
    void        (*fp)(void);
};

#define UTILITY_DEFAULT_ALIGN (sizeof(union utility_max_align))

#endif /* UTILITY_PORTABLE_H */
