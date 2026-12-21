/*************************************************
 * 描述:
 *
 * File: cache_status.h
 * Author: Rare
 * Date: 2026/12/10-17:13
 * Update:
 * ************************************************/
#ifndef __RARE_CACHE_STATUS_H__
#define __RARE_CACHE_STATUS_H__


#include <stdint.h>

#include <atomic>
#include <sstream>
#include <string>

namespace rare {
    namespace ds {

        class CacheStatus {
        public:
            CacheStatus() = default;

            CacheStatus(const CacheStatus& o)
                : m_get(o.m_get.load(std::memory_order_relaxed)),
                  m_set(o.m_set.load(std::memory_order_relaxed)),
                  m_del(o.m_del.load(std::memory_order_relaxed)),
                  m_timeout(o.m_timeout.load(std::memory_order_relaxed)),
                  m_prune(o.m_prune.load(std::memory_order_relaxed)),
                  m_hit(o.m_hit.load(std::memory_order_relaxed)) {
            }

            CacheStatus& operator=(const CacheStatus& o) {
                if (this != &o) {
                    m_get.store(o.m_get.load(std::memory_order_relaxed), std::memory_order_relaxed);
                    m_set.store(o.m_set.load(std::memory_order_relaxed), std::memory_order_relaxed);
                    m_del.store(o.m_del.load(std::memory_order_relaxed), std::memory_order_relaxed);
                    m_timeout.store(o.m_timeout.load(std::memory_order_relaxed), std::memory_order_relaxed);
                    m_prune.store(o.m_prune.load(std::memory_order_relaxed), std::memory_order_relaxed);
                    m_hit.store(o.m_hit.load(std::memory_order_relaxed), std::memory_order_relaxed);
                }
                return *this;
            }

            int64_t incGet(int64_t v = 1) {
                return m_get.fetch_add(v, std::memory_order_relaxed) + v;
            }
            int64_t incSet(int64_t v = 1) {
                return m_set.fetch_add(v, std::memory_order_relaxed) + v;
            }
            int64_t incDel(int64_t v = 1) {
                return m_del.fetch_add(v, std::memory_order_relaxed) + v;
            }
            int64_t incTimeout(int64_t v = 1) {
                return m_timeout.fetch_add(v, std::memory_order_relaxed) + v;
            }
            int64_t incPrune(int64_t v = 1) {
                return m_prune.fetch_add(v, std::memory_order_relaxed) + v;
            }
            int64_t incHit(int64_t v = 1) {
                return m_hit.fetch_add(v, std::memory_order_relaxed) + v;
            }

            int64_t decGet(int64_t v = 1) {
                return m_get.fetch_sub(v, std::memory_order_relaxed) - v;
            }
            int64_t decSet(int64_t v = 1) {
                return m_set.fetch_sub(v, std::memory_order_relaxed) - v;
            }
            int64_t decDel(int64_t v = 1) {
                return m_del.fetch_sub(v, std::memory_order_relaxed) - v;
            }
            int64_t decTimeout(int64_t v = 1) {
                return m_timeout.fetch_sub(v, std::memory_order_relaxed) - v;
            }
            int64_t decPrune(int64_t v = 1) {
                return m_prune.fetch_sub(v, std::memory_order_relaxed) - v;
            }
            int64_t decHit(int64_t v = 1) {
                return m_hit.fetch_sub(v, std::memory_order_relaxed) - v;
            }

            int64_t getGet() const {
                return m_get.load(std::memory_order_relaxed);
            }
            int64_t getSet() const {
                return m_set.load(std::memory_order_relaxed);
            }
            int64_t getDel() const {
                return m_del.load(std::memory_order_relaxed);
            }
            int64_t getTimeout() const {
                return m_timeout.load(std::memory_order_relaxed);
            }
            int64_t getPrune() const {
                return m_prune.load(std::memory_order_relaxed);
            }
            int64_t getHit() const {
                return m_hit.load(std::memory_order_relaxed);
            }

            double getHitRate() const {
                int64_t get = m_get.load(std::memory_order_relaxed);
                int64_t hit = m_hit.load(std::memory_order_relaxed);
                return get ? (hit * 1.0 / get) : 0;
            }

            void merge(const CacheStatus& o) {
                int64_t get = o.m_get.load(std::memory_order_relaxed);
                int64_t set = o.m_set.load(std::memory_order_relaxed);
                int64_t del = o.m_del.load(std::memory_order_relaxed);
                int64_t timeout = o.m_timeout.load(std::memory_order_relaxed);
                int64_t prune = o.m_prune.load(std::memory_order_relaxed);
                int64_t hit = o.m_hit.load(std::memory_order_relaxed);

                m_get.fetch_add(get, std::memory_order_relaxed);
                m_set.fetch_add(set, std::memory_order_relaxed);
                m_del.fetch_add(del, std::memory_order_relaxed);
                m_timeout.fetch_add(timeout, std::memory_order_relaxed);
                m_prune.fetch_add(prune, std::memory_order_relaxed);
                m_hit.fetch_add(hit, std::memory_order_relaxed);
            }

            std::string toString() const {
                int64_t get = m_get.load(std::memory_order_relaxed);
                int64_t set = m_set.load(std::memory_order_relaxed);
                int64_t del = m_del.load(std::memory_order_relaxed);
                int64_t prune = m_prune.load(std::memory_order_relaxed);
                int64_t timeout = m_timeout.load(std::memory_order_relaxed);
                int64_t hit = m_hit.load(std::memory_order_relaxed);
                double hit_rate = get ? (hit * 1.0 / get) : 0;

                std::stringstream ss;
                ss << "get=" << get << " set=" << set << " del=" << del << " prune=" << prune
                   << " timeout=" << timeout << " hit=" << hit << " hit_rate=" << (hit_rate * 100.0) << "%";
                return ss.str();
            }

        private:
            std::atomic<int64_t> m_get{0};
            std::atomic<int64_t> m_set{0};
            std::atomic<int64_t> m_del{0};
            std::atomic<int64_t> m_timeout{0};
            std::atomic<int64_t> m_prune{0};
            std::atomic<int64_t> m_hit{0};
        };

    }// namespace ds
}// namespace rare


#endif
