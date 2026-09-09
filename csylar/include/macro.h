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
#include "util.h"
#include <string.h>

#define RARE_ASSERT(x)                                                              \
    if(!(x)) {                                                                      \
        RARE_LOG_ERROR(RARE_LOG_ROOT()) << "ASSERTION: " << #x << "\nbacktrace:\n"  \
                                        << rare::BacktraceToString(100, 2, "    "); \
        assert(x);                                                                  \
    }

#define RARE_ASSERT2(x, w)                                                          \
    if(!(x)) {                                                                      \
        RARE_LOG_ERROR(RARE_LOG_ROOT()) << "ASSERTION: " << #x << "\n"              \
                                        << w << "\nbacktrace:\n"                    \
                                        << rare::BacktraceToString(100, 2, "    "); \
        assert(x);                                                                  \
    }

#endif  // RARE_MACRO_H
