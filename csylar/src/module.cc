#if 0 // Stage 2+: module management is outside the local stage-1 baseline.
#include "module.h"

namespace rare {

    static auto g_logger = RARE_LOG_NAME("system");
    Module::Module(const std::string& name, const std::string& version, const std::string& filename, uint32_t type)
        : m_name(name),
          m_version(version),
          m_filename(filename),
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
    bool Module::onConnect(Stream::ptr stream) {
        return true;
    }
    bool Module::onDisconnect(Stream::ptr stream) {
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
        RARE_LOG_DEBUG(g_logger) << "handleNotify nty=" << notify->toString() << " stream=" << stream;
        return true;
    }
    void Module::registerService(const std::string& server_type, const std::string& domain,
                                 const std::string& service) {
        // Todo: Application 类
    }
}// namespace rare
#endif // Stage 2+
