/*************************************************
 * 描述:
 *
 * File: application.h
 * Author: Rare
 * Date: 2026/09/21-10:32
 * Update:
 * ************************************************/
#ifndef __RARE_APPLICATION_H__
#define __RARE_APPLICATION_H__

#include <vector>

#include "daemon.h"
#include "http/http_server.h"
#include "iomanager.h"
#include "module.h"
#include "rock/rock_stream.h"
#include "streams/service_discovery.h"
#include "tcp_server.h"
namespace rare {
    class Application {
    public:
        Application();

        static Application* GetInstance() {
            return s_instance;
        }

        bool init(int argc, char** argv);
        bool run();

        bool getServer(const std::string& type, std::vector<TcpServer::ptr>& svrs);
        void listAllServer(std::map<std::string, std::vector<TcpServer::ptr>>& servers);

        ZKServiceDiscovery::ptr getServiceDiscovery() const {
            return m_serviceDiscovery;
        }
        RockSDLoadBalance::ptr getRockSDLoadBalance() const {
            return m_rockSDLoadBalance;
        }

    private:
        int main(int argc, char** argv);
        int run_fiber();

    private:
        int m_argc = 0;
        char** m_argv = nullptr;
        // std::vector<rare::http::HttpServer::ptr> m_httpservers;
        std::map<std::string, std::vector<TcpServer::ptr>> m_servers;
        IOManager::ptr m_mainIOManager;
        static Application* s_instance;

        ZKServiceDiscovery::ptr m_serviceDiscovery;
        RockSDLoadBalance::ptr m_rockSDLoadBalance;
    };
}// namespace rare

#endif