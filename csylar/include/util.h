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

#include <arpa/inet.h>
#include <cxxabi.h>
#include <dirent.h>
#include <execinfo.h>
#include <google/protobuf/message.h>
#include <ifaddrs.h>
#include <json/json.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>
#include <yaml-cpp/yaml.h>

#include <cstdint>
#include <sstream>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <vector>

#include "logger.h"
#include "util/hash_util.h"
#include "util/lexical_cast.h"

namespace rare {
    // rare::Logger::ptr g_logger = RARE_LOG_NAME("system");
    /**
     * @brief 获取线程Id
     */
    pid_t GetThreadId();

    /**
     * @brief 获取协程id
     */
    uint32_t GetFiberId();

    /**
     * @brief 获取当前时间字符串
     */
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
     * 改为使用 std::chrono 即使一定要用 POSIX api, 也应该使用 clock_gettime()
     */
    uint64_t GetCurrentMS();

    /**
     * @brief 获取当前事件的微秒
     */
    uint64_t GetCurrentUS();

    /**
     * @brief 字符串转大写
     */
    std::string ToUpper(const std::string& name);

    /**
     * @brief 字符串转小写
     */
    std::string ToLower(const std::string& name);

    /**
     * @brief 时间格式化成字符串
     */
    std::string Time2Str(time_t ts = time(0), const std::string& format = "%Y-%m-%d %H-%M-%S");

    /**
     * @brief 字符串转时间
     */
    time_t Str2Time(const char* str, const char* format = "%Y-%m-%d %H-%M-%S");


    /**
     * @brief 文件操作相关类
     */
    class FSUtil {
    public:
        /**
         * @brief 递归收集普通文件，跳过遍历中遇到的软链接
         * @param[out] files  输出参数，用于存放匹配到的文件完整路径列表
         * @param[in]  path   要扫描的目标目录路径
         * @param[in]  subfix 文件后缀名过滤条件，例如 ".yml" 或 ".so"。
         *                    若传入空字符串 ""，则不进行过滤，收集所有普通文件。
         */
        static void ListAllFile(std::vector<std::string>& files, const std::string& path, const std::string& subfix);

        /**
         * @brief 递归创建目录 类似mkdir -p a/b/c
         */
        static bool Mkdir(const std::string& dirname);

        /**
         * @brief 检测该pid对应的服务进程是否正在存活
         */
        static bool IsRunningPidfile(const std::string& pidfile);

        /**
         * @brief 删除文件 rm -rf
         * @todo 可能其他使用这个方法的地方存在安全隐患
         */
        static bool Rm(const std::string& path);

        /**
         * @brief 按 rename 语义移动文件或目录，允许替换普通文件，失败时保留原目标。
         */
        static bool Mv(const std::string& from, const std::string& to);

        /**
         * @brief 将任意形式的文件路径（相对路径、包含 . 或 ..
         * 的路径、软链接路径等）解析为绝对、规范且无软链接的物理绝对路径
         * @param rpath 传出参数
         */
        static bool Realpath(const std::string& path, std::string& rpath);
        /**
         * @brief 在 to 创建指向 from 的软链接。若 to 已存在（包括悬空链接），返回 false 并保留原路径。
         */
        static bool Symlink(const std::string& from, const std::string& to);

        /**
         * @brief 删除文件或软链接本身，不删除目录。
         * @param filename 要删除的文件路径
         * @param require_exist 为 false 时，路径不存在也视为成功。其他错误均返回 false。
         */
        static bool Unlink(const std::string& filename, bool require_exist = false);

        /**
         * @brief 获取目录名
         */
        static std::string Dirname(const std::string& filename);

        /**
         * @brief 获取文件名
         */
        static std::string Basename(const std::string& filename);

        /**
         * @brief 只读打开文件流
         */
        static bool OpenForRead(std::ifstream& ifs, const std::string& filename, std::ios_base::openmode mode);

        /**
         * @brief 写文件打开文件流
         */
        static bool OpenForWrite(std::ofstream& ofs, const std::string& filename, std::ios_base::openmode mode);
    };

    // 参数缺失或转换失败时不修改 v。
    template<class V, class Map, class K>
    bool CheckGetParamValue(const Map& m, const K& k, V& v) {
        auto it = m.find(k);
        return it != m.end() && rare::try_lexical_cast(it->second, v);
    }

    template<class V, class Map, class K>
    V GetParamValue(const Map& m, const K& k, const V& def = V()) {
        V value{};
        if (rare::CheckGetParamValue(m, k, value)) {
            return value;
        }
        return def;
    }

    /// @brief 类型转换工具类 改为使用string_view + std::from_chars
    class TypeUtil {
    public:
        /**
         * @brief 字符串首字母转换成int8_t
         */
        static int8_t ToChar(const std::string& str);

