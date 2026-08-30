#include <iostream>

#include "include/thread/fiber.h"

#include <include/util.h>
#include <include/logger/logger.h>
#include <include/macro.h>


// void run_in_fiber()
// {
//     RARE_LOG_INFO(g_logger) << "run_in_fiber begin";
//     rare::Fiber::YieldToHold();
//     RARE_LOG_INFO(g_logger) << "run_in_fiber end";
// }

int main()
{
    rare::Logger::ptr g_logger = RARE_LOG_ROOT();
    RARE_LOG_INFO(g_logger) << "main before swapIn";
    // rare::Fiber::GetThis();
    // RARE_LOG_INFO(g_logger) << "main begin";
    // rare::Fiber::ptr fiber(new rare::Fiber(run_in_fiber));
    // fiber->swapIn();
    // RARE_LOG_INFO(g_logger) << "main after swapIn";
    // fiber->swapIn();
    // RARE_LOG_INFO(g_logger) << "main after end";


    return 0;
}
