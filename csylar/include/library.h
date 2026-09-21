#if 0 // Stage 2+: module library support is outside the local stage-1 baseline.
/*************************************************
 * 描述:
 *
 * File: library.h
 * Author: Rare
 * Date: 2026/09/20-16:29
 * Update:
 * ************************************************/
#ifndef __RARE_LIBRARY_H__
#define __RARE_LIBRARY_H__

#include <dlfcn.h>

#include <memory>

#include "config.h"
#include "env.h"
#include "logger.h"
#include "module.h"

namespace rare {

    class Library {
    public:
        static Module::ptr GetModule(const std::string& path);
    };
}// namespace rare

#endif
#endif // Stage 2+
