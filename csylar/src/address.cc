#include "address.h"


namespace rare {

    rare::Logger::ptr g_logger = RARE_LOG_NAME("system");
    /**
     * @brief 根据掩码计算前缀长度
     */
    template<class T>
    static T CreateMask(uint32_t bits) {
        return ~((1 << (sizeof(T) * 8 - bits)) - 1);
    }

    /**
     * @brief 整数二进制表示中 1 的个数
     */
    template<class T>
    static uint32_t CountBytes(T value) {
        uint32_t result = 0;
        for (; value; ++result) {
            // 每次都会消掉最低位的1
            value &= value - 1;
        }
        return result;
    }

    // TOOD: 相关的IPv*Address类还没有实现
    Address::ptr Address::Create(const sockaddr* sockaddr, socklen_t addrlen) {
        if (sockaddr == nullptr) {
            return nullptr;
        }

        Address::ptr result = nullptr;
        switch (sockaddr->sa_family) {
        case AF_INET:
            result.reset(new IPv4Address(*(const sockaddr_in*)sockaddr));
            break;
        case AF_INET6:
            result.reset(new IPv6Address(*(const sockaddr_in6*)sockaddr));
            break;
        default:
            result.reset(new UnkownAddress(*sockaddr));
        }
        return result;
    }
    /**
     *
       struct addrinfo {
           int              ai_flags;        // 位掩码，修改默认行为
           int              ai_family;       // 协议簇
           int              ai_socktype;     // socket()的第二个参数
           int              ai_protocol;     // 协议
           socklen_t        ai_addrlen;      // sizeof(ai_addr)
           struct sockaddr  *ai_addr;        // sockaddr指针
           char            *ai_canonname;    // 主机的规范名字
           struct addrinfo   *ai_next;       // 链表的下一个结点
      }
     */
    bool Address::Lookup(std::vector<Address::ptr>& result, const std::string& host, int family, int type,
                         int protocol) {
        // hints: getaddrinfo() 筛选的过滤条件
        // results 是传出参数
        // next 是迭代指针
        addrinfo hints, *results, *next;

        hints.ai_addr = NULL;
        hints.ai_addrlen = 0;
        hints.ai_canonname = NULL;
        hints.ai_family = family;
        hints.ai_flags = 0;
        hints.ai_next = NULL;
        hints.ai_protocol = protocol;
        hints.ai_socktype = type;

        // node 存储的是ip
        std::string node;
        // 端口号起始地址
        const char* service = nullptr;
        // 检查 ipv6address serivce
        // 例如ipv6地址: [2001:db8::1]:8080
        if (!host.empty() && host[0] == '[') {
            // 查找第一个 ] 的位置，返回该指针
            const char* endipv6 = (const char*)memchr(host.c_str() + 1, ']', host.size() - 1);
            // 找到这个指针了
            if (endipv6) {
                if (*(endipv6 + 1) == ':') {

                    service = endipv6 + 2;
                }
                node = host.substr(1, endipv6 - host.c_str() - 1);
            }
        }

        // ipv6没找到, 大概率是ipv4地址
        //  ipv4    ip:port
        if (node.empty()) {
            // 找到第一个 ':'
            service = (const char*)memchr(host.c_str(), ':', host.size());
            if (service) {
                // 后面没有 ':' 了
                if (!memchr(service + 1, ':', host.c_str() + host.size() - service - 1)) {
                    node = host.substr(0, service - host.c_str());
                    ++service;
                }
            }
        }

        // 如果没设置端口号，就将host赋给他
        if (node.empty()) {
            node = host;
        }

        // getaddrinfo: 把主机名和服务名解析成可用于 socket 的地址结构的网络 API
        // 获得地址链表
        int error = getaddrinfo(node.c_str(), service, &hints, &results);
        if (error) {
            RARE_LOG_ERROR(g_logger) << "Address::Lookup getaddress(" << host << ", " << family << ", " << type
                                     << ") error = " << error << ", gai_strerror = " << gai_strerror(error);
            return false;
        }

        // results 指向头节点, 用next遍历
        next = results;
        while (next) {
            result.push_back(Create(next->ai_addr, next->ai_addrlen));
            next = next->ai_next;
        }
        freeaddrinfo(results);
        freeaddrinfo(next);
        return true;
    }


