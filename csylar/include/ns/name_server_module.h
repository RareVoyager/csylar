/*************************************************
 * 描述:
 *
 * File: name_server_module.h
 * Author: Rare
 * Date: 2026/12/01-15:58
 * Update:
 * ************************************************/
#ifndef __RARE_NAME_SERVER_MODULE_H__
#define __RARE_NAME_SERVER_MODULE_H__

#include <map>
#include <memory>
#include <set>

#include "module.h"
#include "ns/ns_protocol.h"
#include "proto/ns_protobuf.pb.h"


namespace rare {
    namespace ns {
        class NameServerModule;
        class NSClientInfo {
            friend class NameServerModule;

        public:
            typedef std::shared_ptr<NSClientInfo> ptr;

        private:
            NSNode::ptr m_node;
            std::map<std::string, std::set<uint32_t> > m_domain2cmds;
        };


        class NameServerModule : public RockModule {
        public:
            typedef std::shared_ptr<NameServerModule> ptr;
            NameServerModule();

            virtual bool handleRockRequest(rare::RockRequest::ptr request, rare::RockResponse::ptr response,
                                           rare::RockStream::ptr stream) override;
            virtual bool handleRockNotify(rare::RockNotify::ptr notify, rare::RockStream::ptr stream) override;
            virtual bool onConnect(rare::Stream::ptr stream) override;
            virtual bool onDisconnect(rare::Stream::ptr stream) override;
            virtual std::string statusString() override;

        private:
            bool handleRegister(rare::RockRequest::ptr request, rare::RockResponse::ptr response,
                                rare::RockStream::ptr stream);
            bool handleQuery(rare::RockRequest::ptr request, rare::RockResponse::ptr response,
                             rare::RockStream::ptr stream);
            bool handleTick(rare::RockRequest::ptr request, rare::RockResponse::ptr response,
                            rare::RockStream::ptr stream);

        private:
            NSClientInfo::ptr get(rare::RockStream::ptr rs);
            void set(rare::RockStream::ptr rs, NSClientInfo::ptr info);

            void setQueryDomain(rare::RockStream::ptr rs, const std::set<std::string>& ds);

            void doNotify(std::set<std::string>& domains, std::shared_ptr<NotifyMessage> nty);

            std::set<rare::RockStream::ptr> getStreams(const std::string& domain);

        private:
            NSDomainSet::ptr m_domains;

            rare::RWMutex m_mutex;
            std::map<rare::RockStream::ptr, NSClientInfo::ptr> m_sessions;

            /// sessoin 关注的域名
            std::map<rare::RockStream::ptr, std::set<std::string> > m_queryDomains;
            /// 域名对应关注的session
            std::map<std::string, std::set<rare::RockStream::ptr> > m_domainToSessions;
        };


    }// namespace ns
}// namespace rare

#endif