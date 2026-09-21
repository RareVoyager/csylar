#if 0 // Stage 2+: module management is outside the local stage-1 baseline.
/*************************************************
 * 描述:
 *
 * File: module.h
 * Author: Rare
 * Date: 2026/09/20-11:40
 * Update:
 * ************************************************/
#ifndef __RARE_MODULE_H__
#define __RARE_MODULE_H__
#include <memory>

#include "config.h"
#include "library.h"
#include "logger.h"
#include "protocol.h"
#include "streams/stream.h"

namespace rare {
    class Module {
    public:
        enum Type {
            MODULE = 0,
            ROCK = 1,
        };
        typedef std::shared_ptr<Module> ptr;
        Module(const std::string& name, const std::string& version, const std::string& filename,
               uint32_t type = MODULE);

        virtual ~Module() = default;

        virtual void onBeforeArgsParse(int argc, char** argv);
        virtual void onAfterArgsParse(int argc, char** argv);

        virtual bool onLoad();
        virtual bool onUnload();

        virtual bool onConnect(Stream::ptr stream);
        virtual bool onDisconnect(Stream::ptr stream);

        virtual bool onServerReady();
        virtual bool onServerUp();

        virtual bool handleRequest(rare::Message::ptr req, rare::Message::ptr rsp, rare::Stream::ptr stream);
        virtual bool handleNotify(rare::Message::ptr notify, rare::Stream::ptr stream);


        std::string getFilename() {
            return m_filename;
        }
        std::string getName() {
            return m_name;
        }
        std::string getVersion() {
            return m_version;
        }
        void setFilename(const std::string& v) {
            m_filename = v;
        }
        uint32_t getType() {
            return m_type;
        }

        void registerService(const std::string& server_type, const std::string& domain, const std::string& service);

    private:
        std::string m_name;
        std::string m_filename;
        std::string m_version;
        std::string m_id;
        uint32_t m_type;
    };

    class ModuleManager {
    public:
    private:
    };
    typedef rare::Singleton<ModuleManager> ModuleMgr;
}// namespace rare

#endif
#endif // Stage 2+
