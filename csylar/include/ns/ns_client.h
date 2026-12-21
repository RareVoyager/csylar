/*************************************************
 * 描述:
 *
 * File: ns_client.h
 * Author: Rare
 * Date: 2026/12/01-15:59
 * Update:
 * ************************************************/
#ifndef __RARE_NS_CLIENT_H__
#define __RARE_NS_CLIENT_H__

#include <cstdint>
#include <string>

#include "mutex.h"
#include "ns/ns_protocol.h"
#include "rock/rock_protocol.h"
#include "rock/rock_stream.h"
#include "streams/async_socket_stream.h"


namespace rare {
    namespace ns {
        class NSClient : public RockConnection {
        public:
            typedef std::shared_ptr<NSClient> ptr;
            NSClient();
            ~NSClient();
            const std::set<std::string> getQueryDomains();
            void setQUeryDomains(const std::set<std::string>& v);

            void addQueryDomain(const std::string& domain);
            void delQueryDomain(const std::string& domain);
            bool hasQueryDomain(const std::string& domain);

            RockResult::ptr query();
            void init();
            void uninit();
            NSDomainSet::ptr getDomains() const {
                return m_domains;
            }

        private:
            void onQueryDomainChange();
            bool onConnect(rare::AsyncSocketStream::ptr stream);
            void onDisconnect(rare::AsyncSocketStream::ptr stream);
            bool onNotify(rare::RockNotify::ptr, rare::RockStream::ptr);

            void onTimer();

        private:
            rare::RWMutex m_mutex;
            std::set<std::string> m_queryDomains;
            NSDomainSet::ptr m_domains;
            std::atomic<uint32_t> m_sn{0};
            rare::Timer::ptr m_timer;
        };
    }// namespace ns
}// namespace rare


#endif