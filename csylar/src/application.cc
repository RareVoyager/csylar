#include "application.h"

namespace rare {
    static auto g_logger = RARE_LOG_NAME("system");

    static ConfigVar<std::string>::ptr g_server_work_path =
            Config::Lookup("server.work_path", std::string("/apps/work/sylar"), "server work path");

    static ConfigVar<std::string>::ptr g_server_pid_file =
            Config::Lookup("server.pid_file", std::string("sylar.pid"), "server pid file");

    static ConfigVar<std::vector<TcpServerConf>>::ptr g_servers_conf =
            Config::Lookup("servers", std::vector<TcpServerConf>(), "http server config");
    // 静态变量初始化
    Application* Application::s_instance = nullptr;
    Application::Application() {
        s_instance = this;
    }

    bool Application::init(int argc, char** argv) {
        m_argc = argc;
        m_argv = argv;
        rare::EnvMgr::GetInstance()->addHelp("s", "start with the triminal");
        rare::EnvMgr::GetInstance()->addHelp("d", "run as daemon");
        rare::EnvMgr::GetInstance()->addHelp("c", "conf path default: ./conf");
        rare::EnvMgr::GetInstance()->addHelp("p", "print help");

        if (!rare::EnvMgr::GetInstance()->init(argc, argv)) {
            rare::EnvMgr::GetInstance()->printHelp();
            return false;
        }

        if (rare::EnvMgr::GetInstance()->has("p")) {
            rare::EnvMgr::GetInstance()->printHelp();
            return false;
        }
        int run_type = 0;

        if (rare::EnvMgr::GetInstance()->has("s")) {
            rare::EnvMgr::GetInstance()->printHelp();
            run_type = 1;
        }
        if (rare::EnvMgr::GetInstance()->has("d")) {
            rare::EnvMgr::GetInstance()->printHelp();
            run_type = 1;
        }
        if (run_type == 0) {
            rare::EnvMgr::GetInstance()->printHelp();
            return false;
        }

        std::string pidfile = g_server_work_path->getValue() + "/" + g_server_pid_file->getValue();
        if (rare::FSUtil::IsRunningPidfile(pidfile)) {
            RARE_LOG_ERROR(g_logger) << "server is running: " << pidfile;
            return false;
        }

        std::string conf_path =
                rare::EnvMgr::GetInstance()->getAbsolutePath(rare::EnvMgr::GetInstance()->get("c", "conf"));
        RARE_LOG_INFO(g_logger) << "load conf path: " << conf_path;
        Config::LoadFromConfDir(conf_path);

        // if (!rare::FSUtil::Mkdir(g_server_work_path->getValue())) {
        //     RARE_LOG_FATAL(g_logger) << "Create work path [" << g_server_work_path->getValue() << " errno = " <<
        //     errno
        //                              << " errstr = " << strerror(errno);
        //     return false;
        // }
        return true;
    }

    bool Application::run() {
        bool is_daemon = rare::EnvMgr::GetInstance()->has("d");
        return start_daemon(m_argc, m_argv,
                            std::bind(&Application::main, this, std::placeholders::_1, std::placeholders::_2),
                            is_daemon);
    }

    int Application::main(int argc, char** argv) {
        std::string pidfile = g_server_work_path->getValue() + "/" + g_server_pid_file->getValue();
        std::ofstream ofs(pidfile);
        if (!ofs) {
            RARE_LOG_ERROR(g_logger) << "open pidfile" << pidfile << "failed";
            return false;
        }
        ofs << getpid();

        rare::IOManager iom(1);
        iom.schedule(std::bind(&Application::run_fiber, this));
        iom.stop();
        return true;
    }
    int Application::run_fiber() {
        auto http_confs = g_servers_conf->getValue();
        for (auto& i: http_confs) {
            RARE_LOG_INFO(g_logger) << LexicalCast<TcpServerConf, std::string>()(i);
            std::vector<Address::ptr> address;
            // a -> std::string
            for (auto& a: i.address) {
                size_t pos = a.find(":");
                if (pos == std::string::npos) {
                    RARE_LOG_ERROR(g_logger) << "invaild address" << a;
                    continue;
                }
                auto addr = rare::Address::LookupAny(a);
                if (addr) {
                    address.push_back(addr);
                    continue;
                }
                std::vector<std::pair<Address::ptr, uint32_t>> result;
                bool rt = Address::GetInterfaceAddresses(result, a.substr(0, pos));
                if (!rt) {
                    RARE_LOG_ERROR(g_logger) << "invalid address" << a;
                    continue;
                }
                for (auto& x: result) {
                    auto ipaddr = std::dynamic_pointer_cast<IPAddress>(x.first);
                    if (ipaddr) {
                        ipaddr->setPort(atoi(a.substr(pos + 1).c_str()));
                    }
                    address.push_back(ipaddr);
                }
            }

            rare::http::HttpServer::ptr server(new rare::http::HttpServer(i.keepalive));
            std::vector<Address::ptr> fails;
            if (!server->bind(address, fails)) {
                for (auto& y: fails) {
                    RARE_LOG_ERROR(g_logger) << "bind address fail" << *y;
                }
                _exit(0);
            }
            server->setName(i.name);
            server->start();
            m_httpservers.push_back(server);
        }
        return 0;
    }
}// namespace rare