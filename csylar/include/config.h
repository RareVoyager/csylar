/*************************************************
 * 描述：配置系统, 遵循约定优于配置的原则
 *
 * File：config.h
 * Author：Cipher
 * Date：2026/1/3-17:30
 * Update：
 * ************************************************/

#ifndef RARE_CONFIG_H
#define RARE_CONFIG_H

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "logger.h"
#include "util.h"
#include "util/lexical_cast.h"

/**
 * 原则: 约定优于配置
 */
namespace rare {
    // 整个程序生命周期只有这一份只读的字面量
    inline constexpr std::string_view regex_str = "abcdefghijklmnopqrstuvwxyz._0123456789";

    template<class F, class T>
    class LexicalCast {
    public:
        /**
         * @brief: 将 F 转换为T
         * @param v
         * @return
         */
        T operator()(const F& v) {
            return rare::lexical_cast<T>(v);
        }
    };

    namespace detail {
        /// @brief 讲yaml节点转为目标类型 T
        template<class T>
        inline T YamlNodeToValue(const YAML::Node& node) {
            if (node.IsScalar()) {
                return LexicalCast<std::string, T>()(node.Scalar());
            }
            if (node.IsNull()) {
                return LexicalCast<std::string, T>()(std::string{});
            }
            return LexicalCast<std::string, T>()(YAML::Dump(node));
        }

        /// @brief 将值转换为YAML::Node
        template<class T>
        inline YAML::Node ValueToYamlNode(const T& val) {
            using RawT = std::remove_cvref_t<T>;
            if constexpr (std::is_same_v<RawT, std::string>) {
                return YAML::Node(val);
            } else if constexpr (std::is_same_v<RawT, int8_t> || std::is_same_v<RawT, uint8_t>) {
                return YAML::Node(static_cast<int>(val));
                // 算数类型
            } else if constexpr (std::is_arithmetic_v<RawT>) {
                return YAML::Node(val);
            } else {
                return YAML::Load(LexicalCast<RawT, std::string>()(val));
            }
        }

        template<class Container>
        inline Container FromYamlSeq(const std::string& v) {
            YAML::Node node = YAML::Load(v);
            Container result;
            if (node.IsNull()) {
                return result;
            }
            if (!node.IsSequence()) {
                throw bad_lexical_cast("YAML node is not a sequence");
            }
            if constexpr (requires { result.reserve(node.size()); }) {
                result.reserve(node.size());
            }

            using ValueType = typename Container::value_type;
            for (size_t i = 0; i < node.size(); ++i) {
                auto val = YamlNodeToValue<ValueType>(node[i]);
                if constexpr (requires { result.emplace_back(std::move(val)); }) {
                    result.emplace_back(std::move(val));
                } else {
                    result.emplace(std::move(val));
                }
            }
            return result;
        }

        template<class Container>
        inline std::string ToYamlSeq(const Container& v) {
            YAML::Node node(YAML::NodeType::Sequence);
            using ValueType = typename Container::value_type;
            for (const auto& elem: v) {
                node.push_back(ValueToYamlNode<ValueType>(elem));
            }
            return YAML::Dump(node);
        }

        template<class MapContainer>
        inline MapContainer FromYamlMap(const std::string& v) {
            YAML::Node node = YAML::Load(v);
            MapContainer result;
            if (node.IsNull()) {
                return result;
            }
            if (!node.IsMap()) {
                throw bad_lexical_cast("YAML node is not a map");
            }
            if constexpr (requires { result.reserve(node.size()); }) {
                result.reserve(node.size());
            }
            using MappedType = typename MapContainer::mapped_type;
            for (auto it = node.begin(); it != node.end(); ++it) {
                result.emplace(it->first.Scalar(), YamlNodeToValue<MappedType>(it->second));
            }
            return result;
        }

        template<class MapContainer>
        inline std::string ToYamlMap(const MapContainer& v) {
            YAML::Node node(YAML::NodeType::Map);
            using MappedType = typename MapContainer::mapped_type;
            for (const auto& [key, val]: v) {
                node[key] = ValueToYamlNode<MappedType>(val);
            }
            return YAML::Dump(node);
        }

        /// @brief 序列/集合容器概念（自动匹配 vector / list / deque / set / unordered_set 等）
        template<class C>
        concept YamlSeqContainer = !
        std::is_same_v<C, std::string> && !std::is_same_v<C, std::string_view> &&
                !requires { typename C::mapped_type; } &&
                requires(C & c, typename C::value_type v) {
                    c.begin();
                    c.end();
                    requires(
                            requires { c.emplace_back(std::move(v)); } || requires { c.emplace(std::move(v)); });
                };

