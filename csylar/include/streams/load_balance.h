// /*************************************************
//  * 描述: 负载均衡
//  *
//  * File: load_balance.h
//  * Author: Rare
//  * Date: 2026/09/20-18:29
//  * Update:
//  * ************************************************/
// #ifndef __RARE_LOAD_BALANCE_H__
// #define __RARE_LOAD_BALANCE_H__

// #include <stdint.h>

// #include <unordered_map>
// #include <vector>

// #include "logger.h"
// #include "streams/socket_stream.h"
// #include "util.h"

// namespace rare {
//     class HolderStats {
//         friend class HolderStatsSet;

//     public:
//         uint32_t getUsedTime() const {
//             return m_usedTime;
//         }
//         uint32_t getTotal() const {
//             return m_total;
//         }
//         uint32_t getDoing() const {
//             return m_doing;
//         }
//         uint32_t getTimeouts() const {
//             return m_timeouts;
//         }
//         uint32_t getOks() const {
//             return m_oks;
//         }
//         uint32_t getErrs() const {
//             return m_errs;
//         }

//         uint32_t incUsedTime(uint32_t v) {
//             return rare::Atomic::addFetch(m_usedTime, v);
//         }
//         uint32_t incTotal(uint32_t v) {
//             return rare::Atomic::addFetch(m_total, v);
//         }
//         uint32_t incDoing(uint32_t v) {
//             return rare::Atomic::addFetch(m_doing, v);
//         }
//         uint32_t incTimeouts(uint32_t v) {
//             return rare::Atomic::addFetch(m_timeouts, v);
//         }
//         uint32_t incOks(uint32_t v) {
//             return rare::Atomic::addFetch(m_oks, v);
//         }
//         uint32_t incErrs(uint32_t v) {
//             return rare::Atomic::addFetch(m_errs, v);
//         }

//         uint32_t decDoing(uint32_t v) {
//             return rare::Atomic::subFetch(m_doing, v);
//         }
//         void clear();

//         float getWeight(float rate = 1.0f);

//         std::string toString();

//     private:
//         uint32_t m_usedTime = 0;
//         uint32_t m_total = 0;
//         uint32_t m_doing = 0;
//         uint32_t m_timeouts = 0;
//         uint32_t m_oks = 0;
//         uint32_t m_errs = 0;
//     };
//     class HolderStatsSet {
//     public:
//         HolderStatsSet(uint32_t size = 5);
//         HolderStats& get(const uint32_t& now = time(0));
//         float getWeight(const uint32_t& now = time(0));
//         HolderStats getTotal();

//     private:
//         void init(const uint32_t& now);

//     private:
//         uint32_t m_lastUpdateTime = 0;
//         std::vector<HolderStats> m_stats;
//     };

//     class LoadBalanceItem {
//     public:
//         typedef std::shared_ptr<LoadBalanceItem> ptr;
//         virtual ~LoadBalanceItem() = default;
//         SocketStream::ptr getStream() {
//             return m_stream;
//         }
//         void setStream(SocketStream::ptr v) {
//             m_stream = v;
//         }

//         void setId(uint64_t v) {
//             m_id = v;
//         }

//         uint64_t getId() {
//             return m_id;
//         }
//         HolderStats& get(const uint32_t& now = time(0));
//         template<class T>
//         std::shared_ptr<T> getStreamAs() {
//             return std::dynamic_pointer_cast<T>(m_stream);
//         }

//         virtual int32_t getWeight() {
//             return m_weight;
//         }
//         void setWeight(int32_t v) {
//             m_weight = v;
//         }

//         virtual bool isValid();
//         void close();

//         std::string toString();

//     private:
//         uint64_t m_id = 0;
//         SocketStream::ptr m_stream;
//         int32_t m_weight = 0;
//         HolderStatsSet m_stats;
//     };
// }// namespace rare

// #endif