#include "rock/rock_server.h"

#include "logger.h"
#include "module.h"
#include "rock/rock_protocol.h"
#include "rock/rock_stream.h"
#include "streams/async_socket_stream.h"
namespace rare {
    static auto g_logger = RARE_LOG_NAME("system");
    RockServer::RockServer(const std::string& type, rare::IOManager* worker, rare::IOManager* io_worker,
                           rare::IOManager* accept_worker)
        : TcpServer(worker, io_worker, accept_worker) {
        m_type = type;
    }

    void RockServer::handleClient(Socket::ptr client) {
        RARE_LOG_DEBUG(g_logger) << "handleCLient" << *client;
        rare::RockSession::ptr session(new rare::RockSession(client));
        session->setWorker(m_worker);
        ModuleMgr::GetInstance()->foreach (Module::ROCK, [session](Module::ptr m) {
            m->onConnect(session);
        });
        session->setDisconnectCb([](AsyncSocketStream::ptr stream) {
            ModuleMgr::GetInstance()->foreach (Module::ROCK, [stream](Module::ptr m) {
                m->onDisconnect(stream);
            });
        });
        session->setRequestHandler(
                [](rare::RockRequest::ptr req, rare::RockResponse::ptr rsp, rare::RockStream::ptr conn) -> bool {
                    bool rt = false;
                    ModuleMgr::GetInstance()->foreach (Module::ROCK, [&rt, req, rsp, conn](Module::ptr m) {
                        if (rt) {
                            return;
                        }
                        rt = m->handleRequest(req, rsp, conn);
                    });
                    return rt;
                });
        session->setNotifyHandler([](rare::RockNotify::ptr nty, rare::RockStream::ptr conn) -> bool {
            RARE_LOG_DEBUG(g_logger) << "handleNty" << nty->toString() << "body=" << nty->getBody();
            bool rt = false;
            ModuleMgr::GetInstance()->foreach (Module::ROCK, [&rt, nty, conn](Module::ptr m) {
                if (rt) {
                    return;
                }
                rt = m->handleNotify(nty, conn);
            });
            return rt;
        });
        session->start();
    }

}// namespace rare