/*************************************************
 * 描述： 封装宏
 *
 * File：macro.h
 * Author：Cipher
 * Date：2026/1/13-10:51
 * Update：
 * ************************************************/

#ifndef RARE_MACRO_H
#define RARE_MACRO_H

#include <assert.h>
#include <string.h>

#include "util.h"


#if defined __GNUC__ || defined __llvm__

/// LIKCLY 宏的封装, 告诉编译器优化,条件大概率成立
#define RARE_LIKELY(x) __builtin_expect(!!(x), 1)

/// UNLIKCLY 宏的封装, 告诉编译器优化,条件大概率不成立
#define RARE_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define RARE_LIKELY(x) (x)
#define RARE_UNLIKELY(x) (x)

#endif

#define RARE_ASSERT(x)                                                              \
    if (!(x)) {                                                                     \
        RARE_LOG_ERROR(RARE_LOG_ROOT()) << "ASSERTION: " << #x << "\nbacktrace:\n"  \
                                        << rare::BacktraceToString(100, 2, "    "); \
        assert(x);                                                                  \
    }

#define RARE_ASSERT2(x, w)                                                          \
    if (!(x)) {                                                                     \
        RARE_LOG_ERROR(RARE_LOG_ROOT()) << "ASSERTION: " << #x << "\n"              \
                                        << w << "\nbacktrace:\n"                    \
                                        << rare::BacktraceToString(100, 2, "    "); \
        assert(x);                                                                  \
    }

#endif// RARE_MACRO_H