    Address::ptr Address::LookupAny(const std::string& host, int family, int type, int protocol) {
        std::vector<Address::ptr> result;
        if (Address::Lookup(result, host, family, type, protocol)) {
            return result[0];
        }
        return nullptr;
    }
    std::shared_ptr<IPAddress> Address::LookupAnyIPAddress(const std::string& host, int family, int type,
                                                           int protocol) {
        std::vector<Address::ptr> result;
        if (Address::Lookup(result, host, family, type, protocol)) {
            for (auto& i: result) {
                IPAddress::ptr v = std::dynamic_pointer_cast<IPAddress>(i);
                if (v) {
                    return v;
                }
            }
        }
        return nullptr;
    }

    bool Address::GetInterfaceAddresses(std::multimap<std::string, std::pair<Address::ptr, uint32_t>>& result,
                                        int family) {
        // ifaddrs 描述本机网络接口地址信息
        struct ifaddrs *next, *results;
        // getifaddrs() 创建一个链表，链表上的每个节点都是一个struct ifaddrs结构，
        // getifaddrs()返回链表第一个元素的指针。
        // 成功返回0, 失败返回 - 1, 同时errno会被赋允相应错误码。
        if (getifaddrs(&results) != 0) {
            RARE_LOG_ERROR(g_logger) << "Address::GetInterfaceAddress getifaddrs "
                                     << "errno = " << errno << ", strerrno = " << strerror(errno);
            return false;
        }


        try {

            for (next = results; next; next = next->ifa_next) {
                Address::ptr addr;
                uint32_t prefix_len = ~0u;
                if (family != AF_UNSPEC && family != next->ifa_addr->sa_family) {
                    continue;
                }

                switch (next->ifa_addr->sa_family) {
                case AF_INET: {
                    // IPv4
                    addr = Create(next->ifa_addr, sizeof(sockaddr_in));
                    // 掩码地址
                    uint32_t netmask = ((sockaddr_in*)next->ifa_netmask)->sin_addr.s_addr;
                    // 前缀长度, 网络地址的长度
                    prefix_len = CountBytes(netmask);
                    break;
                }
                case AF_INET6: {
                    addr = Create(next->ifa_addr, sizeof(sockaddr_in6));
                    in6_addr& netmask = ((sockaddr_in6*)next->ifa_netmask)->sin6_addr;
                    prefix_len = 0;
                    for (int i = 0; i < 16; ++i) {
                        prefix_len += CountBytes(netmask.s6_addr[i]);
                    }
                    break;
                }
                default:
                    break;
                }

                if (addr) {
                    result.insert(std::make_pair(next->ifa_name, std::make_pair(addr, prefix_len)));
                }
            }


        } catch (...) {
            RARE_LOG_ERROR(g_logger) << "Address::GetInterfaceAddresses exception";
            freeifaddrs(results);
            return false;
        }
        freeifaddrs(results);
        return !result.empty();
    }

    bool Address::GetInterfaceAddresses(std::vector<std::pair<Address::ptr, uint32_t>>& result,
                                        const std::string& iface, int family) {
        if (iface.empty() || iface == "*") {
            if (family == AF_INET || family == AF_UNSPEC) {
                // 0.0.0.0
                result.push_back(std::make_pair(Address::ptr(new IPv4Address()), 0u));
            }
            if (family == AF_INET6 || family == AF_UNSPEC) {
                result.push_back(std::make_pair(Address::ptr(new IPv6Address()), 0u));
            }
            return true;
        }

        std::multimap<std::string, std::pair<Address::ptr, uint32_t>> results;
        if (!Address::GetInterfaceAddresses(results, family)) {
            return false;
        }

        // equal_range() 用来查找所有等于某个 key 的元素范围, 返回迭代器区间[first,second)
        auto its = results.equal_range(iface);
        for (; its.first != its.second; ++its.first) {
            result.push_back(its.first->second);
        }
        return !result.empty();
    }

    int Address::getFamily() const {
        return getAddr()->sa_family;
    }

    std::string Address::toString() const {
        std::stringstream ss;
        insert(ss);
        return ss.str();
    }

