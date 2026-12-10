/*************************************************
 * 描述: 动态库加载
 *
 * File: library.h
 * Author: Rare
 * Date: 2026/12/07-18:53
 * Update:
 * ************************************************/
#ifndef __RARE_LIBRARY_H__
#define __RARE_LIBRARY_H__

#include <memory.h>

#include "module.h"

namespace rare {
    class Library {
        static Module::ptr GetModule(const std::string& path);
    };
}// namespace rare

#endif