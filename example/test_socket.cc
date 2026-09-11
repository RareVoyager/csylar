#include "iomanager.h"
#include "socket.h"
#include "util.h"

static rare::Logger::ptr g_looger = RARE_LOG_ROOT();

void test_socket() {
    //std::vector<rare::Address::ptr> addrs;
    //rare::Address::Lookup(addrs, "www.baidu.com", AF_INET);
    //rare::IPAddress::ptr addr;
    //for(auto& i : addrs) {
    //    RARE_LOG_INFO(g_looger) << i->toString();
    //    addr = std::dynamic_pointer_cast<rare::IPAddress>(i);
    //    if(addr) {
    //        break;
    //    }
    //}
    rare::IPAddress::ptr addr = rare::Address::LookupAnyIPAddress("www.baidu.com");
    if (addr) {
        RARE_LOG_INFO(g_looger) << "get address: " << addr->toString();
    } else {
        RARE_LOG_ERROR(g_looger) << "get address fail";
        return;
    }

    rare::Socket::ptr sock = rare::Socket::CreateTCP(addr);
    addr->setPort(80);
    RARE_LOG_INFO(g_looger) << "addr=" << addr->toString();
    if (!sock->connect(addr)) {
        RARE_LOG_ERROR(g_looger) << "connect " << addr->toString() << " fail";
        return;
    } else {
        RARE_LOG_INFO(g_looger) << "connect " << addr->toString() << " connected";
    }

    const char buff[] = "GET / HTTP/1.0\r\n\r\n";
    int rt = sock->send(buff, sizeof(buff));
    if (rt <= 0) {
        RARE_LOG_INFO(g_looger) << "send fail rt=" << rt;
        return;
    }

    std::string buffs;
    buffs.resize(4096);
    rt = sock->recv(&buffs[0], buffs.size());

    if (rt <= 0) {
        RARE_LOG_INFO(g_looger) << "recv fail rt=" << rt;
        return;
    }

    buffs.resize(rt);
    RARE_LOG_INFO(g_looger) << buffs;
}

void test2() {
    rare::IPAddress::ptr addr = rare::Address::LookupAnyIPAddress("www.baidu.com:80");
    if (addr) {
        RARE_LOG_INFO(g_looger) << "get address: " << addr->toString();
    } else {
        RARE_LOG_ERROR(g_looger) << "get address fail";
        return;
    }
    RARE_LOG_INFO(g_looger) << "1111";

    rare::Socket::ptr sock = rare::Socket::CreateTCP(addr);
    if (!sock->connect(addr)) {
        RARE_LOG_ERROR(g_looger) << "connect " << addr->toString() << " fail";
        return;
    } else {
        RARE_LOG_INFO(g_looger) << "connect " << addr->toString() << " connected";
    }

    uint64_t ts = rare::GetCurrentUS();
    for (size_t i = 0; i < 10000000000ul; ++i) {
        if (int err = sock->getError()) {
            RARE_LOG_INFO(g_looger) << "err=" << err << " errstr=" << strerror(err);
            break;
        }

        //struct tcp_info tcp_info;
        //if(!sock->getOption(IPPROTO_TCP, TCP_INFO, tcp_info)) {
        //    RARE_LOG_INFO(g_looger) << "err";
        //    break;
        //}
        //if(tcp_info.tcpi_state != TCP_ESTABLISHED) {
        //    RARE_LOG_INFO(g_looger)
        //            << " state=" << (int)tcp_info.tcpi_state;
        //    break;
        //}
        static int batch = 10000000;
        if (i && (i % batch) == 0) {
            uint64_t ts2 = rare::GetCurrentUS();
            RARE_LOG_INFO(g_looger) << "i=" << i << " used: " << ((ts2 - ts) * 1.0 / batch) << " us";
            ts = ts2;
        }
    }
}

int main(int argc, char** argv) {
    rare::IOManager iom;
    //iom.schedule(&test_socket);
    iom.schedule(&test2);
    return 0;
}