    bool Address::operator<(const Address& rhs) const {
        socklen_t minlen = std::min(getAddrLen(), rhs.getAddrLen());
        // 内存比较方法 __n 代表比较长度
        // < 0 说明第一块内存小
        // > 0 说明第一块内存大
        // == 0 说明相等
        int result = memcmp(getAddr(), rhs.getAddr(), minlen);
        if (result < 0) {
            return true;
        } else if (result > 0) {
            return false;
        } else if (getAddrLen() < rhs.getAddrLen()) {
            return true;
        }
        return false;
    }

    bool Address::operator==(const Address& rhs) const {
        return getAddrLen() == rhs.getAddrLen() && (memcmp(getAddr(), rhs.getAddr(), getAddrLen()) == 0);
    }

    bool Address::operator!=(const Address& rhs) const {
        // 使用重载的 == 然后取反
        return !(*this == rhs);
    }


    IPAddress::ptr IPAddress::Create(const char* address, uint16_t port) {
        struct addrinfo hints, *results;
        memset(&hints, 0, sizeof(hints));

        hints.ai_flags = AI_NUMERICHOST;
        hints.ai_family = AF_UNSPEC;

        int error = getaddrinfo(address, NULL, &hints, &results);

        if (error) {
            RARE_LOG_DEBUG(g_logger) << "IPAddress::Create(" << address << ", " << port << ") error=" << error
                                     << " errno=" << errno << " errstr=" << strerror(errno);
            return nullptr;
        }
        try {
            IPAddress::ptr res = std::dynamic_pointer_cast<IPAddress>(
                    Address::Create(results->ai_addr, (socklen_t)results->ai_addrlen));
            if (res) {
                res->setPort(port);
            }
            freeaddrinfo(results);
            return res;

        } catch (...) {
            freeaddrinfo(results);
            return nullptr;
        }
    }

    IPv4Address::ptr IPv4Address::Create(const char* address, uint16_t port) {
        IPv4Address::ptr rt(new IPv4Address);
        rt->m_addr.sin_port = byteswapOnLittleEndian(port);
        // 将address按照af转换成网络字节序并放入 buf中
        int result = inet_pton(AF_INET, address, &rt->m_addr.sin_addr);
        if (result <= 0) {
            RARE_LOG_DEBUG(g_logger) << "IPv4Address::Create(" << address << "," << port << ") rt=" << result
                                     << " errno=" << errno << " errstr=" << strerror(errno);
            return nullptr;
        }
        return rt;
    }

    IPv4Address::IPv4Address(const sockaddr_in& address) {
        m_addr = address;
    }

    IPv4Address::IPv4Address(uint32_t address, uint16_t port) {
        memset(&m_addr, 0, sizeof(m_addr));
        m_addr.sin_family = AF_INET;
        m_addr.sin_port = byteswapOnLittleEndian(port);
        m_addr.sin_addr.s_addr = byteswapOnLittleEndian(address);
    }

    const sockaddr* IPv4Address::getAddr() const {
        return (sockaddr*)&m_addr;
    }

    sockaddr* IPv4Address::getAddr() {
        return (sockaddr*)&m_addr;
    }

    socklen_t IPv4Address::getAddrLen() const {
        return sizeof(m_addr);
    }

    std::ostream& IPv4Address::insert(std::ostream& os) const {
        uint32_t addr = byteswapOnLittleEndian(m_addr.sin_addr.s_addr);
        // 将看不懂的字节序转换为字符串 最终得到一个 ip:port 的结果
        os << ((addr >> 24) & 0xff) << "." << ((addr >> 16) & 0xff) << "." << ((addr >> 8) & 0xff) << "."
           << (addr & 0xff);
        os << ":" << byteswapOnLittleEndian(m_addr.sin_port);
        return os;
    }

    IPAddress::ptr IPv4Address::broadcastAddress(uint32_t prefix_len) {
        if (prefix_len > 32) {
            return nullptr;
        }
        sockaddr_in baddr(m_addr);
        // CreateMask<>() 生成主机位掩码
        // 假如是prefix_len 是24,当前地址是192.168.2.101 那么最终生成的广播地址是 192.168.2.255/24
        baddr.sin_addr.s_addr |= ~byteswapOnLittleEndian(CreateMask<uint32_t>(prefix_len));
        return IPv4Address::ptr(new IPv4Address(baddr));
    }

