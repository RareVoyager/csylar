#if 0 // Stage 2+: JSON configuration support is outside the local stage-1 baseline.
#include "utils/json_util.h"

namespace rare {
    std::string JsonUtil::ToString(const Json::Value& json) {
        Json::FastWriter w;
        return w.write(json);
    }
}// namespace rare
#endif // Stage 2+
