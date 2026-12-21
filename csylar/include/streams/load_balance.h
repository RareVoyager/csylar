/*************************************************
 * 描述:负载平衡
 *
 * File: load_balance.h
 * Author: Rare
 * Date: 2026/12/02-16:10
 * Update:
 * ************************************************/
#ifndef __RARE_LOAD_BALANCE_H__
#define __RARE_LOAD_BALANCE_H__

#include <openssl/ec.h>
#include <sys/types.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "mutex.h"
#include "streams/service_discovery.h"
#include "streams/socket_stream.h"
#include "util.h"

namespace rare {
    class HolderStatsSet;
    class HolderStats {
        friend class HolderStatsSet;

    public:
        HolderStats() = default;

        HolderStats& operator=(const HolderStats& o) {
            if (this != &o) {
                m_usedTime.store(o.m_usedTime.load(std::memory_order_relaxed), std::memory_order_relaxed);
                m_total.store(o.m_total.load(std::memory_order_relaxed), std::memory_order_relaxed);
                m_doing.store(o.m_doing.load(std::memory_order_relaxed), std::memory_order_relaxed);
                m_timeouts.store(o.m_timeouts.load(std::memory_order_relaxed), std::memory_order_relaxed);
                m_oks.store(o.m_oks.load(std::memory_order_relaxed), std::memory_order_relaxed);
                m_errs.store(o.m_errs.load(std::memory_order_relaxed), std::memory_order_relaxed);
            }
            return *this;
        }

        HolderStats(const HolderStats& o)
            : m_usedTime(o.m_usedTime.load(std::memory_order_relaxed)),
              m_total(o.m_total.load(std::memory_order_relaxed)),
              m_doing(o.m_doing.load(std::memory_order_relaxed)),
              m_timeouts(o.m_timeouts.load(std::memory_order_relaxed)),
              m_oks(o.m_oks.load(std::memory_order_relaxed)),
              m_errs(o.m_errs.load(std::memory_order_relaxed)) {
        }
        uint32_t getUsedTime() const {
            return m_usedTime.load(std::memory_order_relaxed);
        }
        uint32_t getTotal() const {
            return m_total.load(std::memory_order_relaxed);
        }
        uint32_t getDoing() const {
            return m_doing.load(std::memory_order_relaxed);
        }
        uint32_t getTimeouts() const {
            return m_timeouts.load(std::memory_order_relaxed);
        }
        uint32_t getOks() const {
            return m_oks.load(std::memory_order_relaxed);
        }
        uint32_t getErrs() const {
            return m_errs.load(std::memory_order_relaxed);
        }

        uint32_t incUsedTime(uint32_t v) {
            return m_usedTime.fetch_add(v, std::memory_order_relaxed) + v;
        }
        uint32_t incTotal(uint32_t v) {
            return m_total.fetch_add(v, std::memory_order_relaxed) + v;
        }
        uint32_t incDoing(uint32_t v) {
            return m_doing.fetch_add(v, std::memory_order_relaxed) + v;
        }

        uint32_t incTimeouts(uint32_t v) {
            return m_timeouts.fetch_add(v, std::memory_order_relaxed) + v;
        }
        uint32_t incOks(uint32_t v) {
            return m_oks.fetch_add(v, std::memory_order_relaxed) + v;
        }
        uint32_t incErrs(uint32_t v) {
            return m_errs.fetch_add(v, std::memory_order_relaxed) + v;
        }
        uint32_t decDoing(uint32_t v) {
            return m_doing.fetch_sub(v, std::memory_order_relaxed) - v;
        }

        void clear();

        // 动态权重计算 用于计算负载均衡
        float getWeight(float rate = 1.0f);
        std::string toString();

    private:
        std::atomic<uint32_t> m_usedTime{0};/// 累计请求耗时
        std::atomic<uint32_t> m_total{0};   /// 总请求次数
        std::atomic<uint32_t> m_doing{0};   /// 正在处理的请求数量
        std::atomic<uint32_t> m_timeouts{0};/// 超时请求次数
        std::atomic<uint32_t> m_oks{0};     /// 成功请求次数
        std::atomic<uint32_t> m_errs{0};    /// 总请求次数
    };

    class HolderStatsSet {
    public:
        HolderStatsSet(uint32_t size = 5);
        HolderStats& get(const uint32_t& now = time(0));

        float getWeight(const uint32_t& now = time(0));
        HolderStats getTotal();

    private:
        void init(const uint32_t& now);

    private:
        uint32_t m_lastUpdateTime = 0;// seconds
        std::vector<HolderStats> m_stats;
    };

    class LoadBalanceItem {
    public:
        typedef std::shared_ptr<LoadBalanceItem> ptr;
        virtual ~LoadBalanceItem() {
        }
        SocketStream::ptr getStream() const {
            return m_stream;
        }

        void setStream(SocketStream::ptr v) {
            m_stream = v;
        }