        /**
         * @brief 转换成64位整数
         */
        static int64_t Atoi(const std::string& str);

        /**
         * @brief 字符串转换成double
         */
        static double Atof(const std::string& str);
        /**
         * @brief 字符串首字母转换成int8_t
         */
        static int8_t ToChar(const char* str);
        /**
         * @brief 转换成64位整数
         */
        static int64_t Atoi(const char* str);
        /**
         * @brief 字符串转换成double
         */
        static double Atof(const char* str);
    };

    /**
     * @brief 作为智能指针的自定义删除器（Deleter），用来阻止智能指针自动释放对象的内存。
     */
    template<class T>
    void nop(T*) {
    }

    template<class T>
    void delete_array(T* v) {
        if (v) {
            delete[] v;
        }
    }

    /**
     * @brief 共享数组
     */
    template<class T>
    class SharedArray {
    public:
        explicit SharedArray(const uint64_t& size = 0, T* p = 0) : m_size(size), m_ptr(p, delete_array<T>) {
        }
        template<class D>
        SharedArray(const uint64_t& size, T* p, D d) : m_size(size),
                                                       m_ptr(p, d){};
        SharedArray(const SharedArray& r) : m_size(r.m_size), m_ptr(r.m_ptr) {
        }

        SharedArray& operator=(const SharedArray& r) {
            m_size = r.m_size;
            m_ptr = r.m_ptr;
            return *this;
        }

        T& operator[](std::ptrdiff_t i) const {
            return m_ptr.get()[i];
        }

        T* get() const {
            return m_ptr.get();
        }

        bool unique() const {
            return m_ptr.use_count() == 1;
        }

        long use_count() const {
            return m_ptr.use_count();
        }

        void swap(SharedArray& b) {
            std::swap(m_size, b.m_size);
            m_ptr.swap(b.m_ptr);
        }

        bool operator!() const {
            return !m_ptr;
        }

        operator bool() const {
            return !!m_ptr;
        }

        uint64_t size() const {
            return m_size;
        }

    private:
        uint64_t m_size;
        std::shared_ptr<T> m_ptr;
    };

    /**
     * @brief 字符串工具
     */
    class StringUtil {
    public:
        static std::string Format(const char* fmt, ...);
        static std::string Formatv(const char* fmt, va_list ap);
        /**
         * @brief 将url编码后的字符串还原
         * 例如 name=Rare%20Voyager&message=Hello%21 最终解析成 name=Rare Voyager&message=Hello!
         * @param str 待解析字符串
         * @param space_as_plus 是否把 + 当成空格来解析
         */
        static std::string UrlDecode(const std::string& str, bool space_as_plus = true);

        /**
         * @brief 编码url字符串
         */
        static std::string UrlEncode(const std::string& str, bool space_as_plus = true);
        /**
         * @brief 去掉首尾字符串
         */
        static std::string Trim(const std::string& str, const std::string& delimit = " \t\r\n");
        static std::string TrimLeft(const std::string& str, const std::string& delimit = " \t\r\n");
        static std::string TrimRight(const std::string& str, const std::string& delimit = " \t\r\n");
        static std::string WStringToString(const std::wstring& ws);
        static std::wstring StringToWString(const std::string& s);
    };

    std::string GetHostName();
    std::string GetIPv4();

    /**
     * @brief yaml转json
     */
    bool YamlToJson(const YAML::Node& ynode, Json::Value& jnode);
    /**
     * @brief json转yaml
     */
    bool JsonToYaml(const Json::Value& jnode, YAML::Node& ynode);

    /**
     * @brief 把 C++ 类型名从编译器内部的修饰名还原成可读的类型名。
     * @todo abi::__cxa_demangle() 返回的内存由malloc分配，通常需要使用free释放。可以用unique_ptr管理
     */
    template<class T>
    const char* TypeToName() {
        // typeid(T).name 获得编译器内部类型名
        // abi::__cxa_demangle 还原成可读的名字
        static const char* s_name = abi::__cxa_demangle(typeid(T).name(), nullptr, nullptr, nullptr);
        return s_name;
    }

    std::string PBToJsonString(const google::protobuf::Message& message);

    /// @brief 将迭代器范围内的元素连接为一个字符串，并在每个元素之间插入指定的分隔符。
    template<class Iter>
    std::string Join(Iter begin, Iter end, const std::string& tag) {
        std::stringstream ss;
        for (Iter it = begin; it != end; ++it) {
            if (it != begin) {
                ss << tag;
            }
            ss << *it;
        }
        return ss.str();
    }

