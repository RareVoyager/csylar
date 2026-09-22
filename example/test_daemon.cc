#include "daemon.h"
#include "iomanager.h"
#include "logger.h"

static auto g_logger = RARE_LOG_NAME("test");
static rare::Timer::ptr timer;
int server_main(int argc, char** argv) {
    rare::IOManager iom(1);
    RARE_LOG_INFO(g_logger) << rare::ProcessInfoMgr::GetInstance()->toString();
    timer = iom.addTimer(
            1000,
            []() {
                RARE_LOG_INFO(g_logger) << "OnTimer";
                static int count = 0;
                if (++count >= 5) {
                    timer->cancel();
                }
            },
            true);
    return 0;
}

int main(int argc, char** argv) {
    return rare::start_daemon(argc, argv, server_main, argc != 1);
}