        uint64_t getId() const {
            return m_id;
        }
        void setId(const uint64_t& id) {
            m_id = id;
        }

        HolderStats& get(const uint32_t& now = time(0));
        template<class T>
        std::shared_ptr<T> getStreamAs() {
            return std::dynamic_pointer_cast<T>(m_stream);
        }
        int32_t getWeight() const {
            return m_weight;
        }
        void setWeight(const int32_t& weight) {
            m_weight = weight;
        }

        virtual bool isValid();
        void close();
        std::string toString();

    protected:
        uint64_t m_id = 0;
        SocketStream::ptr m_stream;
        int32_t m_weight = 0;
        HolderStatsSet m_stats;
    };

    class ILoadBalance {
    public:
        enum Type {
            ROUNDROBIN = 1,/// 轮询策略
            WEIGHT = 2,    /// 加权策略
            FAIR = 3       /// 公平调度策略
        };

        enum Error {
            NO_SERVICE = -101,
            NO_CONNECTION = -102,
        };
        typedef std::shared_ptr<ILoadBalance> ptr;
        virtual ~ILoadBalance() {
        }
        virtual LoadBalanceItem::ptr get(uint64_t v = -1) = 0;
    };


    class LoadBalance : public ILoadBalance {
    public:
        typedef rare::RWMutex RWMutexType;
        typedef std::shared_ptr<LoadBalance> ptr;
        void add(LoadBalanceItem::ptr v);
        void del(LoadBalanceItem::ptr v);
        void set(const std::vector<LoadBalanceItem::ptr>& vs);

        LoadBalanceItem::ptr getById(uint64_t id);
        void update(const std::unordered_map<uint64_t, LoadBalanceItem::ptr>& adds,
                    std::unordered_map<uint64_t, LoadBalanceItem::ptr>& dels);
        void init();

        std::string statusString(const std::string& prefix);

    protected:
        virtual void initNolock() = 0;
        void checkInit();

    protected:
        RWMutexType m_mutex;
        std::unordered_map<uint64_t, LoadBalanceItem::ptr> m_datas;
        uint64_t m_lastInitTime = 0;
    };

    class RoundRobinLoadBalance : public LoadBalance {
    public:
        typedef std::shared_ptr<RoundRobinLoadBalance> ptr;
        virtual LoadBalanceItem::ptr get(uint64_t v = -1) override;

    protected:
        virtual void initNolock() override;

    protected:
        std::vector<LoadBalanceItem::ptr> m_items;
    };

    class FairLoadBalanceItem : public LoadBalanceItem {
    public:
        typedef std::shared_ptr<FairLoadBalanceItem> ptr;

        void clear();
        virtual int32_t getWeight();
    };

    class WeightLoadBalance : public LoadBalance {
    public:
        typedef std::shared_ptr<WeightLoadBalance> ptr;
        virtual LoadBalanceItem::ptr get(uint64_t v = -1) override;

        FairLoadBalanceItem::ptr getAsFair();

    protected:
        virtual void initNolock() override;

    private:
        int32_t getIdx(uint64_t v = -1);

    protected:
        std::vector<LoadBalanceItem::ptr> m_items;

    private:
        std::vector<int64_t> m_weights;
    };


    class SDLoadBalance {
    public:
        typedef std::shared_ptr<SDLoadBalance> ptr;
        typedef std::function<SocketStream::ptr(ServiceItemInfo::ptr)> stream_callback;
        typedef rare::RWMutex RWMutexType;

        SDLoadBalance(IServiceDiscovery::ptr sd);
        virtual ~SDLoadBalance() {
        }

        virtual void start();
        virtual void stop();

        stream_callback getCb() const {
            return m_cb;
        }
        void setCb(stream_callback v) {
            m_cb = v;
        }

        LoadBalance::ptr get(const std::string& domain, const std::string& service, bool auto_create = false);

        void initConf(const std::unordered_map<std::string, std::unordered_map<std::string, std::string> >& confs);

        std::string statusString();

    private:
        void onServiceChange(const std::string& domain, const std::string& service,
                             const std::unordered_map<uint64_t, ServiceItemInfo::ptr>& old_value,
                             const std::unordered_map<uint64_t, ServiceItemInfo::ptr>& new_value);

        ILoadBalance::Type getType(const std::string& domain, const std::string& service);
        LoadBalance::ptr createLoadBalance(ILoadBalance::Type type);
        LoadBalanceItem::ptr createLoadBalanceItem(ILoadBalance::Type type);

    protected:
        RWMutexType m_mutex;
        IServiceDiscovery::ptr m_sd;
        // domain -> [ service -> [ LoadBalance ] ]
        std::unordered_map<std::string, std::unordered_map<std::string, LoadBalance::ptr> > m_datas;
        std::unordered_map<std::string, std::unordered_map<std::string, ILoadBalance::Type> > m_types;
        ILoadBalance::Type m_defaultType = ILoadBalance::FAIR;
        stream_callback m_cb;
    };

}// namespace rare


#endif