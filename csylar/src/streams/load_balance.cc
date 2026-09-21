// #include "load_balance.h"

// namespace rare {
//     static Logger::ptr g_logger = RARE_LOG_NAME("system");
//     void HolderStats::clear() {
//         m_usedTime = 0;
//         m_total = 0;
//         m_doing = 0;
//         m_timeouts = 0;
//         m_oks = 0;
//         m_errs = 0;
//     }
//     float HolderStats::getWeight(float rate) {
//         float base = m_total + 20;
//         return std::min((m_oks * 1.0 / (m_usedTime + 1)) * 2.0, 50.0) * (1 - 4.0 * m_timeouts / base) *
//                (1 - 1 * m_doing / base) * (1 - 10.0 * m_errs / base) * rate;
//     }
//     std::string HolderStats::toString() {
//         std::stringstream ss;
//         ss << "[Stat total=" << m_total << " used_time=" << m_usedTime << " doing=" << m_doing
//            << " timeouts=" << m_timeouts << " oks=" << m_oks << " errs=" << m_errs
//            << " oks_rate=" << (m_total ? (m_oks * 100.0 / m_total) : 0)
//            << " errs_rate=" << (m_total ? (m_errs * 100.0 / m_total) : 0)
//            << " avg_used=" << (m_oks ? (m_usedTime * 1.0 / m_oks) : 0) << " weight=" << getWeight(1) << "]";
//         return ss.str();
//     }
//     HolderStatsSet::HolderStatsSet(uint32_t size) {
//         m_stats.resize(size);
//     }
//     HolderStats& HolderStatsSet::get(const uint32_t& now) {
//         init(now);
//         return m_stats[now % m_stats.size()];
//     }
//     float HolderStatsSet::getWeight(const uint32_t& now) {
//         init(now);
//         float v = 0;
//         for (size_t i = 0; i < m_stats.size(); i++) {
//             v += m_stats[(now - i) % m_stats.size()].getWeight(1 - 0.1 * i);
//         }
//         return v;
//     }
//     HolderStats HolderStatsSet::getTotal() {
//         HolderStats rt;
//         for (auto& i: m_stats) {
// #define XX(f) rt.f += i.f
//             XX(m_usedTime);
//             XX(m_total);
//             XX(m_doing);
//             XX(m_timeouts);
//             XX(m_oks);
//             XX(m_errs);
// #undef XX
//         }
//         return rt;
//     }
//     void HolderStatsSet::init(const uint32_t& now) {
//         if (m_lastUpdateTime < now) {
//             for (uint32_t t = m_lastUpdateTime + 1, i = 0; t <= now && i < m_stats.size(); ++t, ++i) {
//                 m_stats[t % m_stats.size()].clear();
//             }
//             m_lastUpdateTime = now;
//         }
//     }
//     HolderStats& LoadBalanceItem::get(const uint32_t& now) {
//         return m_stats.get(now);
//     }
// }// namespace rare