    IPAddress::ptr IPv4Address::networkAddress(uint32_t prefix_len) {
        if (prefix_len > 32) {
            return nullptr;
        }
        sockaddr_in baddr(m_addr);
        baddr.sin_addr.s_addr &= byteswapOnLittleEndian(CreateMask<uint32_t>(prefix_len));
        return IPv4Address::ptr(new IPv4Address(baddr));
    }

    // 获取子网掩码
    IPAddress::ptr IPv4Address::subnetMask(uint32_t prefix_len) {
        sockaddr_in subnet;
        memset(&subnet, 0, sizeof(subnet));
        subnet.sin_family = AF_INET;
        subnet.sin_addr.s_addr = byteswapOnLittleEndian(CreateMask<uint32_t>(prefix_len));
        return IPv4Address::ptr(new IPv4Address(subnet));
    }

    uint32_t IPv4Address::getPort() const {
        return byteswapOnLittleEndian(m_addr.sin_port);
    }

    void IPv4Address::setPort(uint16_t v) {
        m_addr.sin_port = byteswapOnLittleEndian(v);
    }


    IPv6Address::ptr IPv6Address::Create(const char* address, uint16_t port) {
        IPv6Address::ptr rt(new IPv6Address);
        rt->m_addr.sin6_port = byteswapOnLittleEndian(port);
        int result = inet_pton(AF_INET6, address, &rt->m_addr.sin6_addr);
        if (result <= 0) {
            RARE_LOG_DEBUG(g_logger) << "IPv6Address::Create(" << address << ", " << port << ") rt=" << result
                                     << " errno=" << errno << " errstr=" << strerror(errno);
            return nullptr;
        }
        return rt;
    }

    IPv6Address::IPv6Address() {
        memset(&m_addr, 0, sizeof(m_addr));
        m_addr.sin6_family = AF_INET6;
    }

    IPv6Address::IPv6Address(const sockaddr_in6& address) {
        m_addr = address;
    }

    IPv6Address::IPv6Address(const uint8_t address[16], uint16_t port) {
        memset(&m_addr, 0, sizeof(m_addr));
        m_addr.sin6_family = AF_INET6;
        m_addr.sin6_port = byteswapOnLittleEndian(port);
        memcpy(&m_addr.sin6_addr.s6_addr, address, 16);
    }

    const sockaddr* IPv6Address::getAddr() const {
        return (sockaddr*)&m_addr;
    }

    sockaddr* IPv6Address::getAddr() {
        return (sockaddr*)&m_addr;
    }

    socklen_t IPv6Address::getAddrLen() const {
        return sizeof(m_addr);
    }

    // 写成[a:b:12::cf]:port 的形式
    std::ostream& IPv6Address::insert(std::ostream& os) const {
        os << "[";
        // s6_addr: 表示 IPv6 地址的 16 个原始字节
        uint16_t* addr = (uint16_t*)m_addr.sin6_addr.s6_addr;
        // 使用 :: 压缩
        bool used_zeros = false;
        for (size_t i = 0; i < 8; ++i) {
            if (addr[i] == 0 && !used_zeros) {
                continue;
            }
            if (i && addr[i - 1] == 0 && !used_zeros) {
                os << ":";
                used_zeros = true;
            }
            if (i) {
                os << ":";
            }
            os << std::hex << (int)byteswapOnLittleEndian(addr[i]) << std::dec;
        }

        if (!used_zeros && addr[7] == 0) {
            os << "::";
        }

        os << "]:" << byteswapOnLittleEndian(m_addr.sin6_port);
        return os;
    }

    IPAddress::ptr IPv6Address::broadcastAddress(uint32_t prefix_len) {
        sockaddr_in6 baddr(m_addr);
        baddr.sin6_addr.s6_addr[prefix_len / 8] |= CreateMask<uint8_t>(prefix_len % 8);
        for (int i = prefix_len / 8 + 1; i < 16; ++i) {
            baddr.sin6_addr.s6_addr[i] = 0xff;
        }
        return IPv6Address::ptr(new IPv6Address(baddr));
    }

    IPAddress::ptr IPv6Address::networkAddress(uint32_t prefix_len) {
        sockaddr_in6 baddr(m_addr);
        baddr.sin6_addr.s6_addr[prefix_len / 8] &= CreateMask<uint8_t>(prefix_len % 8);
        for (int i = prefix_len / 8 + 1; i < 16; ++i) {
            baddr.sin6_addr.s6_addr[i] = 0x00;
        }
        return IPv6Address::ptr(new IPv6Address(baddr));
    }

