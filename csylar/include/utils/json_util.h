#if 0 // Stage 2+: JSON configuration support is outside the local stage-1 baseline.
/*************************************************
 * 描述: json 工具
 *
 * File: json_util.h
 * Author: Rare
 * Date: 2026/09/18-18:30
 * Update:
 * ************************************************/
#ifndef __RARE_JSON_UTIL_H__
#define __RARE_JSON_UTIL_H__

#include <json/json.h>

#include <string>

namespace rare {
    class JsonUtil {
    public:
        static std::string ToString(const Json::Value& json);
    };
}// namespace rare
#endif
#endif // Stage 2+
