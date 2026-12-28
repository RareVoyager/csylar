#include "env.h"

#include <filesystem>
#include <ostream>
#include <system_error>

#include "config.h"
#include "logger.h"
#include "util.h"


namespace rare {
    static auto g_logger = RARE_LOG_NAME("system");
    bool Env::init(int argc, char** argv) {
        if (argc <= 0 || argv == nullptr || argv[0] == nullptr) {
            return false;
        }
        std::error_code ec;
        auto exe_path = std::filesystem::read_symlink("/proc/self/exe", ec);
        if (ec) {
            RARE_LOG_ERROR(g_logger) << "read_symlink /proc/self/exe failed: " << ec.message();
            return false;
        }
        m_exe = exe_path.string();
        m_cwd = exe_path.parent_path().string();
        m_program = argv[0];

        std::string_view now_key;
        // csylar server -c config.yaml -l rngww
        for (int i = 1; i < argc; i++) {
            if (argv[i] == nullptr) {
                continue;
            }

            std::string_view arg(argv[i]);
            if (arg.starts_with('-')) {
                if (arg.size() > 1) {
                    if (!now_key.empty()) {
                        add(std::string(now_key), "");
                    }
                    now_key = arg.substr(1);
                } else {
                    RARE_LOG_ERROR(g_logger) << "invalid arg idx=" << i << " val=" << arg;
                    return false;
                }
            } else {
                if (!now_key.empty()) {
                    add(std::string(now_key), std::string(arg));
                    now_key = {};
                } else {
                    RARE_LOG_ERROR(g_logger) << "invalid arg idx=" << i << " val=" << arg;
                    return false;
                }
            }
        }
        if (!now_key.empty()) {
            add(std::string(now_key), "");
        }
        return true;
    }
    void Env::add(const std::string& key, const std::string& val) {
        RWMutexType::WriteLock lock(&m_mutex);
        m_args[key] = val;
    }
    bool Env::has(const std::string& key) {
        RWMutexType::ReadLock lock(&m_mutex);
        auto it = m_args.find(key);
        return it != m_args.end();
    }

    void Env::del(const std::string& key) {
        RWMutexType::WriteLock lock(&m_mutex);
        m_args.erase(key);
    }
    std::string Env::get(const std::string& key, const std::string& default_value) {
        RWMutexType::ReadLock lock(&m_mutex);
        auto it = m_args.find(key);
        return it == m_args.end() ? default_value : it->second;
    }
    void Env::addHelp(const std::string& key, const std::string& desc) {
        RWMutexType::WriteLock lock(&m_mutex);
        std::erase_if(m_helps, [&key](const auto& item) {
            return item.first == key;
        });
        m_helps.emplace_back(key, desc);
    }
    void Env::removeHelp(const std::string& key) {
        RWMutexType::WriteLock lock(&m_mutex);
        std::erase_if(m_helps, [&key](const auto& item) {
            return item.first == key;
        });
    }
    void Env::printHelp() {
        RWMutexType::ReadLock lock(&m_mutex);
        std::cout << "Usage: " << m_program << " [options]" << std::endl;
        for (auto& i: m_helps) {
            std::cout << std::setw(5) << "-" << i.first << " : " << i.second << std::endl;
        }
    }
    bool Env::setEnv(const std::string& key, const std::string& val) {
        return !setenv(key.c_str(), val.c_str(), 1);
    }
    std::string Env::getEnv(const std::string& key, const std::string& default_value) {
        const char* v = getenv(key.c_str());
        if (v == nullptr) {
            return default_value;
        }
        return v;
    }

    std::string Env::getAbsolutePath(const std::string& path) const {
        if (path.empty()) {
            return "/";
        }
        std::filesystem::path p(path);
        if (p.is_absolute()) {
            return path;
        }
        if (!m_cwd.empty()) {
            /// 重载了 / 运算符，用于路径拼接
            return (std::filesystem::path(m_cwd) / p).string();
        }
        std::error_code ec;
        auto cwd = std::filesystem::current_path(ec);
        return ec ? path : (cwd / p).string();
    }

    std::string Env::getAbsoluteWorkPath(const std::string& path) const {
        if (path.empty()) {
            return "/";
        }
        std::filesystem::path p(path);
        if (p.is_absolute()) {
            return path;
        }
        auto work_path = rare::Config::Lookup<std::string>("server.work_path");
        if (!work_path || work_path->getValue().empty()) {
            return getAbsolutePath(path);
        }
        return (std::filesystem::path(work_path->getValue()) / p).string();
    }

    std::string Env::getConfigPath() {
        return getAbsolutePath(get("c", "conf"));
    }

}// namespace rare