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

#include "daemon.h"
#include "http/http_server.h"

namespace rare {
    class Application {
    public:
        Application();

        static Application* GetInstance() {
            return s_instance;
        }

        bool init(int argc, char** argv);
        bool run();

    private:
        int main(int argc, char** argv);
        int run_fiber();

    private:
        int m_argc = 0;
        char** m_argv = nullptr;
        std::vector<rare::http::HttpServer::ptr> m_httpservers;
        static Application* s_instance;
    };
}// namespace rare

#endif