        /// @brief string 键映射容器概念（自动匹配 map / unordered_map 等）
        template<class C>
        concept YamlMapContainer = requires(C& c) {
                                       typename C::key_type;
                                       typename C::mapped_type;
                                       c.begin();
                                       c.end();
                                   } && std::is_same_v<typename C::key_type, std::string>;
    }// namespace detail

    template<detail::YamlSeqContainer Seq>
    class LexicalCast<std::string, Seq> {
    public:
        Seq operator()(const std::string& v) {
            return detail::FromYamlSeq<Seq>(v);
        }
    };

    template<detail::YamlSeqContainer Seq>
    class LexicalCast<Seq, std::string> {
    public:
        std::string operator()(const Seq& v) {
            return detail::ToYamlSeq<Seq>(v);
        }
    };

    template<detail::YamlMapContainer Map>
    class LexicalCast<std::string, Map> {
    public:
        Map operator()(const std::string& v) {
            return detail::FromYamlMap<Map>(v);
        }
    };

    template<detail::YamlMapContainer Map>
    class LexicalCast<Map, std::string> {
    public:
        std::string operator()(const Map& v) {
            return detail::ToYamlMap<Map>(v);
        }
    };


    /**
     * @brief: 配置变量的基类
     */
    class ConfigVarBase {
    public:
        typedef std::shared_ptr<ConfigVarBase> ptr;

        ConfigVarBase(std::string const& name, std::string const& description);

        virtual ~ConfigVarBase() = default;

        const std::string& getName() const {
            return m_name;
        }

        const std::string& getDescription() const {
            return m_description;
        }

        virtual std::string toString() = 0;

        virtual bool fromString(const std::string& val) = 0;

        virtual std::string getTypeName() const = 0;

    private:
        std::string m_name;       // 名字
        std::string m_description;// 描述
    };

    /**
     * @brief: 配置参数模板子类，保存对应类型的参数值，
     * 通过仿函数实现string和T类型之间的相互转化
     * @tparam T
     * 需要类 或 结构体提供
     */
    template<typename T, typename FromStr = LexicalCast<std::string, T>, typename ToStr = LexicalCast<T, std::string>>
    class ConfigVar : public ConfigVarBase {
    public:
        typedef RWMutex RWMutexType;
        typedef std::shared_ptr<ConfigVar> ptr;
        // 回调别名
        typedef std::function<void(const T& old_value, const T& new_value)> on_change_cb;

        ConfigVar(std::string const& name, const T& default_value, std::string const& description = "")
            : ConfigVarBase(name, description),
              m_val(default_value),
              m_nextCbId(0) {
        }

        std::string toString() override {
            try {
                RWMutexType::ReadLock lock(&m_mutex);
                // 模板展开后 return LexicalCast<T, std::string>(m_val);
                return ToStr()(m_val);
            } catch (std::exception& e) {
                RARE_LOG_ERROR(RARE_LOG_ROOT()) << "ConfigVar::toString() exception: " << e.what()
                                                << " convert:" << typeid(m_val).name() << " to string";
            }
            return "";
        }


        bool fromString(const std::string& val) override {
            try {
                // 数据转换成模板类型 T setValue(LexicalCast<std::string,T>(val));
                setValue(FromStr()(val));
                return true;
            } catch (std::exception& e) {
                RARE_LOG_ERROR(RARE_LOG_ROOT()) << "ConfigVar::fromString() exception: " << e.what()
                                                << "convert string to" << typeid(m_val).name();
            }
            return false;
        }

        /**
         * @brief: set val方法 支持热重载。每次触发时会触发所有回调函数。类似观察者模式
         * @param val
         */
        void setValue(const T& val) {
            T old_value;
            std::vector<on_change_cb> callbacks;
            {
                RWMutexType::WriteLock lock(&m_mutex);
                if (m_val == val) {
                    return;
                }
                old_value = m_val;
                m_val = val;
                callbacks.reserve(m_cbs.size());
                for (const auto& [_, callback]: m_cbs) {
                    callbacks.push_back(callback);
                }
            }

            // 回调在释放配置锁后执行，避免回调再次访问配置时死锁。
            for (const auto& callback: callbacks) {
                if (callback) {
                    callback(old_value, val);
                }
            }
        }

        /**
         * @brief: 获取value 方法
         * @return
         */
        T getValue() const {
            RWMutexType::ReadLock lock(&m_mutex);
            return m_val;
        }

