/*************************************************
 * 描述:
 *
 * File: http11_common.h
 * Author: Rare
 * Date: 2026/09/17-17:58
 * Update:
 * ************************************************/
#ifndef __RARE_HTTP11_COMMON_H__
#define __RARE_HTTP11_COMMON_H__

#include <sys/types.h>

// 给函数指针起别名
typedef void (*element_cb)(void* data, const char* at, size_t length);
typedef void (*field_cb)(void* data, const char* field, size_t flen, const char* value, size_t vlen);

#endif