/*************************************************
 * 描述:
 *
 * File: ws_server.h
 * Author: Rare
 * Date: 2026/10/30-16:29
 * Update:
 * ************************************************/
#ifndef __RARE_WS_SERVER_H__
#define __RARE_WS_SERVER_H__

#include "http/ws_servlet.h"
#include "http/ws_session.h"
#include "tcp_server.h"

namespace rare {
    namespace http {
        class WSServer : public TcpServer {
        public:
            typedef std::shared_ptr<WSServer> ptr;
            WSServer(IOManager* worker = IOManager::GetThis(), IOManager* io_worker = IOManager::GetThis(),
                     IOManager* accept_worker = IOManager::GetThis());

            WSServletDispatch::ptr getWSServletDispatch() const {
                return m_dispatch;
            }

            void setWSServletDispatch(WSServletDispatch::ptr v) {
                m_dispatch = v;
            }

        protected:
            virtual void handleClient(Socket::ptr client) override;

        protected:
            WSServletDispatch::ptr m_dispatch;
        };
    }// namespace http
}// namespace rare

#endif