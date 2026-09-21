#include "application.h"

namespace rare {
    static auto g_logger = RARE_LOG_NAME("system");

    static ConfigVar<std::string>::ptr g_server_work_path =
            Config::Lookup("server.work_path", std::string("/apps/work/sylar"), "server work path");

    static ConfigVar<std::string>::ptr g_server_pid_file =
            Config::Lookup("server.pid_file", std::string("sylar.pid"), "server pid file");

    static ConfigVar<std::vector<TcpServerConf> >::ptr g_servers_conf =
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

        if (!sylar::FSUtil::Mkdir(g_server_work_path->getValue())) {
            RARE_LOG_FATAL(g_logger) << "Create work path [" << g_server_work_path->getValue() << " errno = " << errno
                                     << " errstr = " << strerror(errno);
            return false;
        }
        return true;
    }

    bool Application::run() {
        bool is_daemon = rare::EnvMgr::GetInstance()->has("d");
        return start_daemon();
    }

    int Application::main(int argc, char** argv) {
    }
    int Application::run_fiber() {
        return 0;
    }
}// namespace rare