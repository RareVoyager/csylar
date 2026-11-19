#include "util.h"

static auto g_logger = RARE_LOG_ROOT();
namespace rare {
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
     * @brief 判断文件是否存在，并且可以获取 file 对应文件的元信息，并且允许调用者选择是否接收 struct stat 结果。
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
        // 向pid发送0号探测信号，返回值 != 0 说明进程不存在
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

    bool FSUtil::Rm(const std::string& path) {
        struct stat st;
        if (lstat(path.c_str(), &st)) {
            return true;
        }

        if (!(st.st_mode & S_IFDIR)) {
            return Unlink(path);
        }
        DIR* dir = opendir(path.c_str());
        if (!dir) {
            return false;
        }
        bool ret = true;
        struct dirent* dp = nullptr;
        while ((dp = readdir(dir))) {
            // 如果是当前目录或父目录 跳过
            if (!strcmp(dp->d_name, ".") || !strcmp(dp->d_name, "..")) {
                continue;
            }
            std::string dirname = path + "/" + dp->d_name;
            // TODO 可能有隐患
            ret = Rm(dirname);
        }
        closedir(dir);
        // rmdir() 只能删除空目录
        if (::rmdir(path.c_str())) {
            ret = false;
        }
        return ret;
    }

    bool FSUtil::Mv(const std::string& from, const std::string& to) {
        if (!Rm(to)) {
            return false;
        }
        return rename(from.c_str(), to.c_str()) == 0;
    }

    bool FSUtil::Realpath(const std::string& path, std::string& rpath) {
        if (__lstat(path.c_str())) {
            return false;
        }
        char* ptr = ::realpath(path.c_str(), nullptr);
        if (nullptr == ptr) {
            return false;
        }
        std::string(ptr).swap(rpath);
        free(ptr);
        return true;
    }

    bool FSUtil::Symlink(const std::string& from, const std::string& to) {
        if (!Rm(to)) {
            return false;
        }
        return ::symlink(from.c_str(), to.c_str()) == 0;
    }


    std::string FSUtil::Dirname(const std::string& filename) {
        if (filename.empty()) {
            return ".";
        }
        auto pos = filename.rfind('/');
        if (pos == 0) {
            return "/";
        } else if (pos == std::string::npos) {
            return ".";
        } else {
            return filename.substr(0, pos);
        }
    }

    std::string FSUtil::Basename(const std::string& filename) {
        if (filename.empty()) {
            return ".";
        }
        auto pos = filename.rfind('/');
        if (pos == std::string::npos) {
            return filename;
        } else {
            return filename.substr(pos + 1);
        }
    }

    bool FSUtil::OpenForRead(std::ifstream& ifs, const std::string& filename, std::ios_base::openmode mode) {
        ifs.open(filename.c_str(), mode);
        return ifs.is_open();
    }

    bool FSUtil::OpenForWrite(std::ofstream& ofs, const std::string& filename, std::ios_base::openmode mode) {
        ofs.open(filename.c_str(), mode);
        if (!ofs.is_open()) {
            std::string dir = Dirname(filename);
            Mkdir(dir);
            ofs.open(filename, mode);
        }
        return ofs.is_open();
    }

    int8_t TypeUtil::ToChar(const std::string& str) {
        if (str.empty()) {
            return 0;
        }
        return *str.begin();
    }

    int64_t TypeUtil::Atoi(const std::string& str) {
        if (str.empty()) {
            return 0;
        }
        return strtoull(str.c_str(), nullptr, 10);
    }

    double TypeUtil::Atof(const std::string& str) {
        if (str.empty()) {
            return 0.0;
        }
        return atof(str.c_str());
    }

    int8_t TypeUtil::ToChar(const char* str) {
        if (str == nullptr) {
            return 0;
        }
        return str[0];
    }

    int64_t TypeUtil::Atoi(const char* str) {
        if (str == nullptr) {
            return 0;
        }
        return strtoull(str, nullptr, 10);
    }

    double TypeUtil::Atof(const char* str) {
        if (str == nullptr) {
            return 0.0;
        }
        return atof(str);
    }


    std::string StringUtil::Format(const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        auto v = Formatv(fmt, ap);
        va_end(ap);
        return v;
    }

