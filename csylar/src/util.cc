#include "util.h"
namespace rare {
    // 根据不同的平台选用不同的方法。
    pid_t GetThreadId() {
        return static_cast<pid_t>(::syscall(SYS_gettid));
    }

    uint32_t GetFiberId() {
        return rare::Fiber::GetFiberId();
    }

    std::string GetCurrentDateStr() {
        time_t t = time(0);
        tm tm_time{};
        localtime_r(&t, &tm_time);
        char buf[64] = {0};
        strftime(buf, sizeof(buf), "%Y-%m-%d", &tm_time);
        return std::string(buf);
    }

    uint64_t GetCurrentMS() {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        return tv.tv_sec * 1000ul + tv.tv_usec / 1000;
    }

    uint64_t GetCurrentUS() {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        return tv.tv_sec * 1000 * 1000ul + tv.tv_usec;
    }

    /**
     *
     * @param bt 传出参数
     * @param size 调用栈深度
     * @param skip
     */
    void Backtrace(std::vector<std::string>& bt, int size, int skip) {
        void** array = static_cast<void**>(malloc(size * sizeof(void*)));
        // backtrace 会检查当前线程的调用栈，把每一层栈帧对应的返回地址写入参数一。
        // 第二个参数表示数组最多能容纳多少个地址，返回值表示实际获得了多少层调用记录
        size_t s = ::backtrace(array, size);

        // backtrace() 只能得到地址，
        // backtrace_symbols() 将这些地址转换为方便打印的字符串信息
        char** strings = backtrace_symbols(array, s);

        if (strings == nullptr) {
            RARE_LOG_INFO(RARE_LOG_ROOT()) << "Backtrace allocation failed";
            return;
        }
        // 跳过 Backtrace 和 BacktraceToString
        for (size_t i = skip; i < s; ++i) {
            bt.emplace_back(strings[i]);
        }
        // 释放
        free(array);
        free(strings);
    }

    std::string BacktraceToString(int size, int skip, const std::string& prefix) {
        std::vector<std::string> bt;
        Backtrace(bt, size, skip);
        std::stringstream ss;
        for (auto str: bt) {
            ss << str << "\n";
        }
        return ss.str();
    }


    static int __lstat(const char* file, struct stat* st = nullptr) {
        struct stat lst;
        int ret = lstat(file, &lst);
        if (st) {
            *st = lst;
        }
        return ret;
    }

    bool FSUtil::Unlink(const std::string& filename, bool exist) {
        if (!exist && __lstat(filename.c_str())) {
            return true;
        }
        return ::unlink(filename.c_str()) == 0;
    }
}// namespace rare