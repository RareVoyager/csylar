/*************************************************
 * 描述:
 *
 * File: env.h
 * Author: Rare
 * Date: 2026/09/20-16:29
 * Update:
 * ************************************************/
#ifndef __RARE_ENV_H__
#define __RARE_ENV_H__

#include <string.h>

#include <iomanip>
#include <iostream>
#include <map>

#include "mutex.h"
#include "singleton.h"

namespace rare {
    class Env {
    public:
        typedef RWMutex RWMutexType;
        bool init(int argc, char** argv);
        void add(const std::string& key, const std::string& val);
        bool has(const std::string& key);
        void del(const std::string& key);
        std::string get(const std::string& key, const std::string& default_value = "");

        void addHelp(const std::string& key, const std::string& desc);
        void removeHelp(const std::string& key);
        void printHelp();

        const std::string& getExe() const {
            return m_exe;
        }
        const std::string& getCwd() const {
            return m_cwd;
        }

        bool setEnv(const std::string& key, const std::string& val);
        std::string getEnv(const std::string& key, const std::string& default_value = "");

        /// @brief 获取绝对路径
        std::string getAbsolutePath(const std::string& path) const;
        /// @brief 获取绝对工作路径
        std::string getAbsoluteWorkPath(const std::string& path) const;
        /// @brief 获取配置路径
        std::string getConfigPath();

    private:
        RWMutexType m_mutex;
        std::map<std::string, std::string> m_args;
        std::vector<std::pair<std::string, std::string>> m_helps;
        std::string m_program;
        /// @brief 可执行程序绝对路径
        std::string m_exe;
        /// @brief 可执行程序所在目录
        std::string m_cwd;
    };

    typedef rare::Singleton<Env> EnvMgr;
}// namespace rare

#endif