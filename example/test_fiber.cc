#include <iostream>

#include "logger.h"
#include "macro.h"
#include "thread/fiber.h"
#include "util.h"

rare::Logger::ptr g_logger = RARE_LOG_ROOT();
// void run_in_fiber()
// {
//     RARE_LOG_INFO(g_logger) << "run_in_fiber begin";
//     rare::Fiber::YieldToHold();
//     RARE_LOG_INFO(g_logger) << "run_in_fiber end";
// }

// void run_in_fiber2()
// {
//     std::cout << "hello world" << std::endl;
//     rare::Fiber::YieldToReady();
//     int num = 5 + 10;
//     std::this_thread::sleep_for(std::chrono::seconds(2));
//     std::cout << "5 + 10 = " << num << std::endl;
// }

// int main()
// {
//     RARE_LOG_INFO(g_logger) << "main before swapIn";
//     // 构造一个主协程
//     rare::Fiber::GetThis();
//     RARE_LOG_INFO(g_logger) << "main begin";
//     // 构造子协程
//     rare::Fiber::ptr fiber(new rare::Fiber(run_in_fiber));
//     fiber->swapIn();
//     RARE_LOG_INFO(g_logger) << "main after swapIn";
//     fiber->swapIn();
//     RARE_LOG_INFO(g_logger) << "main after end";

//     rare::Fiber::ptr fiber2(new rare::Fiber(run_in_fiber2));
//     RARE_LOG_INFO(g_logger) << "swap to fiber2 11111";

//     fiber2->swapIn();
//     RARE_LOG_INFO(g_logger) << "swap to fiber2 22222";

//     fiber2->swapIn();


//     return 0;
// }

void run_in_fiber() {
    RARE_LOG_INFO(g_logger) << "run_in_fiber begin";
    rare::Fiber::YieldToHold();
    RARE_LOG_INFO(g_logger) << "run_in_fiber end";
    rare::Fiber::YieldToHold();
}

void test_fiber() {
    RARE_LOG_INFO(g_logger) << "main after begin -l";
    {
        rare::Fiber::GetThis();
        RARE_LOG_INFO(g_logger) << "main after begin";
        rare::Fiber::ptr fiber(new rare::Fiber(run_in_fiber, 0, true));
        fiber->call();
        RARE_LOG_INFO(g_logger) << "main after swapIn";
        fiber->call();
        RARE_LOG_INFO(g_logger) << "main after end";
        fiber->call();
    }
    RARE_LOG_INFO(g_logger) << "main after end -l";
}

int main(int argc, char** argv) {
    rare::Thread::SetName("main");

    std::vector<rare::Thread::ptr> thrs;
    for (int i = 0; i < 1; ++i) {
        thrs.push_back(rare::Thread::ptr(
                new rare::Thread(&test_fiber, "name_" + std::to_string(i))));
    }

    for (auto i: thrs) {
        i->join();
    }

    return 0;
}