#include <unistd.h>

#include "hook.h"
#include "logger.h"
#include "thread/schedule.h"


auto g_logger = RARE_LOG_ROOT();

void test_fiber() {
    static int count = 5;
    RARE_LOG_INFO(g_logger) << "---test in fiber---" << count;

    rare::set_hook_enable(false);
    sleep(1);

    // 循环将test_fiber加入到任务队列中，并且指定第一个拿到该任务的线程一直执行
    if (--count > 0) {
        rare::Scheduler::GetThis()->schedule(&test_fiber, rare::GetThreadId());
    }
}

int main(int argc, char** argv) {
    g_logger->setLevel(rare::LogLevel::INFO);
    rare::Thread::SetName("main");
    RARE_LOG_INFO(g_logger) << "main start";
    rare::Scheduler sc(4, true, "work");
    RARE_LOG_INFO(g_logger) << "创建线程";
    sc.start();
    RARE_LOG_INFO(g_logger) << "schedule";
    sc.schedule(&test_fiber);
    RARE_LOG_INFO(g_logger) << "真正开始执行";
    sc.stop();

    RARE_LOG_INFO(g_logger) << "main end";
    return 0;
}