#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <iostream>

#include "iomanager.h"
#include "logger.h"

auto g_logger = RARE_LOG_ROOT();

int sock = 0;

void test_fiber() {
    RARE_LOG_INFO(g_logger) << "test_fiber sock=" << sock;

    // sleep(3);

    // close(sock);
    // rare::IOManager::GetThis()->cancelAll(sock);

    sock = socket(AF_INET, SOCK_STREAM, 0);
    fcntl(sock, F_SETFL, O_NONBLOCK);

    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(8089);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr.s_addr);

    if (!connect(sock, (const sockaddr*)&addr, sizeof(addr))) {
    } else if (errno == EINPROGRESS) {
        RARE_LOG_INFO(g_logger) << "add event errno=" << errno << " " << strerror(errno);
        rare::IOManager::GetThis()->addEvent(sock, rare::IOManager::READ, []() {
            RARE_LOG_INFO(g_logger) << "read callback";
        });
        rare::IOManager::GetThis()->addEvent(sock, rare::IOManager::WRITE, []() {
            RARE_LOG_INFO(g_logger) << "write callback";
            // close(sock);
            rare::IOManager::GetThis()->cancelEvent(sock, rare::IOManager::READ);
            close(sock);
        });
    } else {
        RARE_LOG_INFO(g_logger) << "else " << errno << " " << strerror(errno);
    }
}

void test1() {
    std::cout << "EPOLLIN=" << EPOLLIN << " EPOLLOUT=" << EPOLLOUT << std::endl;
    rare::IOManager iom(2, true, "IOM");
    iom.schedule(&test_fiber);
}

rare::Timer::ptr s_timer;
void test_timer() {
    rare::IOManager iom(1, true, "chen");
    s_timer = iom.addTimer(
            100,
            []() {
                static int i = 0;
                RARE_LOG_INFO(g_logger) << "hello timer i=" << i;
                if (++i == 3) {
                    // s_timer->reset(2000, true);
                    s_timer->cancel();
                }
            },
            true);
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通任务1";
    });
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通任务2";
    });
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通任务3";
    });
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通任务4";
    });
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通任务5";
    });
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通任务6";
    });
}

int main(int argc, char** argv) {
    test1();
    RARE_LOG_DEBUG(g_logger) << "添加定时器任务";
    // test_timer();
    return 0;
}
