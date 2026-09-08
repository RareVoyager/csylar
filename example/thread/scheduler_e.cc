// #include "thread/schedule.h"
// #include <iostream>

// int main() {
//     // 创建一个工作线程，main 线程不参与调度
//     rare::Scheduler sc(1, true, "demo");

//     rare::Fiber::ptr fiberA(new rare::Fiber([] {
//         int value = 10;
//         std::cout << "A1: value=" << value << std::endl;
//         // READY：暂时让出，调度器会重新入队
//         rare::Fiber::YieldToReady();
//         // 恢复时从这里继续，value 仍然是 10
//         ++value;
//         std::cout << "A2: value=" << value << std::endl;
//         rare::Fiber::YieldToReady();
//         std::cout << "A3: finished" << std::endl;
//     }));

//     rare::Fiber::ptr fiberB(new rare::Fiber([] {
//         std::cout << "B1: begin" << std::endl;
//         rare::Fiber::YieldToHold();
//         std::cout << "B2: finished" << std::endl;
//     }));

//     sc.schedule(fiberA);
//     sc.schedule(fiberB);
//     sc.start();

//     sc.schedule([&]() {
//         std::cout << "C1: begin" << std::endl;
//         sc.schedule(fiberB);
//         rare::Fiber::YieldToReady();
//         std::cout << "C2: finished" << std::endl;
//     });


//     // 请求停止，并等待队列和执行中的任务处理完
//     sc.stop();

//     std::cout << "main: finished" << std::endl;
//     return 0;
// }

#include "thread/schedule.h"

#include <iostream>
#include <memory>
#include <mutex>
#include <vector>

struct Batch {
    explicit Batch(int count)
        : results(count, 0)
        , remaining(count) {}

    std::mutex mutex;
    std::vector<long long> results;
    int remaining;
};

int main() {
    rare::Scheduler sc(3, false, "batch");

    constexpr int taskCount = 6;
    auto batch = std::make_shared<Batch>(taskCount);

    for(int i = 0; i < taskCount; ++i) {
        sc.schedule([batch, &sc, i] {
            // 每个任务独立计算：
            // 任务 0 计算 1..1000
            // 任务 1 计算 1..2000
            // ...
            const int limit = (i + 1) * 1000;

            long long result = 0;
            for(int n = 1; n <= limit; ++n) {
                result += n;
            }

            bool allFinished = false;

            {
                std::lock_guard<std::mutex> lock(batch->mutex);

                batch->results[i] = result;
                --batch->remaining;

                allFinished = (batch->remaining == 0);
            }

            if(allFinished) {
                sc.schedule([batch] {
                    std::vector<long long> results;

                    {
                        std::lock_guard<std::mutex> lock(batch->mutex);
                        results = batch->results;
                    }

                    long long total = 0;

                    for(std::size_t i = 0; i < results.size(); ++i) {
                        std::cout << "任务 " << i << " 的结果：" << results[i]
                                  << '\n';

                        total += results[i];
                    }

                    std::cout << "最终总和：" << total << '\n';
                });
            }
        });
    }

    sc.start();
    sc.stop();

    std::cout << "计算和汇总全部完成\n";
}