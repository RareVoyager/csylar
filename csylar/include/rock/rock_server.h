/*************************************************
 * 描述:
 *
 * File: rock_server.h
 * Author: Rare
 * Date: 2026/12/11-11:46
 * Update:
 * ************************************************/
#ifndef __RARE_ROCK_SERVER_H__
#define __RARE_ROCK_SERVER_H__
#include "iomanager.h"
#include "rock/rock_stream.h"
#include "tcp_server.h"

namespace rare {
    class RockServer : public TcpServer {
        typedef std::shared_ptr<RockServer> ptr;
        RockServer(const std::string& type = "rock", rare::IOManager* worker = rare::IOManager::GetThis(),
                   rare::IOManager* io_worker = rare::IOManager::GetThis(),
                   rare::IOManager* accept_worker = rare::IOManager::GetThis());

    protected:
        virtual void handleClient(Socket::ptr client) override;
    };
}// namespace rare

#endif