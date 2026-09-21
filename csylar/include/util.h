/*************************************************
 * 描述：
 *
 * File：util.h
 * Author：Cipher
 * Date：2026/1/2-14:59
 * Update：
 * ************************************************/

#ifndef __RARE_UTIL_H
#define __RARE_UTIL_H

#include <cxxabi.h>
#include <dirent.h>
#include <execinfo.h>
// Stage 2+: JSON conversion support is disabled for the local stage-1 baseline.
// #include <json/json.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>
#include <yaml-cpp/yaml.h>

#include <cstdint>
#include <string>
#include <typeinfo>
#include <vector>

#include "logger.h"
#include "thread/fiber.h"

namespace rare {
    // rare::Logger::ptr g_logger = RARE_LOG_NAME("system");
    // 获取线程Id
    pid_t GetThreadId();

    // TODO: 获取协程Id 使用uncontext实现协程
    uint32_t GetFiberId();

    // 获取当前时间字符串
    std::string GetCurrentDateStr();

    /**
     * @brief: 当程序出现异常条件时，代码是经过哪些函数调用走到这里的
     */
    void Backtrace(std::vector<std::string>& bt, int size, int skip = 1);

    /**
     * @brief: 打印调用栈信息
     */
    std::string BacktraceToString(int size = 64, int skip = 2, const std::string& prefix = "");

    /**
     * @brief 获取当前时间的毫秒
     */
    uint64_t GetCurrentMS();

    /**
     * @brief 获取当前事件的微妙
     */
    uint64_t GetCurrentUS();


    std::string Time2Str(time_t ts = time(0), const std::string& format = "%Y-%m-%d %H-%M-%S");


    class FSUtil {
    public:
        static void ListAllFile(std::vector<std::string>& files, const std::string& path, const std::string& subfix);
        static bool Unlink(const std::string& filename, bool exist = false);
        static bool IsRunningPidfile(const std::string& pidfile);

        /**
         * @brief 递归创建目录 类似mkdir -p a/b/c
         */
        static bool Mkdir(const std::string& dirname);
    };

    /// @brief todo?
    class StringUtil {
    public:
        /**
         * @brief 将url编码后的字符串还原
         * 例如 name=Rare%20Voyager&message=Hello%21 最终解析成 name=Rare Voyager&message=Hello!
         * @param str 待解析字符串
         * @param space_as_plus 是否把 + 当成空格来解析
         */
        static std::string UrlDecode(const std::string& str, bool space_as_plus = true);
        static std::string Trim(const std::string& str, const std::string& delimit = " \t\r\n");
    };

    // Stage 2+: YAML/JSON conversion helpers.
#if 0
    bool YamlToJson(const YAML::Node& ynode, Json::Value& jnode);
    bool JsonToYaml(const Json::Value& jnode, YAML::Node& ynode);
#endif

    /**
     * @brief 把 C++ 类型名从编译器内部的修饰名还原成可读的类型名。
     */
    template<class T>
    const char* TypeToName() {
        // typeid(T).name 获得编译器内部类型名
        // abi::__cxa_demangle 还原成可读的名字
        static const char* s_name = abi::__cxa_demangle(typeid(T).name(), nullptr, nullptr, nullptr);
        return s_name;
    }

    class Atomic {
    public:
        template<class T, class S = T>
        static T addFetch(volatile T& t, S v = 1) {
            return __sync_add_and_fetch(&t, (T)v);
        }
        template<class T, class S = T>
        static T subFetch(volatile T& t, S v = 1) {
            return __sync_sub_and_fetch(&t, (T)v);
        }

        template<class T, class S>
        static T orFetch(volatile T& t, S v) {
            return __sync_or_and_fetch(&t, (T)v);
        }

        template<class T, class S>
        static T andFetch(volatile T& t, S v) {
            return __sync_and_and_fetch(&t, (T)v);
        }

        template<class T, class S>
        static T xorFetch(volatile T& t, S v) {
            return __sync_xor_and_fetch(&t, (T)v);
        }

        template<class T, class S>
        static T nandFetch(volatile T& t, S v) {
            return __sync_nand_and_fetch(&t, (T)v);
        }

        template<class T, class S>
        static T fetchAdd(volatile T& t, S v = 1) {
            return __sync_fetch_and_add(&t, (T)v);
        }

        template<class T, class S>
        static T fetchSub(volatile T& t, S v = 1) {
            return __sync_fetch_and_sub(&t, (T)v);
        }

        template<class T, class S>
        static T fetchOr(volatile T& t, S v) {
            return __sync_fetch_and_or(&t, (T)v);
        }

        template<class T, class S>
        static T fetchAnd(volatile T& t, S v) {
            return __sync_fetch_and_and(&t, (T)v);
        }

        template<class T, class S>
        static T fetchXor(volatile T& t, S v) {
            return __sync_fetch_and_xor(&t, (T)v);
        }

        template<class T, class S>
        static T fetchNand(volatile T& t, S v) {
            return __sync_fetch_and_nand(&t, (T)v);
        }

        template<class T, class S>
        static T compareAndSwap(volatile T& t, S old_val, S new_val) {
            return __sync_val_compare_and_swap(&t, (T)old_val, (T)new_val);
        }

        template<class T, class S>
        static bool compareAndSwapBool(volatile T& t, S old_val, S new_val) {
            return __sync_bool_compare_and_swap(&t, (T)old_val, (T)new_val);
        }
    };
}// namespace rare

#endif// RARE_UTIL_H
