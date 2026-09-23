#include "address.h"
#include "logger.h"

rare::Logger::ptr g_logger = RARE_LOG_ROOT();

void test() {
    std::vector<rare::Address::ptr> addrs;

    RARE_LOG_INFO(g_logger) << "begin";
    // bool v = rare::Address::Lookup(addrs, "localhost:3080");
    bool v = rare::Address::Lookup(addrs, "www.baidu.com", AF_INET);
    //bool v = rare::Address::Lookup(addrs, "www.rare.top", AF_INET);
    RARE_LOG_INFO(g_logger) << "end";
    if (!v) {
        RARE_LOG_ERROR(g_logger) << "lookup fail";
        return;
    }

    for (size_t i = 0; i < addrs.size(); ++i) {
        RARE_LOG_INFO(g_logger) << i << " - " << addrs[i]->toString();
    }

    auto addr = rare::Address::LookupAny("localhost:4080");
    if (addr) {
        RARE_LOG_INFO(g_logger) << *addr;
    } else {
        RARE_LOG_ERROR(g_logger) << "error";
    }
}

void test_iface() {
    //网卡的<网卡名, 地址, 子网掩码位数> 
    std::multimap<std::string, std::pair<rare::Address::ptr, uint32_t> > results;

    bool v = rare::Address::GetInterfaceAddresses(results);
    if (!v) {
        RARE_LOG_ERROR(g_logger) << "GetInterfaceAddresses fail";
        return;
    }

    for (auto& i: results) {
        RARE_LOG_INFO(g_logger) << i.first << " - " << i.second.first->toString() << " - " << i.second.second;
    }
}

void test_ipv4() {
    //auto addr = rare::IPAddress::Create("www.rare.top");
    auto addr = rare::IPAddress::Create("127.0.0.8");
    if (addr) {
        RARE_LOG_INFO(g_logger) << addr->toString();
    }
}

int main(int argc, char** argv) {
    test_ipv4();
    test_iface();
    test();
    return 0;
}
