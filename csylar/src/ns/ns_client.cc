#include "ns/ns_client.h"

#include <atomic>
#include <cstdint>
#include <memory>

#include "logger.h"
#include "proto/ns_protobuf.pb.h"

namespace rare {
    static auto g_logger = RARE_LOG_NAME("system");
    namespace ns {

        NSClient::NSClient() {
            m_domains.reset(new rare::ns::NSDomainSet);
        }

        NSClient::~NSClient() {
            RARE_LOG_DEBUG(g_logger) << "NSClient::~NSClient";
        }

        const std::set<std::string> NSClient::getQueryDomains() {
            rare::RWMutex::WriteLock lock(&m_mutex);
            return m_queryDomains;
        }

        void NSClient::setQUeryDomains(const std::set<std::string>& v) {
            rare::RWMutex::WriteLock lock(&m_mutex);
            m_queryDomains = v;
            lock.unlock();
            onQueryDomainChange();
        }

        void NSClient::addQueryDomain(const std::string& domain) {
            rare::RWMutex::WriteLock lock(&m_mutex);
            m_queryDomains.insert(domain);
            lock.unlock();
            onQueryDomainChange();
        }

        void NSClient::delQueryDomain(const std::string& domain) {
            rare::RWMutex::WriteLock lock(&m_mutex);
            m_queryDomains.erase(domain);
            lock.unlock();
            onQueryDomainChange();
        }

        bool NSClient::hasQueryDomain(const std::string& domain) {
            rare::RWMutex::WriteLock lock(&m_mutex);
            return m_queryDomains.count(domain) > 0;
        }

        RockResult::ptr NSClient::query() {
        }

        void NSClient::init() {
            auto self = std::dynamic_pointer_cast<NSClient>(shared_from_this());
            setConnectCb(std::bind(&NSClient::onConnect, self, std::placeholders::_1));
            setDisconnectCb(std::bind(&NSClient::onDisconnect, self, std::placeholders::_1));
            setNotifyHandler(std::bind(&NSClient::onNotify, self, std::placeholders::_1, std::placeholders::_2));
        }

        void NSClient::uninit() {
            setConnectCb(nullptr);
            setDisconnectCb(nullptr);
            setNotifyHandler(nullptr);

            if (m_timer) {
                m_timer->cancel();
            }
        }

        void NSClient::onQueryDomainChange() {
        }

        bool NSClient::onConnect(rare::AsyncSocketStream::ptr stream) {
            if (m_timer) {
                m_timer->cancel();
            }
            auto self = std::dynamic_pointer_cast<NSClient>(shared_from_this());
            m_timer = m_iomanager->addTimer(30 * 1000, std::bind(&NSClient::onTimer, self));
            m_iomanager->schedule(std::bind(&NSClient::query, self));
            return true;
        }

        void NSClient::onDisconnect(rare::AsyncSocketStream::ptr stream) {
        }

        bool NSClient::onNotify(rare::RockNotify::ptr nty, rare::RockStream::ptr stream) {
            do {
                if (nty->getNotify() == (uint32_t)NSNotify::NODE_CHANGE) {
                    auto nm = nty->getAsPB<rare::ns::NotifyMessage>();
                    if (!nm) {
                        RARE_LOG_ERROR(g_logger) << "invalid node_change data";
                        break;
                    }
                    for (auto& i: nm->dels()) {
                        if (!hasQueryDomain(i.domain())) {
                            continue;
                        }
                        auto domain = m_domains->get(i.domain());
                        if (!domain) {
                            continue;
                        }
                        int cmd = i.cmd();
                        for (auto& n: i.nodes()) {
                            NSNode::ptr node(new NSNode(n.ip(), n.port(), n.weight()));
                            domain->del(cmd, node->getId());
                        }
                    }
                    for (auto& i: nm->updates()) {
                        if (!hasQueryDomain(i.domain())) {
                            continue;
                        }
                        auto domain = m_domains->get(i.domain(), true);
                        int cmd = i.cmd();
                        for (auto& n: i.nodes()) {
                            NSNode::ptr node(new NSNode(n.ip(), n.port(), n.weight()));
                            if (node->getId() >> 32) {
                                domain->add(cmd, node);
                            } else {
                                RARE_LOG_ERROR(g_logger) << "invalid node: " << node->toString();
                            }
                        }
                    }
                }
            } while (false);
            return true;
        }

        void NSClient::onTimer() {
            rare::RockRequest::ptr req = std::make_shared<RockRequest>();
            req->setSn(m_sn.fetch_add(1, std::memory_order_relaxed) + 1);
            req->setCmd((uint32_t)NSCommand::TICK);
            auto rt = request(req, 1000);
            if (!rt->response) {
                RARE_LOG_ERROR(g_logger) << "tick error result=" << rt->result;
            }
            sleep(1000);
            query();
        }

    }// namespace ns
}// namespace rare