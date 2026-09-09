#include <iostream>

#include "config.h"
#include "logger.h"
#include "yaml-cpp/node/parse.h"
// 定义配置项
rare::ConfigVar<int>::ptr g_int_value_config =
        rare::Config::Lookup("system.port", (int)8080, "system port");

rare::ConfigVar<std::vector<int>>::ptr g_int_vec_config = rare::Config::Lookup(
        "system.int_vec", std::vector<int>{1, 2, 3}, "system vec");

rare::ConfigVar<std::list<int>>::ptr g_int_list_config = rare::Config::Lookup(
        "system.int_list", std::list<int>{1, 2, 3}, "system list");

rare::ConfigVar<std::set<int>>::ptr g_int_set_config = rare::Config::Lookup(
        "system.int_set", std::set<int>{1, 2, 3}, "system list");


rare::ConfigVar<std::string>::ptr g_log_name_config =
        rare::Config::Lookup("log.name", std::string("hello"), "log name");

rare::ConfigVar<std::string>::ptr g_log_level_config =
        rare::Config::Lookup("log.level", std::string("abc"), "system vec");

rare::ConfigVar<std::string>::ptr g_log_level1_config =
        rare::Config::Lookup("log.level1", std::string("abc"), "log level 1");

void test_yaml_load() {
    // 容器遍历宏
#define RARE_XX(g_var, name, prefix)                                       \
    {                                                                      \
        const auto v = g_var->getValue();                                  \
        for (auto& i: v) {                                                 \
            RARE_LOG_INFO(RARE_LOG_ROOT()) << #prefix " " #name ": " << i; \
        }                                                                  \
        RARE_LOG_INFO(RARE_LOG_ROOT())                                     \
                << #prefix " " #name "yaml: " << g_var->toString();        \
    }


#define RARE_XX_V(g_var, name, prefix)                          \
    {                                                           \
        RARE_LOG_INFO(RARE_LOG_ROOT())                          \
                << #prefix " " #name ": " << g_var->getValue(); \
    }

    RARE_XX(g_int_vec_config, "int_vec", "before");
    RARE_XX(g_int_list_config, "int_list", "before");
    RARE_XX(g_int_set_config, "int_set", "before");
    RARE_XX_V(g_int_value_config, "int_value", "before");


    // 2. 加载 YAML 文件
    try {
        YAML::Node root = YAML::LoadFile("../../../test_callback.yaml");
        rare::Config::LoadFromYaml(root);
    } catch (const std::exception& e) {
        RARE_LOG_ERROR(RARE_LOG_ROOT())
                << "Load YAML file failed: " << e.what();
        return;
    }

    RARE_XX(g_int_vec_config, "int_vec", "after");
    RARE_XX(g_int_list_config, "int_list", "after");
    RARE_XX(g_int_set_config, "int_set", "after");
    RARE_XX_V(g_int_value_config, "int_value", "after");

    // g_int_value_config->addListener(1001, [](const int& old_val, const int& new_val){
    // 	RARE_LOG_ERROR(RARE_LOG_ROOT()) << " 端口由" << old_val << "改变为" << new_val;
    // });
}

class Person {
public:
    Person() = default;
    ~Person() = default;

    std::string name;
    int age = 0;
    uint8_t sex = 0;

    std::string toString() {
        std::stringstream ss;
        ss << "[name = " << name << "age = " << age << "sex = " << (int)sex
           << "]";
        return ss.str();
    }

    bool operator==(const Person& oth) const {
        return name == oth.name && age == oth.age && sex == oth.sex;
    }
};

namespace rare {
    template<>
    class LexicalCast<std::string, Person> {
    public:
        Person operator()(const std::string& v) {
            YAML::Node node = YAML::Load(v);
            Person p;
            // 对于对象来说，都是 map
            if (!node.IsMap()) {
                // 如果不是 Map，说明格式不对，返回默认对象或抛出异常
                return p;
            }
            p.name = node["name"].as<std::string>("");
            p.age = node["age"].as<int>(0);
            // 强制转为 int 再转 uint8_t，避免 yaml-cpp 将其视为 char
            p.sex = (uint8_t)node["sex"].as<int>(0);
            return p;
        }
    };

    template<>
    class LexicalCast<Person, std::string> {
    public:
        std::string operator()(const Person& p) {
            YAML::Node node;
            node["name"] = p.name;
            node["age"] = p.age;
            node["sex"] = (int)p.sex;// 转为 int 存储
            std::stringstream ss;
            ss << node;
            return ss.str();
        }
    };
}// namespace rare

/**
 * @brief: 测试自定义类
 */
void test_class() {
    rare::ConfigVar<Person>::ptr g_class_confg =
            rare::Config::Lookup("class.user", Person(), "class name");

    RARE_LOG_INFO(RARE_LOG_ROOT()) << g_class_confg->toString();
    try {
        YAML::Node root = YAML::LoadFile("../../../test.yaml");
        rare::Config::LoadFromYaml(root);
    } catch (const std::exception& e) {
        RARE_LOG_ERROR(RARE_LOG_ROOT())
                << "Load YAML file failed: " << e.what();
        return;
    }
    RARE_LOG_INFO(RARE_LOG_ROOT()) << g_class_confg->toString();
}

rare::ConfigVar<int>::ptr g_system_port =
        rare::Config::Lookup("system.port", 8080, "System Port");

// 定义一个系统名称，默认值 "RareVoyager"
rare::ConfigVar<std::string>::ptr g_system_name = rare::Config::Lookup(
        "system.name", std::string("RareVoyager"), "System Name");


