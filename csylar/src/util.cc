#include "util.h"

#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <memory>
#include <system_error>

#include "fiber.h"
#include "logger.h"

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
        // struct timespec ts;
        // if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        //     return -1;
        // }
        // return (int64_t)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
        // 底层调用的 clock_gettime()
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now().time_since_epoch())
                .count();
    }

    uint64_t GetCurrentUS() {
        return std::chrono::duration_cast<std::chrono::microseconds>(
                       std::chrono::steady_clock::now().time_since_epoch())
                .count();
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
            free(array);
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
        for (auto& str: bt) {
            ss << str << "\n";
        }
        return ss.str();
    }

    void FSUtil::ListAllFile(std::vector<std::string>& files, const std::string& path, const std::string& subfix) {
        std::error_code ec;
        auto option = std::filesystem::directory_options::skip_permission_denied;
        std::filesystem::recursive_directory_iterator it(path, option, ec), end;
        if (ec) {
            RARE_LOG_ERROR(g_logger) << "The directory does not exist, or you do not have permission to access it."
                                     << "ListAllFile failed path = " << path << "err=" << ec.message();
            return;
        }
        while (it != end) {
            std::error_code status_ec;
            const auto status = it->symlink_status(status_ec);
            if (!status_ec && std::filesystem::is_regular_file(status)) {
                const auto filename = it->path().filename().string();
                if (subfix.empty() || filename.ends_with(subfix)) {
                    files.push_back(it->path().string());
                }
            }
            ec.clear();
            it.increment(ec);
            if (ec) {
                break;
            }
        }
    }

    bool FSUtil::Mkdir(const std::string& dirname) {
        std::error_code ec;
        std::filesystem::create_directories(dirname, ec);
        return !ec;
    }

    bool FSUtil::IsRunningPidfile(const std::string& pidfile) {
        std::error_code ec;
        if (!std::filesystem::exists(pidfile, ec) || ec) {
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

    bool FSUtil::Unlink(const std::string& filename, bool require_exist) {
        // 只删除文件或链接本身，不能像 filesystem::remove 那样删除空目录。
        if (::unlink(filename.c_str()) == 0) {
            return true;
        }
        return !require_exist && errno == ENOENT;
    }

    bool FSUtil::Rm(const std::string& path) {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        return !ec;
    }

    bool FSUtil::Mv(const std::string& from, const std::string& to) {
        // 由 rename 完成替换，避免移动失败时先删掉原目标。
        std::error_code ec;
        std::filesystem::rename(from, to, ec);
        if (ec) {
            RARE_LOG_ERROR(g_logger) << ec.message() << ":" << from;
            return false;
        }
        return true;
    }

    bool FSUtil::Realpath(const std::string& path, std::string& rpath) {
        std::error_code ec;
        auto result = std::filesystem::canonical(path, ec);
        if (ec) {
            return false;
        }
        rpath = result.string();
        return true;
    }

    bool FSUtil::Symlink(const std::string& from, const std::string& to) {
        std::error_code ec;
        std::filesystem::create_symlink(from, to, ec);
        return !ec;
    }

    std::string FSUtil::Dirname(const std::string& filename) {
        auto path = std::filesystem::path(filename).parent_path();
        return path.empty() ? "." : path.string();
    }

    std::string FSUtil::Basename(const std::string& filename) {
        return std::filesystem::path(filename).filename().string();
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
        return str.front();
    }

    int64_t TypeUtil::Atoi(const std::string& str) {
        if (str.empty()) {
            return 0;
        }
        return strtoll(str.c_str(), nullptr, 10);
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
        return strtoll(str, nullptr, 10);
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

    std::string StringUtil::UrlDecode(const std::string& str, bool space_as_plus) {
        std::string out;
        bool modified = false;
        const char* end = str.c_str() + str.length();
        for (const char* c = str.c_str(); c < end; ++c) {
            // 如果把 + 当成空格来解析
            if (*c == '+' && space_as_plus) {
                if (!modified) {
                    modified = true;
                    out.append(str.c_str(), c - str.c_str());
                }
                out.append(1, ' ');
                // 如果是 % 并且 往后两个字符没有到头 并且往后两个都是数字字符
            } else if (*c == '%' && (c + 2) < end && isxdigit((unsigned char)*(c + 1)) &&
                       isxdigit((unsigned char)*(c + 2))) {
                if (!modified) {
                    modified = true;
                    out.append(str.c_str(), c - str.c_str());
                }
                out.append(1,
                           (char)(xdigit_chars[(unsigned char)*(c + 1)] << 4 | xdigit_chars[(unsigned char)*(c + 2)]));
                c += 2;
            } else if (modified) {
                out.append(1, *c);
            }
        }
        return modified ? out : str;
    }

    // 判断是否是合法url字符
#define CHAR_IS_UNRESERVED(c) (uri_chars[(unsigned char)(c)])
    std::string StringUtil::UrlEncode(const std::string& str, bool space_as_plus) {
        static const char* hexdigits = "0123456789ABCDEF";
        std::string out;
        bool modified = false;
        const char* end = str.c_str() + str.length();
        for (const char* c = str.c_str(); c < end; ++c) {
            if (!CHAR_IS_UNRESERVED(*c)) {
                if (!modified) {
                    modified = true;
                    out.reserve(str.size() + str.size() / 5 + 4);
                    out.append(str.c_str(), c - str.c_str());
                }
                if (*c == ' ' && space_as_plus) {
                    out.append(1, '+');
                } else {
                    out.append(1, '%');
                    out.append(1, hexdigits[(uint8_t)*c >> 4]);
                    out.append(1, hexdigits[(uint8_t)*c & 0xf]);
                }
            } else if (modified) {
                out.append(1, *c);
            }
        }
        return modified ? out : str;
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
        char host[512] = {0};
        if (gethostname(host, sizeof(host) - 1) != 0) {
            return {};
        }
        return host;
    }

    in_addr_t GetIPv4Inet() {
        struct ifaddrs* ifas = nullptr;
        const in_addr_t localhost = inet_addr("127.0.0.1");
        if (getifaddrs(&ifas)) {
            RARE_LOG_ERROR(g_logger) << "getifaddrs errno=" << errno << " errstr=" << strerror(errno);
            return localhost;
        }
        in_addr_t ipv4 = localhost;
        // 遇到虚拟网卡可能会提前终止
        for (struct ifaddrs* ifa = ifas; ifa; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) {
                continue;
            }
            // strncasecmp() 忽略大小写的前提下，比较前n个字符是否一致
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
        char ipv4[INET_ADDRSTRLEN] = {0};
        auto ia = GetIPv4Inet();

        // 二进制网络格式转换成文本格式
        if (!inet_ntop(AF_INET, &ia, ipv4, INET_ADDRSTRLEN)) {
            return "127.0.0.1";
        }
        return ipv4;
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
            std::this_thread::sleep_for(std::chrono::milliseconds(limitms - usedms));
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