    std::string StringUtil::Formatv(const char* fmt, va_list ap) {
        char* buf = nullptr;
        auto len = vasprintf(&buf, fmt, ap);
        if (len == -1) {
            return "";
        }
        std::string ret(buf, len);
        free(buf);
        return ret;
    }

    // clang-format off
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

    
    // 用于判断一个url/uri 字符是否合法 1是不需要转义 0是需要转义
    static const char uri_chars[256] = {
        /* 0 */
        0, 0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 1, 1, 0,
        1, 1, 1, 1, 1, 1, 1, 1,   1, 1, 0, 0, 0, 1, 0, 0,
        /* 64 */
        0, 1, 1, 1, 1, 1, 1, 1,   1, 1, 1, 1, 1, 1, 1, 1,
        1, 1, 1, 1, 1, 1, 1, 1,   1, 1, 1, 0, 0, 0, 0, 1,
        0, 1, 1, 1, 1, 1, 1, 1,   1, 1, 1, 1, 1, 1, 1, 1,
        1, 1, 1, 1, 1, 1, 1, 1,   1, 1, 1, 0, 0, 0, 1, 0,
        /* 128 */
        0, 0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0, 0,
        /* 192 */
        0, 0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0,   0, 0, 0, 0, 0, 0, 0, 0,
    };
    // clang-format on

#define CHAR_IS_UNRESERVED(c) (uri_chars[(unsigned char)(c)])
    std::string StringUtil::UrlEncode(const std::string& str, bool space_as_plus) {
        static const char* hexdigits = "0123456789ABCDEF";
        std::string* ss = nullptr;
        const char* end = str.c_str() + str.length();
        for (const char* c = str.c_str(); c < end; ++c) {
            if (!CHAR_IS_UNRESERVED(*c)) {
                if (!ss) {
                    ss = new std::string;
                    ss->reserve(str.size() * 1.2);
                    ss->append(str.c_str(), c - str.c_str());
                }
                if (*c == ' ' && space_as_plus) {
                    ss->append(1, '+');
                } else {
                    ss->append(1, '%');
                    ss->append(1, hexdigits[(uint8_t)*c >> 4]);
                    ss->append(1, hexdigits[(uint8_t)*c & 0xf]);
                }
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

    std::string StringUtil::UrlDecode(const std::string& str, bool space_as_plus) {
        std::string* ss = nullptr;
        const char* end = str.c_str() + str.length();
        for (const char* c = str.c_str(); c < end; ++c) {
            // 如果把 + 当成空格来解析
            if (*c == '+' && space_as_plus) {
                if (!ss) {
                    ss = new std::string;
                    ss->append(str.c_str(), c - str.c_str());
                }
                ss->append(1, ' ');
                // 如果是 % 并且 往后两个字符没有到头 并且往后两个都是数字字符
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
        // 找到第一个不属于delimit的位置
        auto begin = str.find_first_not_of(delimit);
        if (begin == std::string::npos) {
            return "";
        }
        // 找到最后一个不属于delimit的位置
        auto end = str.find_last_not_of(delimit);
        return str.substr(begin, end - begin + 1);
    }

    std::string StringUtil::TrimLeft(const std::string& str, const std::string& delimit) {
        auto begin = str.find_first_not_of(delimit);
        if (begin == std::string::npos) {
            return "";
        }
        return str.substr(begin);
    }

    std::string StringUtil::TrimRight(const std::string& str, const std::string& delimit) {
        auto end = str.find_last_not_of(delimit);
        if (end == std::string::npos) {
            return "";
        }
        return str.substr(0, end + 1);
    }

    std::string StringUtil::WStringToString(const std::wstring& ws) {
        std::string str_locale = setlocale(LC_ALL, "");
        const wchar_t* wch_src = ws.c_str();
        size_t n_dest_size = wcstombs(NULL, wch_src, 0) + 1;
        char* ch_dest = new char[n_dest_size];
        memset(ch_dest, 0, n_dest_size);
        wcstombs(ch_dest, wch_src, n_dest_size);
        std::string str_result = ch_dest;
        delete[] ch_dest;
        setlocale(LC_ALL, str_locale.c_str());
        return str_result;
    }

    std::wstring StringUtil::StringToWString(const std::string& s) {
        std::string str_locale = setlocale(LC_ALL, "");
        const char* chSrc = s.c_str();
        size_t n_dest_size = mbstowcs(NULL, chSrc, 0) + 1;
        wchar_t* wch_dest = new wchar_t[n_dest_size];
        wmemset(wch_dest, 0, n_dest_size);
        mbstowcs(wch_dest, chSrc, n_dest_size);
        std::wstring wstr_result = wch_dest;
        delete[] wch_dest;
        setlocale(LC_ALL, str_locale.c_str());
        return wstr_result;
    }
    std::string GetHostName() {
        std::shared_ptr<char> host(new char[512], rare::delete_array<char>);
        memset(host.get(), 0, sizeof(host));
        gethostname(host.get(), 511);
        return host.get();
    }

    // TODO: 可能有问题
    in_addr_t GetIPv4Inet() {
        struct ifaddrs *ifas = nullptr, *ifa = nullptr;
        in_addr_t localhost = inet_addr("127.0.0.1");
        if (getifaddrs(&ifas)) {
            RARE_LOG_ERROR(g_logger) << "getifaddrs errno=" << errno << " errstr=" << strerror(errno);
            return localhost;
        }
        in_addr_t ipv4 = localhost;
        for (ifa = ifas; ifa && ifa->ifa_addr; ifa = ifa->ifa_next) {
            if (ifa->ifa_addr->sa_family != AF_INET) {
                continue;
            }
            if (!strncasecmp(ifa->ifa_name, "lo", 2)) {
                continue;
            }
            ipv4 = ((struct sockaddr_in*)ifa->ifa_addr)->sin_addr.s_addr;
            if (ipv4 == localhost) {
                continue;
            }
        }
        if (ifas != nullptr) {
            freeifaddrs(ifas);
        }
        return ipv4;
    }

    std::string _GetIPv4() {
        std::shared_ptr<char> ipv4(new char[INET_ADDRSTRLEN], rare::delete_array<char>);
        memset(ipv4.get(), 0, sizeof(INET_ADDRSTRLEN));
        auto ia = GetIPv4Inet();
        inet_ntop(AF_INET, &ia, ipv4.get(), INET_ADDRSTRLEN);
        return ipv4.get();
    }
    std::string GetIPv4() {
        static const std::string ip = _GetIPv4();
        return ip;
    }

    bool YamlToJson(const YAML::Node& ynode, Json::Value& jnode) {
        try {
            // 如果当前元素是标量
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

    SpeedLimit::SpeedLimit(uint32_t speed) : m_speed(speed), m_countPerMS(0), m_curCount(0), m_curSec(0) {
        if (speed == 0) {
            m_speed = (uint32_t)-1;
        }
        m_countPerMS = m_speed / 1000.0;
    }

    void SpeedLimit::add(uint32_t v) {
        uint64_t curms = rare::GetCurrentMS();
        if (curms / 1000 != m_curSec) {
            m_curSec = curms / 1000;
            m_curCount = v;
            return;
        }
        m_curCount += v;
        int usedms = curms % 1000;
        int limitms = m_curCount / m_countPerMS;
        if (usedms < limitms) {
            usleep(1000 * (limitms - usedms));
        }
    }

    bool ReadFixFromStreamWithSpeed(std::istream& is, char* data, const uint64_t& size, const uint64_t& speed) {
        SpeedLimit::ptr limit;
        if (dynamic_cast<std::ifstream*>(&is)) {
            limit.reset(new SpeedLimit(speed));
        }
        uint64_t offset = 0;
        uint64_t per = std::max((uint64_t)ceil(speed / 100.0), (uint64_t)1024 * 64);
        while (is && (offset < size)) {
            uint64_t s = size - offset > per ? per : size - offset;
            is.read(data + offset, s);
            offset += is.gcount();
            if (limit) {
                limit->add(is.gcount());
            }
        }
        return offset == size;
    }

    bool WriteFixFromStreamWithSpeed(std::ostream& os, char* data, const uint64_t& size, const uint64_t& speed) {
        SpeedLimit::ptr limit;
        if (dynamic_cast<std::ifstream*>(&os)) {
            limit.reset(new SpeedLimit(speed));
        }
        uint64_t offset = 0;
        uint64_t per = std::max((uint64_t)ceil(speed / 100.0), (uint64_t)1024 * 64);
        while (os && (offset < size)) {
            uint64_t s = size - offset > per ? per : size - offset;
            os.write(data + offset, s);
            offset += s;
            if (limit) {
                limit->add(s);
            }
        }
        return offset == size;
    }


}// namespace rare
