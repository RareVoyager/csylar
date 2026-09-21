#include "util.h"

namespace rare {

    /**
     * @brief ASCII 字符 → 十六进制数值 的查找表
     * 1 -> 1
     * a -> 11
     * B -> 12
     */
    static const char xdigit_chars[256] = {
            0, 0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0, 0, 0, 0, 0, 0,
            0, 10, 11, 12, 13, 14, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 10, 11, 12, 13, 14, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0,  0,  0,  0,  0,  0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    };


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

    std::string Time2Str(time_t ts, const std::string& format) {
        tm tm;
        localtime_r(&ts, &tm);
        char buf[64];
        // 时间格式化
        strftime(buf, sizeof(buf), format.c_str(), &tm);
        return buf;
    }

    // Stage 2+: YAML/JSON conversion helpers.
#if 0
    bool YamlToJson(const YAML::Node& ynode, Json::Value& jnode) {
        try {
            if (ynode.IsScalar()) {
                Json::Value v(ynode.Scalar());
                jnode.swapPayload(v);
                return true;
            }
            if (ynode.IsSequence()) {
                for (size_t i = 0; i < ynode.size(); ++i) {
                    Json::Value v;
                    if (YamlToJson(ynode[i], v)) {
                        jnode.append(v);
                    } else {
                        return false;
                    }
                }
            } else if (ynode.IsMap()) {
                for (auto it = ynode.begin(); it != ynode.end(); ++it) {
                    Json::Value v;
                    if (YamlToJson(it->second, v)) {
                        jnode[it->first.Scalar()] = v;
                    } else {
                        return false;
                    }
                }
            }
        } catch (...) {
            return false;
        }
        return true;
    }

    bool JsonToYaml(const Json::Value& jnode, YAML::Node& ynode) {
        try {
            if (jnode.isArray()) {
                for (int i = 0; i < (int)jnode.size(); ++i) {
                    YAML::Node n;
                    if (JsonToYaml(jnode[i], n)) {
                        ynode.push_back(n);
                    } else {
                        return false;
                    }
                }
            } else if (jnode.isObject()) {
                for (auto it = jnode.begin(); it != jnode.end(); ++it) {
                    YAML::Node n;
                    if (JsonToYaml(*it, n)) {
                        ynode[it.name()] = n;
                    } else {
                        return false;
                    }
                }
            } else {
                ynode = jnode.asString();
            }
        } catch (...) {
            return false;
        }
        return true;
    }

 #endif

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

    void FSUtil::ListAllFile(std::vector<std::string>& files, const std::string& path, const std::string& subfix) {
        if (access(path.c_str(), 0) != 0) {
            return;
        }
        DIR* dir = opendir(path.c_str());
        if (dir == nullptr) {
            return;
        }
        struct dirent* dp = nullptr;
        while ((dp = readdir(dir)) != nullptr) {
            if (dp->d_type == DT_DIR) {
                if (!strcmp(dp->d_name, ".") || !strcmp(dp->d_name, "..")) {
                    continue;
                }
                ListAllFile(files, path + "/" + dp->d_name, subfix);
            } else if (dp->d_type == DT_REG) {
                std::string filename(dp->d_name);
                if (subfix.empty()) {
                    files.push_back(path + "/" + filename);
                } else {
                    if (filename.size() < subfix.size()) {
                        continue;
                    }
                    if (filename.substr(filename.length() - subfix.size()) == subfix) {
                        files.push_back(path + "/" + filename);
                    }
                }
            }
        }
        closedir(dir);
    }

    bool FSUtil::Unlink(const std::string& filename, bool exist) {
        if (!exist && __lstat(filename.c_str())) {
            return true;
        }
        return ::unlink(filename.c_str()) == 0;
    }
    bool FSUtil::IsRunningPidfile(const std::string& pidfile) {
        return false;
    }
    std::string StringUtil::UrlDecode(const std::string& str, bool space_as_plus) {
        std::string* ss = nullptr;
        const char* end = str.c_str() + str.length();
        for (const char* c = str.c_str(); c < end; ++c) {
            if (*c == '+' && space_as_plus) {
                if (!ss) {
                    ss = new std::string;
                    ss->append(str.c_str(), c - str.c_str());
                }
                ss->append(1, ' ');
            } else if (*c == '%' && (c + 2) < end && isdigit(*(c + 1)) && isdigit(*(c + 2))) {
                if (!ss) {
                    ss = new std::string();
                    ss->append(str.c_str(), c - str.c_str());
                }
                ss->append(1, (char)(xdigit_chars[(int)*(c + 1)] << 4 | xdigit_chars[(int)*(c + 2)]));
                c += 2;
            } else if (ss) {
                ss->append(1, *c);
            }
        }
        if (!ss) {
            return str;
        } else {
            std::string rt = *ss;
            delete ss;
            return rt;
        }
    }
    std::string StringUtil::Trim(const std::string& str, const std::string& delimit) {
        auto begin = str.find_first_not_of(delimit);
        if (begin == std::string::npos) {
            return "";
        }
        auto end = str.find_last_not_of(delimit);
        return str.substr(begin, end - begin + 1);
    }
}// namespace rare