void test_callback_chain() {
    RARE_LOG_INFO(RARE_LOG_ROOT()) << "======= 测试开始 =======";

    // g_system_port->addListener(0x1, [](const int& old_val, const int& new_val) {
    //     RARE_LOG_INFO(RARE_LOG_ROOT())
    //         << "[Callback 1] Port 发生变化! " << old_val << " -> " << new_val;
    // });
    //
    // g_system_port->addListener(0x2, [](const int& old_val, const int& new_val) {
    //     if (new_val < 1024) {
    //         RARE_LOG_WARN(RARE_LOG_ROOT())
    //             << "[Callback 2] 警告: 设置了特权端口 (小于1024): " << new_val;
    //     } else {
    //         RARE_LOG_INFO(RARE_LOG_ROOT())
    //             << "[Callback 2] 端口设置安全。";
    //     }
    // });
    //
    // g_system_name->addListener(0xF, [](const std::string& old_val, const std::string& new_val){
    //     RARE_LOG_INFO(RARE_LOG_ROOT())
    //         << "[Callback Name] 系统名称变更: " << old_val << " -> " << new_val;
    // });

    YAML::Node node = YAML::LoadFile("../../../test_callback.yaml");
    rare::Config::LoadFromYaml(node);

    RARE_LOG_INFO(RARE_LOG_ROOT()) << "--- B. 重复设置端口为 80 ---";
    // 预期：不会有任何回调日志输出，因为 value 没有变
    g_system_port->setValue(80);


    // ==========================================
    // 6. 【清理阶段】删除监听器
    // ==========================================
    RARE_LOG_INFO(RARE_LOG_ROOT()) << "--- D. 删除监听器并再次修改 ---";

    // 删除监听器 1
    g_system_port->delListener(0x1);

    // 再次修改
    // 预期：只有 Callback 2 会响应，Callback 1 已经被移除
    g_system_port->setValue(3306);

    RARE_LOG_INFO(RARE_LOG_ROOT()) << "======= 测试结束 =======";
}
static const std::string regex_s = "abcdefghikjlmnopqrstuvwxyz._0123456789";

static void ListAllMember1(
        const std::string& prefix, const YAML::Node& node,
        std::list<std::pair<std::string, const YAML::Node>>& output) {
    // 从字符串中查找“第一个不在给定字符集合中的字符 返回该字符的位置（>= 0）没有则抛出异常
    if (prefix.find_first_not_of("abcdefghikjlmnopqrstuvwxyz._0123456789") != std::string::npos) {
        RARE_LOG_ERROR(RARE_LOG_ROOT()) << "Config Invalid name " << prefix;
        return;
    }
    output.emplace_front(prefix, node);
    // 递归将所有 map key:{ k1:v1,k2,v2 ... }配置属性写入到list
    if (node.IsMap()) {
        for (auto it = node.begin(); it != node.end(); ++it) {
            ListAllMember1(prefix.empty() ? it->first.Scalar()
                                          : prefix + "." + it->first.Scalar(),
                           it->second, output);
        }
    }
}
void test_config_with_logging() {
    RARE_LOG_INFO(RARE_LOG_ROOT()) << "======= Config 调试开始 =======";

    constexpr uint64_t port_listener = 0x1001;
    constexpr uint64_t name_listener = 0x1002;
    g_system_port->addListener(
            port_listener, [](const int& old_value, const int& new_value) {
                RARE_LOG_INFO(RARE_LOG_ROOT())
                        << "[Callback] system.port: " << old_value << " -> "
                        << new_value;
            });
    g_system_name->addListener(
            name_listener,
            [](const std::string& old_value, const std::string& new_value) {
                RARE_LOG_INFO(RARE_LOG_ROOT())
                        << "[Callback] system.name: " << old_value << " -> "
                        << new_value;
            });

    try {
        YAML::Node node = YAML::LoadFile("../../../test_callback.yaml");
        rare::Config::LoadFromYaml(node);
        RARE_LOG_INFO(RARE_LOG_ROOT())
                << "Loaded config: port=" << g_system_port->getValue()
                << ", name=" << g_system_name->getValue();

        RARE_LOG_INFO(RARE_LOG_ROOT()) << "--- 重复设置 system.port=80 ---";
        g_system_port->setValue(80);

        RARE_LOG_INFO(RARE_LOG_ROOT()) << "--- 修改 system.port=3306 ---";
        g_system_port->setValue(3306);
    } catch (const std::exception& e) {
        RARE_LOG_ERROR(RARE_LOG_ROOT())
                << "Load callback config failed: " << e.what();
    }

    g_system_port->delListener(port_listener);
    g_system_name->delListener(name_listener);
    RARE_LOG_INFO(RARE_LOG_ROOT())
            << "--- 删除监听器后修改 system.port=8080 ---";
    g_system_port->setValue(8080);
    RARE_LOG_INFO(RARE_LOG_ROOT()) << "======= Config 调试结束 =======";
}

int main() {
    test_yaml_load();
    test_class();
    test_config_with_logging();

    // 创建了一个名为my_logger 的 Logger类
    // auto log = RARE_LOG_NAME("my_logger");
    // // 添加一个输出到文件的实例
    // log->addAppender(std::make_shared<rare::FileLogAppender>("log.log"));
    // log->addAppender(std::make_shared<rare::StdoutLogAppender>());
    // log->setFormatter("%d{%Y-%m-%d}%T%t%T%N%T%F%T[%p]%T[%c]%T%f:%m");
    // RARE_LOG_INFO(log) << "hello world!";

    return 0;
}
