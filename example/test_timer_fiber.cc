#include <atomic>
#include <memory>
#include <mutex>
#include <string>

#include "iomanager.h"
#include "logger.h"
#include "thread/fiber.h"
#include "timer.h"

namespace {
    auto g_logger = RARE_LOG_ROOT();

    struct TestState {
        // 完成次数
        std::atomic<int> completed{0};
        std::atomic<int> one_shot{0};
        std::mutex mutex;
        rare::Timer::ptr timer;
        int ticks = 0;
        bool cancelled = false;
    };

    // 每个普通任务主动让出两次；局部变量在协程恢复后仍然保留。
    // 不使用 sleep，也不持有互斥锁跨越 YieldToReady。
    void runTask(const std::shared_ptr<TestState>& state, const std::string& name) {
        int value = 0;
        for (int step = 1; step <= 3; ++step) {
            value += step;
            RARE_LOG_INFO(g_logger) << name << " step=" << step << " value=" << value;
            if (step < 3) {
                rare::Fiber::YieldToReady();
            }
        }
        ++state->completed;
    }
}// namespace

int main() {
    g_logger->setLevel(rare::LogLevel::DEBUG);
    auto state = std::make_shared<TestState>();

    {
        // 总共两个线程：当前线程 + 一个额外工作线程。
        // 构造自动 start，作用域结束时析构自动 stop。
        rare::IOManager iom(2, true, "mixed");

        // 方式一：普通回调，由 Scheduler 包装为 Fiber。
        iom.schedule([state] {
            RARE_LOG_INFO(g_logger) << "cb 提交任务";
            runTask(state, "callback-A");
        });

        // 方式二：显式创建 Fiber 后提交。
        rare::Fiber::ptr fiber(new rare::Fiber(
                [state] {
                    RARE_LOG_INFO(g_logger) << "fiber 提交任务";
                    runTask(state, "fiber-B");
                }));
        iom.schedule(fiber);

        // 一次性定时器：默认 recurring=false。
        iom.addTimer(750, [state] {
            ++state->one_shot;
            RARE_LOG_INFO(g_logger) << "one-shot timer fired";
        });

        // 保护 timer 句柄的发布：回调不会在句柄赋值完成前访问它。
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->timer = iom.addTimer(500, [state, &iom] {
                int tick;
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    // cancel 不会撤回已经入队的回调，因此额外防止重复处理。
                    if (state->ticks >= 3) {
                        return;
                    }
                    tick = ++state->ticks;
                    if (tick == 3) {
                        state->cancelled = state->timer->cancel();
                    }
                }

                RARE_LOG_INFO(g_logger) << "recurring timer tick=" << tick;
                // 定时器回调再提交一个普通协程任务，交给任意工作线程。
                iom.schedule([state, tick] {
                    runTask(state, "timer-task-" + std::to_string(tick));
                }); }, true);
        }

        RARE_LOG_INFO(g_logger) << "submitted; leaving scope to wait for completion";
    }// 等待三次定时触发、一次性回调及所有普通任务完成。

    // IOManager 已停止，所有回调都已结束，可以检查最终结果。
    const bool ok = state->completed.load() == 5 && state->one_shot.load() == 1 && state->ticks == 3 && state->cancelled;
    state->timer.reset();
    RARE_LOG_INFO(g_logger) << "completed=" << state->completed.load()
                            << " ticks=" << state->ticks << " one_shot=" << state->one_shot.load()
                            << " result=" << (ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
