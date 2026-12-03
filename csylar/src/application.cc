#include "application.h"

#include <cstdint>
#include <memory>
#include <vector>

#include "address.h"
#include "db/fox_thread.h"
#include "db/redis.h"
#include "env.h"
#include "http/ws_server.h"
#include "iomanager.h"
#include "module.h"
#include "rock/rock_server.h"
#include "tcp_server.h"
#include "util.h"
#include "worker.h"

namespace rare {
    static auto g_logger = RARE_LOG_NAME("system");

    static ConfigVar<std::string>::ptr g_server_work_path =
            Config::Lookup("server.work_path", std::string("/apps/work/rare"), "server work path");

    static ConfigVar<std::string>::ptr g_server_pid_file =
            Config::Lookup("server.pid_file", std::string("rare.pid"), "server pid file");

    static ConfigVar<std::string>::ptr g_service_discovery_zk =
            rare::Config::Lookup("service_discovery.zk", std::string(""), "service discovery zookeeper");


    static rare::ConfigVar<std::vector<TcpServerConf>>::ptr g_servers_conf =
            rare::Config::Lookup("servers", std::vector<TcpServerConf>(), "http server config");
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

        bool is_print_help = false;
        if (!rare::EnvMgr::GetInstance()->init(argc, argv)) {
            is_print_help = true;
        }

        if (rare::EnvMgr::GetInstance()->has("p")) {
            is_print_help = true;
        }

        std::string conf_path = rare::EnvMgr::GetInstance()->getConfigPath();
        RARE_LOG_INFO(g_logger) << "load conf path:" << conf_path;
        rare::Config::LoadFromConfDir(conf_path);

        ModuleMgr::GetInstance()->init();
        std::vector<Module::ptr> modules;
        ModuleMgr::GetInstance()->listAll(modules);

        for (auto i: modules) {
            i->onBeforeArgsParse(argc, argv);
        }
        if (is_print_help) {
            rare::EnvMgr::GetInstance()->printHelp();
            return false;
        }
        for (auto i: modules) {
            i->onAfterArgsParse(argc, argv);
        }
        modules.clear();
        int run_type = 0;
        if (rare::EnvMgr::GetInstance()->has("s")) {
            run_type = 1;
        }
        if (rare::EnvMgr::GetInstance()->has("d")) {
            run_type = 2;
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


        if (!rare::FSUtil::Mkdir(g_server_work_path->getValue())) {
            RARE_LOG_FATAL(g_logger) << "Create work path [" << g_server_work_path->getValue() << " errno = " << errno
                                     << " errstr = " << strerror(errno);
            return false;
        }
        return true;
    }

    bool Application::run() {
        bool is_daemon = rare::EnvMgr::GetInstance()->has("d");
        return start_daemon(m_argc, m_argv,
                            std::bind(&Application::main, this, std::placeholders::_1, std::placeholders::_2),
                            is_daemon);
    }


    int Application::main(int argc, char** argv) {
        signal(SIGPIPE, SIG_IGN);
        RARE_LOG_INFO(g_logger) << "main";
        // rare::IOManager iom(1);
        // iom.schedule(std::bind(&Application::run_fiber, this));
        // iom.stop();
        // return true;
        std::string conf_path = rare::EnvMgr::GetInstance()->getConfigPath();
        rare::Config::LoadFromConfDir(conf_path, true);
        {
            std::string pidfile = g_server_work_path->getValue() + "/" + g_server_pid_file->getValue();
            std::ofstream ofs(pidfile);
            if (!ofs) {
                RARE_LOG_ERROR(g_logger) << "open pidfile" << pidfile << "failed";
                return false;
            }
            ofs << getpid();
        }
        m_mainIOManager.reset(new rare::IOManager(1, true, "main"));
        m_mainIOManager->schedule(std::bind(&Application::run_fiber, this));
        m_mainIOManager->addTimer(
                2000,
                []() {
                },
                true);

        m_mainIOManager->stop();
        return 0;
    }


