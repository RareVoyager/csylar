#include "iomanager.h"
#include "logger.h"
#include "timer.h"

auto g_logger = RARE_LOG_ROOT();
rare::Timer::ptr s_timer;
void test_timer() {
    rare::IOManager iom(2, true, "IOM2");
    // IOManager 构造里面手动调用了start(), 析构手动调用了 stop()
    auto cb = []() {
        static int i = 0;
        RARE_LOG_INFO(g_logger) << "hello timer i = " << i;
        if (++i == 5) {
            s_timer->reset(2000, true);
        }
        if (i == 10) {
            s_timer->cancel();
        }
    };
    s_timer = iom.addTimer(1000, cb, true);
}

int main(int argc, char** argv) {
    g_logger->setLevel(rare::LogLevel::DEBUG);
    test_timer();
    return 0;
}