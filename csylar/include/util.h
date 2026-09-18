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

#include <execinfo.h>
#include <json/json.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>
#include <yaml-cpp/yaml.h>

#include <cstdint>
#include <string>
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
        static bool Unlink(const std::string& filename, bool exist = false);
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

    bool YamlToJson(const YAML::Node& ynode, Json::Value& jnode);
    bool JsonToYaml(const Json::Value& jnode, YAML::Node& ynode);
}// namespace rare

#endif// RARE_UTIL_H