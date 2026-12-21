#include "streams/load_balance.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <sstream>

#include "logger.h"
#include "macro.h"
#include "mutex.h"
#include "util.h"
#include "worker.h"


namespace rare {
    static auto g_logger = RARE_LOG_NAME("system");

    void HolderStats::clear() {
        m_usedTime.store(0, std::memory_order_relaxed);
        m_total.store(0, std::memory_order_relaxed);
        m_doing.store(0, std::memory_order_relaxed);
        m_timeouts.store(0, std::memory_order_relaxed);
        m_oks.store(0, std::memory_order_relaxed);
        m_errs.store(0, std::memory_order_relaxed);
    }

    float HolderStats::getWeight(float rate) {
        float base = m_total + 20;
        return std::min((m_oks * 1.0 / (m_usedTime + 1)) * 2.0, 50.0) * (1 - 4.0 * m_timeouts / base) *
               (1 - 1 * m_doing / base) * (1 - 10.0 * m_errs / base) * rate;
    }

    std::string HolderStats::toString() {
        uint32_t total = m_total.load(std::memory_order_relaxed);
        uint32_t used_time = m_usedTime.load(std::memory_order_relaxed);
        uint32_t doing = m_doing.load(std::memory_order_relaxed);
        uint32_t timeouts = m_timeouts.load(std::memory_order_relaxed);
        uint32_t oks = m_oks.load(std::memory_order_relaxed);
        uint32_t errs = m_errs.load(std::memory_order_relaxed);

        std::stringstream ss;
        ss << "[Stat total=" << total << " used_time=" << used_time << " doing=" << doing << " timeouts=" << timeouts
           << " oks=" << oks << " errs=" << errs << " oks_rate=" << (total ? (oks * 100.0 / total) : 0.0)
           << " errs_rate=" << (total ? (errs * 100.0 / total) : 0.0)
           << " avg_used=" << (oks ? (used_time * 1.0 / oks) : 0.0) << " weight=" << getWeight(1) << "]";
        return ss.str();
    }

    HolderStatsSet::HolderStatsSet(uint32_t size) {
        m_stats.resize(size);
    }
    HolderStats& HolderStatsSet::get(const uint32_t& now) {
        init(now);
        return m_stats[now % m_stats.size()];
    }
    float HolderStatsSet::getWeight(const uint32_t& now) {
        init(now);
        float v = 0;
        for (size_t i = 1; i < m_stats.size(); ++i) {
            v += m_stats[now % m_stats.size()].getWeight(1 - 0.1 * i);
        }
        return v;
    }
    HolderStats HolderStatsSet::getTotal() {
        HolderStats rt;
        for (auto& i: m_stats) {
// #define XX(f) rt.f += i.f
#define XX(f) rt.f.fetch_add(i.f.load(std::memory_order_relaxed), std::memory_order_relaxed)
            XX(m_usedTime);
            XX(m_total);
            XX(m_doing);
            XX(m_timeouts);
            XX(m_oks);
            XX(m_errs);
#undef XX
        }
        return rt;
    }

    void HolderStatsSet::init(const uint32_t& now) {
        if (m_lastUpdateTime < now) {
            for (uint32_t t = m_lastUpdateTime + 1, i = 0; t <= now && i < m_stats.size(); ++t, ++i) {
                m_stats[t % m_stats.size()].clear();
            }
            m_lastUpdateTime = now;
        }
    }

    HolderStats& LoadBalanceItem::get(const uint32_t& now) {
        return m_stats.get(now);
    }

    bool LoadBalanceItem::isValid() {
        return m_stream && m_stream->isConnected();
    }

    void LoadBalanceItem::close() {
        if (m_stream) {
            auto stream = m_stream;
            rare::WorkerMgr::GetInstance()->schedule("service_io", [stream] {
                stream->close();
            });
        }
    }

    std::string LoadBalanceItem::toString() {
        std::stringstream ss;
        ss << "[Item id=" << m_id << " weight=" << getWeight();
        if (!m_stream) {
            ss << " stream=null";
        } else {
            ss << " stream=[" << m_stream->getRemoteAddressString() << " is_connected=" << m_stream->isConnected()
               << "]";
        }
        ss << m_stats.getTotal().toString() << "]";
        // float w = 0;
        // float w2 = 0;
        // for(uint64_t n = 0; n < 5; ++n) {
        //     if(n) {
        //         ss << ",";
        //     } else {
        //         ss << m_stats.get(time(0) - n).toString();
        //     }
        //     w += m_stats.get(time(0) - n).getWeight();
        //     w2 += m_stats.get(time(0) - n).getWeight() * (1 - n * 0.1);
        //     ss << m_stats.get(time(0) - n).getWeight();
        // }
        // ss << " w=" << w;
        // ss << " w2=" << w2;
        return ss.str();
    }

    void LoadBalance::add(LoadBalanceItem::ptr v) {
        RWMutexType::WriteLock lock(&m_mutex);
        m_datas[v->getId()] = v;
        initNolock();
    }

