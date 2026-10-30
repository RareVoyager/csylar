#include "http/ws_server.h"

namespace rare {
    namespace http {

        auto g_logger = RARE_LOG_NAME("system");
        WSServer::WSServer(IOManager* worker, IOManager* io_worker, IOManager* accept_worker)
            : TcpServer(worker, io_worker, accept_worker) {
            m_dispatch.reset(new WSServletDispatch);
            m_type = "websocket_server";
        }

        void WSServer::handleClient(Socket::ptr client) {
            RARE_LOG_DEBUG(g_logger) << "handleClient" << *client;
            WSSession::ptr session(new WSSession(client));
            do {
                HttpRequest::ptr header = session->handleShake();
                if (!header) {
                    RARE_LOG_DEBUG(g_logger) << "handleShake error";
                    return;
                }
                WSServlet::ptr servlet = m_dispatch->getWSServlet(header->getPath());
                if (!servlet) {
                    RARE_LOG_DEBUG(g_logger) << "no match WSServlet";
                    return;
                }
                int rt = servlet->onConnect(header, session);
                if (rt) {
                    RARE_LOG_DEBUG(g_logger) << "onConnect return" << rt;
                    return;
                }
                while (true) {
                    auto msg = session->recvMessage();
                    if (!msg) {
                        break;
                    }
                    rt = servlet->handle(header, msg, session);
                    if (rt) {
                        RARE_LOG_DEBUG(g_logger) << "handle return " << rt;
                        break;
                    }
                }
                servlet->onClose(header, session);
            } while (0);
            session->close();
        }
    }// namespace http
}// namespace rare
