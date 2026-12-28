#include "config.h"

#include <filesystem>
#include <vector>

#include "env.h"
#include "logger.h"
namespace rare {

    static auto g_logger = RARE_LOG_NAME("system");

    ConfigVarBase::ConfigVarBase(std::string const& name, std::string const& description)
        : m_name(name),
          m_description(description) {
        std::transform(m_name.begin(), m_name.end(), m_name.begin(), ::tolower);
    }


    // 由于是static 需要显示的声明

    /**
     * @brief: 从一个 YAML::Node 出发，递归遍历所有子节点，
     * 把每一个节点对应的“完整路径 + 节点对象”收集到一个 list 里。
     * @param prefix
     * @param node
     * @param output
     */
    static void ListAllMember(const std::string& prefix, const YAML::Node& node,
                              std::vector<std::pair<std::string, const YAML::Node>>& output) {
        // 从字符串中查找“第一个不在给定字符集合中的字符 返回该字符的位置（>= 0）没有则抛出异常
        if (prefix.find_first_not_of(regex_str) != std::string::npos) {
            RARE_LOG_ERROR(RARE_LOG_ROOT()) << "Config Invalid name " << prefix;
            return;
        }
        output.emplace_back(prefix, node);
        // 递归将所有 map key:{ k1:v1,k2,v2 ... }配置属性写入到list
        if (node.IsMap()) {
            for (auto it = node.begin(); it != node.end(); ++it) {
                ListAllMember(prefix.empty() ? it->first.Scalar() : prefix + "." + it->first.Scalar(), it->second,
                              output);
            }
        }
    }
    // 调用fromString 方法
    void Config::LoadFromYaml(const YAML::Node& root) {
        std::vector<std::pair<std::string, const YAML::Node>> all_node;
        ListAllMember("", root, all_node);

        for (auto& [_key, _value]: all_node) {
            if (_key.empty()) {
                continue;
            }
            // 字母转换成小写
            std::transform(_key.begin(), _key.end(), _key.begin(), ::tolower);

            ConfigVarBase::ptr var = LookupBase(_key);
            if (var) {
                if (_value.IsScalar()) {
                    // 设置 m_val
                    var->fromString(_value.Scalar());
                } else {
                    var->fromString(YAML::Dump(_value));
                }
            }
        }
    }
    static std::map<std::string, std::filesystem::file_time_type> s_file2modifytime;
    static rare::Mutex s_mutex;

    void Config::LoadFromConfDir(const std::string& path, bool force) {
        std::string absolute_path = rare::EnvMgr::GetInstance()->getAbsolutePath(path);
        std::vector<std::string> files;
        FSUtil::ListAllFile(files, absolute_path, ".yml");
        for (auto& file: files) {
            {
                std::error_code ec;
                auto mtime = std::filesystem::last_write_time(file, ec);
                if (ec) {
                    RARE_LOG_ERROR(g_logger) << "LoadConfFile stat failed file = " << file << "err=" << ec.message();
                    continue;
                }
                {
                    Mutex::Lock lock(&s_mutex);
                    auto it = s_file2modifytime.find(file);
                    if (!force && it != s_file2modifytime.end() && it->second == mtime) {
                        continue;
                    }
                    s_file2modifytime[file] = mtime;
                }
            }
            try {
                YAML::Node root = YAML::LoadFile(file);
                LoadFromYaml(root);
                RARE_LOG_INFO(g_logger) << "LoadConfFile file=" << file << " ok";

            } catch (...) {
                RARE_LOG_INFO(g_logger) << "LoadConfFile file=" << file << " failed";
            }
        }
    }
    ConfigVarBase::ptr Config::LookupBase(const std::string& name) {
        RWMutexType::ReadLock lock(&GetMutex());
        auto it = GetDatas().find(name);
        return it == GetDatas().end() ? nullptr : it->second;
    }
    void Config::Visit(std::function<void(ConfigVarBase::ptr)> cb) {
        RWMutexType::ReadLock lock(&GetMutex());
        ConfigVarMap& m = GetDatas();
        for (auto it = m.begin(); it != m.end(); ++it) {
            cb(it->second);
        }
    }

}// namespace rare
