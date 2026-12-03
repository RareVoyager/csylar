#include "module.h"

#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "address.h"
#include "application.h"
#include "config.h"
#include "env.h"
#include "logger.h"
#include "rock/rock_protocol.h"
#include "rock/rock_stream.h"
#include "util.h"

namespace rare {

    static auto g_logger = RARE_LOG_NAME("system");

    static rare::ConfigVar<std::string>::ptr g_module_path =
            Config::Lookup("module.path", std::string("module"), "module path");
    Module::Module(const std::string& name, const std::string& version, const std::string& filename, uint32_t type)
        : m_name(name),
          m_version(version),
          m_filename(filename),
          m_id(m_name + "/" + version),
          m_type(type) {
    }

    void Module::onBeforeArgsParse(int argc, char** argv) {
    }

    void Module::onAfterArgsParse(int argc, char** argv) {
    }

    bool Module::onLoad() {
        return true;
    }

    bool Module::onUnload() {
        return true;
    }

    bool Module::onConnect(rare::Stream::ptr) {
        return true;
    }

    bool Module::onDisconnect(rare::Stream::ptr) {
        return true;
    }

    bool Module::onServerReady() {
        return true;
    }

    bool Module::onServerUp() {
        return true;
    }

    bool Module::handleRequest(rare::Message::ptr req, rare::Message::ptr rsp, rare::Stream::ptr stream) {
        RARE_LOG_DEBUG(g_logger) << "handleRequest req=" << req->toString() << " rsp=" << rsp->toString()
                                 << " stream=" << stream;
        return true;
    }

    bool Module::handleNotify(rare::Message::ptr notify, rare::Stream::ptr stream) {
        RARE_LOG_DEBUG(g_logger) << "handleNotify notify=" << notify->toString() << "stream" << stream;
        return true;
    }

    std::string Module::statusString() {
        std::stringstream ss;
        ss << "Module name=" << getName() << " version=" << getVersion() << " filename=" << getFilename() << std::endl;
        return ss.str();
    }

    void Module::registerService(const std::string& server_type, const std::string& domain,
                                 const std::string& service) {
        auto sd = Application::GetInstance()->getServiceDiscovery();
        if (!sd) {
            return;
        }
        std::vector<TcpServer::ptr> svrs;
        if (!Application::GetInstance()->getServer(server_type, svrs)) {
            return;
        }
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
                std::string ip_and_port;
                if (str.find("0.0.0.0") == 0) {
                    ip_and_port = rare::GetIPv4() + ":" + std::to_string(addr->getPort());
                } else {
                    ip_and_port = addr->toString();
                }
                sd->registerServer(domain, service, ip_and_port, server_type);
            }
        }
    }

    RockModule::RockModule(const std::string& name, const std::string& version, const std::string& filename)
        : Module(name, version, filename, ROCK) {
    }

    bool RockModule::handleRequest(rare::Message::ptr req, rare::Message::ptr rsp, rare::Stream::ptr stream) {
        auto rock_req = std::dynamic_pointer_cast<rare::RockRequest>(req);
        auto rock_rsp = std::dynamic_pointer_cast<rare::RockResponse>(rsp);
        auto rock_stream = std::dynamic_pointer_cast<rare::RockStream>(stream);
        return handleRockRequest(rock_req, rock_rsp, rock_stream);
    }

    bool RockModule::handleNotify(rare::Message::ptr notify, rare::Stream::ptr stream) {
        auto rock_nty = std::dynamic_pointer_cast<rare::RockNotify>(notify);
        auto rock_stream = std::dynamic_pointer_cast<rare::RockStream>(stream);
        return handleRockNotify(rock_nty, rock_stream);
    }

    ModuleManager::ModuleManager() {
    }

    void ModuleManager::add(Module::ptr m) {
        del(m->getId());
        RWMutexType::WriteLock lock(&m_mutex);
        m_modules[m->getId()] = m;
        m_type2Modules[m->getType()][m->getId()] = m;
    }

    void ModuleManager::del(const std::string& name) {
        RWMutexType::WriteLock lock(&m_mutex);
        Module::ptr module;
        auto it = m_modules.find(name);
        if (it == m_modules.end()) {
            return;
        }
        module = it->second;
        m_modules.erase(it);
        m_type2Modules[module->getType()].erase(module->getId());
        if (m_type2Modules[module->getType()].empty()) {
            m_type2Modules.erase(module->getType());
        }
        lock.unlock();
        module->onUnload();
    }

    void ModuleManager::delAll() {
        RWMutexType::WriteLock lock(&m_mutex);
        auto tmp = m_modules;
        lock.unlock();
        for (auto& i: tmp) {
            del(i.first);
        }
    }

    void ModuleManager::init() {
        auto path = EnvMgr::GetInstance()->getAbsolutePath(g_module_path->getValue());
        std::vector<std::string> files;
        rare::FSUtil::ListAllFile(files, path, ".so");
        std::sort(files.begin(), files.end());
        for (auto& i: files) {
            initModule(i);
        }
    }

    Module::ptr ModuleManager::get(const std::string& name) {
        RWMutexType::WriteLock lock(&m_mutex);
        auto it = m_modules.find(name);
        return it == m_modules.end() ? nullptr : it->second;
    }

    void ModuleManager::onConnect(Stream::ptr stream) {
        std::vector<Module::ptr> ms;
        listAll(ms);
        for (auto& m: ms) {
            m->onConnect(stream);
        }
    }

    void ModuleManager::onDisconnect(Stream::ptr stream) {
        std::vector<Module::ptr> ms;
        listAll(ms);
        for (auto& m: ms) {
            m->onDisconnect(stream);
        }
    }

    void ModuleManager::listAll(std::vector<Module::ptr>& ms) {
        RWMutexType::WriteLock lock(&m_mutex);
        for (auto& i: m_modules) {
            ms.push_back(i.second);
        }
    }

    void ModuleManager::listByType(uint32_t type, std::vector<Module::ptr>& ms) {
        RWMutexType::WriteLock lock(&m_mutex);
        auto it = m_type2Modules.find(type);
        if (it == m_type2Modules.end()) {
            return;
        }
        for (auto& i: it->second) {
            ms.push_back(i.second);
        }
    }

    void ModuleManager::foreach (uint32_t type, std::function<void(Module::ptr)> cb) {
        std::vector<Module::ptr> ms;
        listByType(type, ms);
        for (auto& i: ms) {
            cb(i);
        }
    }

    void ModuleManager::initModule(const std::string& path) {
        // Module::ptr m = Library::GetModule(path);
        // if (m) {
        //     add(m);
        // }
    }
}// namespace rare