    void LoadBalance::del(LoadBalanceItem::ptr v) {
        RWMutexType::WriteLock lock(&m_mutex);
        m_datas.erase(v->getId());
        initNolock();
    }

    void LoadBalance::set(const std::vector<LoadBalanceItem::ptr>& vs) {
        RWMutexType::WriteLock lock(&m_mutex);
        m_datas.clear();
        for (auto& i: vs) {
            m_datas[i->getId()] = i;
        }
        initNolock();
    }

    LoadBalanceItem::ptr LoadBalance::getById(uint64_t id) {
        RWMutexType::WriteLock lock(&m_mutex);
        auto it = m_datas.find(id);
        return it == m_datas.end() ? nullptr : it->second;
    }

    void LoadBalance::update(const std::unordered_map<uint64_t, LoadBalanceItem::ptr>& adds,
                             std::unordered_map<uint64_t, LoadBalanceItem::ptr>& dels) {
        RWMutexType::WriteLock lock(&m_mutex);
        for (auto& i: dels) {
            auto it = m_datas.find(i.first);
            if (it != m_datas.end()) {
                i.second = it->second;
                m_datas.erase(it);
            }
        }
        for (auto& i: adds) {
            m_datas[i.first] = i.second;
        }
        initNolock();
    }

    void LoadBalance::init() {
        RWMutexType::WriteLock lock(&m_mutex);
        initNolock();
    }

    std::string LoadBalance::statusString(const std::string& prefix) {
        RWMutexType::WriteLock lock(&m_mutex);
        auto datas = m_datas;
        lock.unlock();
        std::stringstream ss;
        ss << prefix << "init_time" << rare::Time2Str(m_lastInitTime / 1000) << std::endl;
        for (auto& i: datas) {
            ss << prefix << i.second->toString() << std::endl;
        }
        return ss.str();
    }

    void LoadBalance::checkInit() {
        uint64_t ts = rare::GetCurrentMS();
        if (ts - m_lastInitTime > 500) {
            init();
            m_lastInitTime = ts;
        }
    }

    LoadBalanceItem::ptr RoundRobinLoadBalance::get(uint64_t v) {
        checkInit();
        RWMutexType::WriteLock lock(&m_mutex);
        if (m_items.empty()) {
            return nullptr;
        }
        uint32_t r = (v == (uint64_t)-1 ? rand() : v) % m_items.size();
        for (size_t i = 0; i < m_items.size(); ++i) {
            auto& h = m_items[(r + 1) % m_items.size()];
            if (h->isValid()) {
                return h;
            }
        }
        return nullptr;
    }

    void RoundRobinLoadBalance::initNolock() {
        decltype(m_items) items;
        for (auto& i: m_datas) {
            if (i.second->isValid()) {
                items.push_back(i.second);
            }
        }
        items.swap(m_items);
    }

    void FairLoadBalanceItem::clear() {
    }

    int32_t FairLoadBalanceItem::getWeight() {
        int32_t v = m_weight * m_stats.getWeight();
        if (m_stream->isConnected()) {
            return v > 1 ? v : 1;
        }
        return 1;
    }

    LoadBalanceItem::ptr WeightLoadBalance::get(uint64_t v) {
        checkInit();
        RWMutexType::ReadLock lock(&m_mutex);
        int32_t idx = getIdx(v);
        if (idx == -1) {
            return nullptr;
        }
        for (size_t i = 0; i < m_items.size(); ++i) {
            auto& h = m_items[(idx + 1) % m_items.size()];
            if (h->isValid()) {
                return h;
            }
        }
        return nullptr;
    }

    FairLoadBalanceItem::ptr WeightLoadBalance::getAsFair() {
        auto item = get();
        if (item) {
            return std::static_pointer_cast<FairLoadBalanceItem>(item);
        }
        return nullptr;
    }

    void WeightLoadBalance::initNolock() {
        decltype(m_items) items;
        for (auto& i: m_datas) {
            if (i.second->isValid()) {
                items.push_back(i.second);
            }
        }
        items.swap(m_items);
        int64_t total = 0;
        m_weights.resize(m_items.size());
        for (size_t i = 0; i < m_items.size(); ++i) {
            total += m_items[i]->getWeight();
            m_weights[i] = total;
        }
    }

    int32_t WeightLoadBalance::getIdx(uint64_t v) {
        if (m_weights.empty()) {
            return -1;
        }
        int64_t total = *m_weights.rbegin();
        uint64_t dis = (v == (uint64_t)-1 ? rand() : v) % total;
        auto it = std::upper_bound(m_weights.begin(), m_weights.end(), dis);
        RARE_ASSERT(it != m_weights.end());
        return std::distance(m_weights.begin(), it);
    }

    SDLoadBalance::SDLoadBalance(IServiceDiscovery::ptr sd) : m_sd(sd) {
    }

    void SDLoadBalance::start() {
        using namespace std::placeholders;
        m_sd->setServiceCallback(std::bind(&SDLoadBalance::onServiceChange, this, _1, _2, _3, _4));
        m_sd->start();
    }