    /// @brief 在已排序的数组中执行二分查找，返回指定值的索引或插入位置。
    /// @return > 0 存在，返回对应的index，< 0 不存在返回 -(index + 1)
    /// @todo 可以用C++20 提供的std::ranges::upper
    template<class T>
    int BinarySearch(const T* arr, int length, const T& v) {
        int m = 0;
        int begin = 0;
        int end = length - 1;
        while (begin <= end) {
            m = (begin + end) / 2;
            if (v < arr[m]) {
                end = m - 1;
            } else if (arr[m] < v) {
                begin = m + 1;
            } else {
                return m;
            }
        }
        return -begin - 1;
    }

    /// @brief 从istream输入流中读取固定长度的数据
    /// @return
    inline bool ReadFixFromStream(std::istream& is, char* data, const uint64_t& size) {
        uint64_t pos = 0;
        while (is && (pos < size)) {
            is.read(data + pos, size - pos);
            pos += is.gcount();
        }
        return pos == size;
    }

    template<class T>
        requires std::is_trivially_copyable_v<T> bool
    ReadFromStream(std::istream& is, T& v) {
        return ReadFixFromStream(is, (char*)&v, sizeof(v));
    }

    template<class T>
        requires std::is_trivially_copyable_v<T> bool
    ReadFromStream(std::istream& is, std::vector<T>& v) {
        return ReadFixFromStream(is, reinterpret_cast<char*>(v.data()), sizeof(T) * v.size());
    }

    template<class T>
        requires std::is_trivially_copyable_v<T> bool
    WriteToStream(std::ostream& os, const T& v) {
        if (!os) {
            return false;
        }
        os.write((const char*)&v, sizeof(T));
        return (bool)os;
    }

    template<class T>
        requires std::is_trivially_copyable_v<T> bool
    WriteToStream(std::ostream& os, const std::vector<T>& v) {
        if (!os) {
            return false;
        }
        os.write((const char*)v.data(), sizeof(T) * v.size());
        return (bool)os;
    }

    /// @brief 速度限制器，控制单位时间内处理的数据量
    class SpeedLimit {
    public:
        typedef std::shared_ptr<SpeedLimit> ptr;
        SpeedLimit(uint32_t speed);
        void add(uint32_t v);

    private:
        /// @brief 每秒允许处理的数据量
        uint32_t m_speed;
        /// @brief 平均每毫秒允许处理多少数据。
        float m_countPerMS;
        /// @brief 累计处理了多少字节
        uint32_t m_curCount;
        /// @brief 当前统计的秒编号，由毫秒时间戳除以 1000 得到
        uint64_t m_curSec;
    };

    bool ReadFixFromStreamWithSpeed(std::istream& is, char* data, const uint64_t& size, const uint64_t& speed = -1);
    bool WriteFixToStreamWithSpeed(std::ostream& os, const char* data, const uint64_t& size,
                                   const uint64_t& speed = -1);

    template<class T>
        requires std::is_trivially_copyable_v<T> bool
    WriteToStreamWithSpeed(std::ostream& os, const T& v, const uint64_t& speed = -1) {
        if (os) {
            return WriteFixToStreamWithSpeed(os, (const char*)&v, sizeof(T), speed);
        }
        return false;
    }

    template<class T>
        requires std::is_trivially_copyable_v<T> bool
    WriteToStreamWithSpeed(std::ostream& os, const std::vector<T>& v, const uint64_t& speed = -1,
                           const uint64_t& min_duration_ms = 10) {
        if (os) {
            return WriteFixToStreamWithSpeed(os, (const char*)v.data(), sizeof(T) * v.size(), speed);
        }
        return false;
    }

    template<class T>
        requires std::is_trivially_copyable_v<T> bool
    ReadFromStreamWithSpeed(std::istream& is, T& v, const uint64_t& speed = -1) {
        if (is) {
            return ReadFixFromStreamWithSpeed(is, (char*)&v, sizeof(v), speed);
        }
        return false;
    }

    template<class T>
        requires std::is_trivially_copyable_v<T> bool
    ReadFromStreamWithSpeed(std::istream& is, std::vector<T>& v, const uint64_t& speed = -1) {
        if (is) {
            return ReadFixFromStreamWithSpeed(is, (char*)v.data(), sizeof(T) * v.size(), speed);
        }
        return false;
    }

    template<class T>
    void Slice(std::vector<std::vector<T>>& dst, const std::vector<T>& src, size_t size) {
        size_t left = src.size();
        size_t pos = 0;
        while (left > size) {
            std::vector<T> tmp;
            tmp.reserve(size);
            for (size_t i = 0; i < size; ++i) {
                tmp.push_back(src[pos + i]);
            }
            pos += size;
            left -= size;
            dst.push_back(tmp);
        }
        if (left > 0) {
            std::vector<T> tmp;
            tmp.reserve(left);
            for (size_t i = 0; i < left; ++i) {
                tmp.push_back(src[pos + i]);
            }
            dst.push_back(tmp);
        }
    }

}// namespace rare

#endif// RARE_UTIL_H
