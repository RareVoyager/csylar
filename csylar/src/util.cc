#include "util.h"

#include <signal.h>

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

    std::string ToUpper(const std::string& name) {
        std::string rt = name;
        std::transform(rt.begin(), rt.end(), rt.begin(), ::toupper);
        return rt;
    }

    std::string ToLower(const std::string& name) {
        std::string rt = name;
        std::transform(rt.begin(), rt.end(), rt.begin(), ::tolower);
        return rt;
    }

    std::string Time2Str(time_t ts, const std::string& format) {
        tm tm;
        localtime_r(&ts, &tm);
        char buf[64];
        // 时间格式化
        strftime(buf, sizeof(buf), format.c_str(), &tm);
        return buf;
    }

    time_t Str2Time(const char* str, const char* format) {
        struct tm t;
        memset(&t, 0, sizeof(t));
        if (!strptime(str, format, &t)) {
            return 0;
        }
        return mktime(&t);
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

    void FSUtil::ListAllFile(std::vector<std::string>& files, const std::string& path, const std::string& subfix) {
        // 检查调用进程是否可以对指定路径的文件或目录进行某种访问。
        if (access(path.c_str(), 0) != 0) {
            return;
        }
        // 打开目录流
        DIR* dir = opendir(path.c_str());
        if (dir == nullptr) {
            return;
        }
        struct dirent* dp = nullptr;
        // 循环读取目录流中的每一个目录项（文件或子目录）
        while ((dp = readdir(dir)) != nullptr) {
            // 如果当前遍历到的条目是一个子目录
            if (dp->d_type == DT_DIR) {
                // 过滤掉本身和父目录
                if (!strcmp(dp->d_name, ".") || !strcmp(dp->d_name, "..")) {
                    continue;
                }
                // 拼接子目录的完整路径，递归调用自身，继续深入扫描子目录
                ListAllFile(files, path + "/" + dp->d_name, subfix);
            } else if (dp->d_type == DT_REG) {
                // 如果当前遍历到的条目是一个文件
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

    /**
     * @brief 获取 file 对应文件的元信息，并且允许调用者选择是否接收 struct stat 结果。
     * @return 0 文件存在 -1 文件不存在
     */
    static int __lstat(const char* file, struct stat* st = nullptr) {
        // stat 包含文件大小, 权限, 类型, 修改时间等信息
        struct stat lst;
        // lstat 成功返回0，失败返回-1
        int ret = lstat(file, &lst);
        if (st) {
            *st = lst;
        }
        return ret;
    }
    /**
     * @brief 检查路径是否存在，如果存在返回0，否则创建
     * @return 0 路径存在
     * @return -1 路径不存在
     */
    static int __mkdir(const char* dirname) {
        // 检查路径是否存在
        if (access(dirname, F_OK) == 0) {
            return 0;
        }
        return mkdir(dirname, S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH);
    }

    bool FSUtil::Mkdir(const std::string& dirname) {
        // 如果已经存在, 直接返回
        if (__lstat(dirname.c_str()) == 0) {
            return true;
        }
        // 复制一个字符串，并为新字符串动态分配内存。这里path指针需要手动释放
        char* path = strdup(dirname.c_str());
        // 找某个字符第一次出现的位置。+1 是为了兼容绝对路径。例如 /home/user/test
        char* ptr = strchr(path + 1, '/');
        do {
            for (; ptr; *ptr = '/', ptr = strchr(ptr + 1, '/')) {
                // 由于c字符串遇到'\0'就结束, 因此 /a/b/c 变成了 /a\0b/c path就只有a了。每次循环时再将 '\0'
                // 复原成/，实现递归创建
                *ptr = '\0';
                if (__mkdir(path) != 0) {
                    break;
                }
            }
            if (ptr != nullptr) {
                break;
            } else if (__mkdir(path) != 0) {
                break;
            }
            free(path);
            return true;
        } while (0);
        free(path);
        return false;
    }

    bool FSUtil::IsRunningPidfile(const std::string& pidfile) {
        if (__lstat(pidfile.c_str()) != 0) {
            return false;
        }
        std::ifstream ifs(pidfile);
        std::string line;
        if (!ifs || !std::getline(ifs, line)) {
            return false;
        }
        if (line.empty()) {
            return false;
        }
        pid_t pid = atoi(line.c_str());
        if (pid <= 1) {
            return false;
        }
        if (kill(pid, 0) != 0) {
            return false;
        }
        return true;
    }


    bool FSUtil::Unlink(const std::string& filename, bool exist) {
        if (!exist && __lstat(filename.c_str())) {
            return true;
        }
        return ::unlink(filename.c_str()) == 0;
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