    int Application::run_fiber() {
        std::vector<Module::ptr> modules;
        ModuleMgr::GetInstance()->listAll(modules);
        bool has_error = false;

        for (auto& i: modules) {
            if (!i->onLoad()) {
                RARE_LOG_ERROR(g_logger) << "module name=" << i->getName() << " version=" << i->getVersion()
                                         << " filename=" << i->getFilename();
                has_error = true;
            }
        }
        if (has_error) {
            _exit(0);
        }


        rare::WorkerMgr::GetInstance()->init();
        FoxThreadMgr::GetInstance()->init();
        FoxThreadMgr::GetInstance()->start();
        RedisMgr::GetInstance();

        auto http_confs = g_servers_conf->getValue();
        std::vector<TcpServer::ptr> svrs;
        for (auto& i: http_confs) {
            RARE_LOG_INFO(g_logger) << LexicalCast<TcpServerConf, std::string>()(i);
            std::vector<Address::ptr> address;
            // a -> std::string
            for (auto& a: i.address) {
                size_t pos = a.find(":");
                if (pos == std::string::npos) {
                    // RARE_LOG_ERROR(g_logger) << "invaild address" << a;
                    address.push_back(UnixAddress::ptr(new UnixAddress(a)));
                    continue;
                }
                int32_t port = rare::TypeUtil::Atoi(a.substr(pos + 1).c_str());
                auto addr = rare::IPAddress::Create(a.substr(0, pos).c_str(), port);
                if (addr) {
                    address.push_back(addr);
                    continue;
                }
                std::vector<std::pair<Address::ptr, uint32_t>> result;
                if (Address::GetInterfaceAddresses(result, a.substr(0, pos))) {
                    for (auto& x: result) {
                        auto ipaddr = std::dynamic_pointer_cast<IPAddress>(x.first);
                        if (ipaddr) {
                            ipaddr->setPort(port);
                        }
                        address.push_back(ipaddr);
                    }
                    continue;
                }

                auto aaddr = rare::Address::LookupAny(a);
                if (aaddr) {
                    address.push_back(aaddr);
                    continue;
                }
                RARE_LOG_ERROR(g_logger) << "invalid address: " << a;
                _exit(0);
            }

            IOManager* accept_worker = rare::IOManager::GetThis();
            IOManager* io_worker = rare::IOManager::GetThis();
            IOManager* process_worker = rare::IOManager::GetThis();

            if (!i.accept_worker.empty()) {
                accept_worker = rare::WorkerMgr::GetInstance()->getAsIOManager(i.accept_worker).get();
                if (!accept_worker) {
                    RARE_LOG_ERROR(g_logger) << "accept_worker: " << i.accept_worker << " not exists";
                    _exit(0);
                }
            }

            if (!i.io_worker.empty()) {
                io_worker = rare::WorkerMgr::GetInstance()->getAsIOManager(i.io_worker).get();
                if (!io_worker) {
                    RARE_LOG_ERROR(g_logger) << "io_worker: " << i.io_worker << " not exists";
                    _exit(0);
                }
            }
            if (!i.process_worker.empty()) {
                process_worker = WorkerMgr::GetInstance()->getAsIOManager(i.process_worker).get();
                if (!process_worker) {
                    RARE_LOG_ERROR(g_logger) << "process_worker: " << i.process_worker << " not exists";
                    _exit(0);
                }
            }
            TcpServer::ptr server;
            // if (i.type == "http") {
            //     server.reset(new rare::http::HttpServer(i.keepalive, process_worker, io_worker, accept_worker));
            // } else if (i.type == "ws") {
            //     server.reset(new rare::http::WSServer(process_worker, io_worker, accept_worker));
            // } else if (i.type == "rock") {
            //     server.reset(new rare::RockServer("rock", process_worker, io_worker, accept_worker));
            // } else if (i.type == "nameserver") {
            //     server.reset(new rare::RockServer("nameserver", process_worker, io_worker, accept_worker));
            //     ModuleMgr::GetInstance()->add(std::make_shared<rare::ns::NameServerModule>());
            // } else {
            //     RARE_LOG_ERROR(g_logger) << "invalid server type=" << i.type
            //                              << LexicalCast<TcpServerConf, std::string>()(i);
            //     _exit(0);
            // }
            if (!i.name.empty()) {
                server->setName(i.name);
            }
            std::vector<Address::ptr> fails;
            if (!server->bind(address, fails, i.ssl)) {
                for (auto& x: fails) {
                    RARE_LOG_ERROR(g_logger) << "bind address fail:" << *x;
                }
                _exit(0);
            }
            if (i.ssl) {
                if (!server->loadCertificates(i.cert_file, i.key_file)) {
                    RARE_LOG_ERROR(g_logger)
                            << "loadCertificates fail, cert_file=" << i.cert_file << " key_file=" << i.key_file;
                }
            }
            server->setConf(i);
            // server->start();
            m_servers[i.type].push_back(server);
            svrs.push_back(server);
        }

        if (!g_service_discovery_zk->getValue().empty()) {
            m_serviceDiscovery.reset(new ZKServiceDiscovery(g_service_discovery_zk->getValue()));
            // m_rockSDLoadBalance.reset(new RockSDLoadBalance(m_serviceDiscovery));

            std::vector<TcpServer::ptr> svrs;
            if (!getServer("http", svrs)) {
                m_serviceDiscovery->setSelfInfo(rare::GetIPv4() + ":0:" + rare::GetHostName());
            } else {
                std::string ip_and_port;
                for (auto& i: svrs) {
                    auto socks = i->getSocks();
                    for (auto& s: socks) {
                        auto addr = std::dynamic_pointer_cast<IPv4Address>(s->getLocalAddress());
                        if (!addr) {
                            continue;
                        }
                        auto str = addr->toString();
                        if (str.find("127.0.0.1") == 0) {
                            continue;
                        }
                        if (str.find("0.0.0.0") == 0) {
                            ip_and_port = rare::GetIPv4() + ":" + std::to_string(addr->getPort());
                            break;
                        } else {
                            ip_and_port = addr->toString();
                        }
                    }
                    if (!ip_and_port.empty()) {
                        break;
                    }
                }
                m_serviceDiscovery->setSelfInfo(ip_and_port + ":" + rare::GetHostName());
            }
        }

        for (auto& i: modules) {
            i->onServerReady();
        }

        for (auto& i: svrs) {
            i->start();
        }

        if (m_rockSDLoadBalance) {
            m_rockSDLoadBalance->start();
        }

        for (auto& i: modules) {
            i->onServerUp();
        }


        return 0;
    }

    bool Application::getServer(const std::string& type, std::vector<TcpServer::ptr>& svrs) {
        auto it = m_servers.find(type);
        if (it == m_servers.end()) {
            return false;
        }
        svrs = it->second;
        return true;
    }

    void Application::listAllServer(std::map<std::string, std::vector<TcpServer::ptr>>& servers) {
        servers = m_servers;
    }
}// namespace rare