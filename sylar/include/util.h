/*************************************************
 * 描述：
 *
 * File：util.h
 * Author：Cipher
 * Date：2026/1/2-14:59
 * Update：
 * ************************************************/

#ifndef RARE_UTIL_H
#define RARE_UTIL_H
#include <cstdint>
#include <include/logger/logger.h>
#include <string>
#include <sys/types.h>
#include <vector>

namespace rare
{
    // rare::Logger::ptr g_logger = RARE_LOG_NAME("system");
    // 获取线程Id
    pid_t getThreadPid();

    // TODO: 获取协程Id 使用uncontext实现协程
    uint32_t getFiberId();

    // 获取当前时间字符串
    std::string GetCurrentDateStr();

    /**
	 * @brief: 当程序出现异常条件时，代码是经过哪些函数调用走到这里的
	 */
    void Backtrace(std::vector<std::string>& bt, int size, int skip = 1);

    /**
	 * @brief: 打印调用栈信息
	 */
    std::string BacktraceToString(int size, int skip = 2,
                                  const std::string& prefix = "");
}// namespace rare

#endif//RARE_UTIL_H