        std::string getTypeName() const override {
            return typeid(T).name();
        }

        /**
         * @brief: 添加回调函数。在配置项被修改的时候会生效
         * @param key
         * @param cb
         */
        uint64_t addListener(on_change_cb cb) {
            RWMutexType::WriteLock lock(&m_mutex);
            uint64_t id = ++m_nextCbId;
            m_cbs[id] = std::move(cb);
            return id;
        }

        void delListener(uint64_t key) {
            RWMutexType::WriteLock lock(&m_mutex);
            m_cbs.erase(key);
        }

        on_change_cb getListener(uint64_t key) const {
            RWMutexType::ReadLock lock(&m_mutex);
            auto it = m_cbs.find(key);
            return it == m_cbs.end() ? nullptr : it->second;
        }

        void clearListeners() {
            RWMutexType::WriteLock lock(&m_mutex);
            m_cbs.clear();
        }

    private:
        T m_val;
        /**
         * 回调函数组，根据hash值区分
         */
        std::map<uint64_t, on_change_cb> m_cbs;
        mutable RWMutexType m_mutex;
        uint64_t m_nextCbId;
    };


    /**
     * @brief: ConfigVar的管理类
     */
    class Config {
    public:
        typedef RWMutex RWMutexType;
        typedef std::map<std::string, ConfigVarBase::ptr> ConfigVarMap;

        /**
         * @brief: 有则返回，没有就创建
         * @tparam T 可能是多种类型如int，double，std::string 等类型 ConfigVar
         * 提供了仿函数来实现yaml节点和T的相互转换
         * @param name
         * @param default_value
         * @param description
         * @return
         */
        template<class T>
        static typename ConfigVar<T>::ptr Lookup(const std::string& name, const T& default_value,
                                                 const std::string& description = "") {
            RWMutexType::WriteLock lock(&GetMutex());
            // name只能包含小写字母 + '_' + '.' + 数字的组合
            // GetDatas() 确保了全局唯一
            auto it = GetDatas().find(name);
            if (it != GetDatas().end()) {
                // 智能指针转换，
                auto tmp = std::dynamic_pointer_cast<ConfigVar<T>>(it->second);
                if (!tmp) {
                    RARE_LOG_ERROR(RARE_LOG_ROOT()) << "Lookup name " << name << "exists but type not"
                                                    << typeid(T).name() << "real_type" << it->second->getTypeName();
                    return nullptr;
                }
                RARE_LOG_INFO(RARE_LOG_ROOT()) << "Lookup name " << name << "exists";
                return tmp;
            }

            if (name.find_first_not_of(regex_str) != std::string::npos) {
                RARE_LOG_INFO(RARE_LOG_ROOT()) << "Lookup name invalid " << name;
                throw std::invalid_argument(name);
            }

            auto v = std::make_shared<ConfigVar<T>>(name, default_value, description);
            GetDatas()[name] = v;
            return v;
        }

        /**
         * @brief: 查找
         * @tparam T
         * @param name
         * @return
         */
        template<class T>
        static typename ConfigVar<T>::ptr Lookup(const std::string& name) {
            RWMutexType::ReadLock lock(&GetMutex());
            // name只能包含小写字母 + '_' + '.' + 数字的组合
            auto it = GetDatas().find(name);
            // return it == s_datas.end() ? nullptr : it->second;
            return it == GetDatas().end() ? nullptr : std::dynamic_pointer_cast<ConfigVar<T>>(it->second);
        }

        /**
         * @brief 从yaml节点中加载信息到s_data zhong
         */
        static void LoadFromYaml(const YAML::Node& node);

        /**
         * @brief 加载path路径下的所有配置文件
         */
        static void LoadFromConfDir(const std::string& path, bool force = false);

        /**
         * @brief: 拿到该配置项对应的节点。
         * @param name
         * @return
         */
        static ConfigVarBase::ptr LookupBase(const std::string& name);

        /**
         * @brief 遍历配置模块里面所有配置项
         * @param[in] cb 配置项回调函数
         */
        static void Visit(std::function<void(ConfigVarBase::ptr)> cb);

    private:
        // 保证正确的初始化顺序
        static ConfigVarMap& GetDatas() {
            static ConfigVarMap s_datas;
            return s_datas;
        }

        static RWMutexType& GetMutex() {
            static RWMutexType s_mutex;
            return s_mutex;
        }
    };

}// namespace rare


#endif// RARE_CONFIG_H