#include "socket.h"
#include "logger.h"
#include "iomanager.h"

static rare::Logger::ptr g_logger = RARE_LOG_ROOT();

void run() {
    rare::IPAddress::ptr addr = rare::Address::LookupAnyIPAddress("0.0.0.0:8050");
    rare::Socket::ptr sock = rare::Socket::CreateUDP(addr);
    if(sock->bind(addr)) {
        RARE_LOG_INFO(g_logger) << "udp bind : " << *addr;
    } else {
        RARE_LOG_ERROR(g_logger) << "udp bind : " << *addr << " fail";
        return;
    }
    while(true) {
        char buff[1024];
        rare::Address::ptr from(new rare::IPv4Address);
        int len = sock->recvFrom(buff, 1024, from);
        if(len > 0) {
            buff[len] = '\0';
            RARE_LOG_INFO(g_logger) << "recv: " << buff << " from: " << *from;
            len = sock->sendTo(buff, len, from);
            if(len < 0) {
                RARE_LOG_INFO(g_logger) << "send: " << buff << " to: " << *from
                    << " error=" << len;
            }
        }
    }
}

int main(int argc, char** argv) {
    rare::IOManager iom(1);
    iom.schedule(run);
    return 0;
}