    IPAddress::ptr IPv6Address::subnetMask(uint32_t prefix_len) {
        // 将主机部分全部变成 1
        sockaddr_in6 subnet(m_addr);
        memset(&subnet, 0, sizeof(subnet));
        subnet.sin6_family = AF_INET6;
        subnet.sin6_addr.s6_addr[prefix_len / 8] = ~CreateMask<uint8_t>(prefix_len % 8);
        for (uint32_t i = 0; i < prefix_len / 8; ++i) {
            subnet.sin6_addr.s6_addr[i] = 0xff;
        }
        return IPv6Address::ptr(new IPv6Address(subnet));
    }

    uint32_t IPv6Address::getPort() const {
        return byteswapOnLittleEndian(m_addr.sin6_port);
    }

    void IPv6Address::setPort(uint16_t v) {
        m_addr.sin6_port = byteswapOnLittleEndian(v);
    }


    // sockaddr_un Unix 本地套接字
    // MAX_PATH_LEN: 计算 sockaddr_un::sun_path 最多能存放多少个“有效路径字符”
    static const size_t MAX_PATH_LEN = sizeof(((sockaddr_un*)0)->sun_path) - 1;

    UnixAddress::UnixAddress() {
        memset(&m_addr, 0, sizeof(m_addr));
        m_addr.sun_family = AF_UNIX;
        // offsetof宏: 计算结构体的某个字段相对于结构体起始地址的字节偏移量
        m_length = offsetof(sockaddr_un, sun_path) + MAX_PATH_LEN;
    }

    UnixAddress::UnixAddress(const std::string& path) {
        memset(&m_addr, 0, sizeof(m_addr));
        m_addr.sun_family = AF_UNIX;
        // 末尾的 '\0'
        m_length = path.size() + 1;
        // 有可能路径是 \0my_socket\tmp
        if (!path.empty() && path[0] == '\0') {
            --m_length;
        }

        // 超过容量就报错
        if (m_length > sizeof(m_addr.sun_path)) {
            throw std::logic_error("path too long");
        }
        memcpy(m_addr.sun_path, path.c_str(), m_length);

        m_length += offsetof(sockaddr_un, sun_path);
    }

    const sockaddr* UnixAddress::getAddr() const {
        return (sockaddr*)&m_addr;
    }

    sockaddr* UnixAddress::getAddr() {
        return (sockaddr*)&m_addr;
    }

    socklen_t UnixAddress::getAddrLen() const {
        return sizeof(m_addr);
    }

    void UnixAddress::setAddrLen(uint32_t v) {
        m_length = v;
    }

    std::string UnixAddress::getPath() const {
        std::stringstream ss;
        if (m_length > offsetof(sockaddr_un, sun_path) && m_addr.sun_path[0] == '\0') {
            // 转义开始的0
            ss << "\\0" << std::string(m_addr.sun_path + 1, m_length - offsetof(sockaddr_un, sun_path) - 1);
        } else {
            ss << m_addr.sun_path;
        }
        return ss.str();
    }

    std::ostream& UnixAddress::insert(std::ostream& os) const {
        if (m_length > offsetof(sockaddr_un, sun_path) && m_addr.sun_path[0] == '\0') {
            return os << "\\0" << std::string(m_addr.sun_path + 1, m_length - offsetof(sockaddr_un, sun_path) - 1);
        }
        return os << m_addr.sun_path;
    }

    UnkownAddress::UnkownAddress(int family) {
        memset(&m_addr, 0, sizeof(m_addr));
        m_addr.sa_family = family;
    }

    UnkownAddress::UnkownAddress(const sockaddr& addr) {
        m_addr = addr;
    }

    const sockaddr* UnkownAddress::getAddr() const {
        return (sockaddr*)&m_addr;
    }

    sockaddr* UnkownAddress::getAddr() {
        return (sockaddr*)&m_addr;
    }

    socklen_t UnkownAddress::getAddrLen() const {
        return sizeof(m_addr);
    }

    std::ostream& UnkownAddress::insert(std::ostream& os) const {
        os << "[UnkownAddress family=" << m_addr.sa_family << "]";
        return os;
    }

    std::ostream& operator<<(std::ostream& os, const Address& addr) {
        return addr.insert(os);
    }

}// namespace rare