    void SDLoadBalance::stop() {
        m_sd->stop();
    }

    LoadBalance::ptr SDLoadBalance::get(const std::string& domain, const std::string& service, bool auto_create) {
        do {
            RWMutexType::ReadLock lock(&m_mutex);
            auto it = m_datas.find(domain);
            if (it == m_datas.end()) {
                break;
            }
            auto it1 = it->second.find(service);
            if (it1 == it->second.end()) {
                break;
            }
            return it1->second;
        } while (false);

        auto type = getType(domain, service);
        auto lb = createLoadBalance(type);
        RWMutexType::WriteLock lock(&m_mutex);
        m_datas[domain][service] = lb;
        lock.unlock();
        return lb;
    }

    void SDLoadBalance::initConf(
            const std::unordered_map<std::string, std::unordered_map<std::string, std::string>>& confs) {
        decltype(m_types) types;
        std::unordered_map<std::string, std::unordered_set<std::string>> query_infos;
        for (auto& i: confs) {
            for (auto& n: i.second) {
                ILoadBalance::Type t = ILoadBalance::FAIR;
                if (n.second == "round.robin") {
                    t = ILoadBalance::ROUNDROBIN;
                } else if (n.second == "weight") {
                    t = ILoadBalance::WEIGHT;
                }
                types[i.first][n.first] = t;
                query_infos[i.first].insert(n.first);
            }
        }
        m_sd->setQueryServer(query_infos);
        RWMutexType::WriteLock lock(&m_mutex);
        types.swap(m_types);
        lock.unlock();
    }

    std::string SDLoadBalance::statusString() {
        RWMutexType::ReadLock lock(&m_mutex);
        decltype(m_datas) datas = m_datas;
        lock.unlock();
        std::stringstream ss;
        for (auto& i: datas) {
            ss << i.first << ":" << std::endl;
            for (auto& n: i.second) {
                ss << "\t" << n.first << ":" << std::endl;
                ss << n.second->statusString("\t\t") << std::endl;
            }
        }
        return ss.str();
    }

    void SDLoadBalance::onServiceChange(const std::string& domain, const std::string& service,
                                        const std::unordered_map<uint64_t, ServiceItemInfo::ptr>& old_value,
                                        const std::unordered_map<uint64_t, ServiceItemInfo::ptr>& new_value) {
        RARE_LOG_INFO(g_logger) << "onServiceChange domain=" << domain << " service=" << service;
        auto type = getType(domain, service);
        auto lb = get(domain, service, true);
        std::unordered_map<uint64_t, ServiceItemInfo::ptr> add_values;
        std::unordered_map<uint64_t, LoadBalanceItem::ptr> del_infos;

        for (auto& i: old_value) {
            if (new_value.find(i.first) == new_value.end()) {
                del_infos[i.first];
            }
        }
        for (auto& i: new_value) {
            if (old_value.find(i.first) == old_value.end()) {
                add_values.insert(i);
            }
        }
        std::unordered_map<uint64_t, LoadBalanceItem::ptr> add_infos;
        for (auto& i: add_values) {
            auto stream = m_cb(i.second);
            if (!stream) {
                RARE_LOG_ERROR(g_logger) << "create stream fail, " << i.second->toString();
                continue;
            }
            LoadBalanceItem::ptr lditem = createLoadBalanceItem(type);
            lditem->setId(i.first);
            lditem->setStream(stream);
            lditem->setWeight(10000);
            add_infos[i.first] = lditem;
        }

        lb->update(add_infos, del_infos);
        for (auto& i: del_infos) {
            if (i.second) {
                i.second->close();
            }
        }
    }

    ILoadBalance::Type SDLoadBalance::getType(const std::string& domain, const std::string& service) {
        RWMutexType::ReadLock lock(&m_mutex);
        auto it = m_types.find(domain);
        if (it == m_types.end()) {
            return m_defaultType;
        }
        auto it1 = it->second.find(service);
        if (it1 == it->second.end()) {
            return m_defaultType;
        }
        return it1->second;
    }

    LoadBalance::ptr SDLoadBalance::createLoadBalance(ILoadBalance::Type type) {
        if (type == ILoadBalance::ROUNDROBIN) {
            return RoundRobinLoadBalance::ptr(new RoundRobinLoadBalance);
        } else if (type == ILoadBalance::WEIGHT) {
            return WeightLoadBalance::ptr(new WeightLoadBalance);
        } else if (type == ILoadBalance::FAIR) {
            return WeightLoadBalance::ptr(new WeightLoadBalance);
        }
        return nullptr;
    }

    LoadBalanceItem::ptr SDLoadBalance::createLoadBalanceItem(ILoadBalance::Type type) {
        LoadBalanceItem::ptr item;
        if (type == ILoadBalance::ROUNDROBIN) {
            item.reset(new LoadBalanceItem);
        } else if (type == ILoadBalance::WEIGHT) {
            item.reset(new LoadBalanceItem);
        } else if (type == ILoadBalance::FAIR) {
            item.reset(new FairLoadBalanceItem);
        }
        return item;
    }

}// namespace rare