#include "utils/json_util.h"

namespace rare {
    std::string JsonUtil::ToString(const Json::Value& json) {
        Json::FastWriter w;
        return w.write(json);
    }
}// namespace rare