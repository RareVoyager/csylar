#include <pthread.h>
#include <signal.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

#if __cplusplus >= 202002L
#include <latch>
#endif

#include "logger.h"
#include "macro.h"
#include "mutex.h"
#include "thread.h"
#include "util.h"

static auto g_logger = RARE_LOG_ROOT();
using Clock = std::chrono::steady_clock;

// ============================================================================
// 一、功能与并发安全回归测试（兼容 C++17 stage2-extras 与 C++20 develop）
// ============================================================================

/// 1. 基础功能：多线程创建、并发计数、GetThis / getId / GetName / SetName
static void test_basic() {
    std::atomic<int> count = 0;
    rare::Mutex mutex;
    std::vector<rare::Thread::ptr> threads;

    for (int i = 0; i < 5; ++i) {
        std::string name = "worker_" + std::to_string(i);
        threads.emplace_back(std::make_shared<rare::Thread>(
                [&, name]() {
                    RARE_ASSERT(rare::Thread::GetThis() != nullptr);
                    RARE_ASSERT(rare::Thread::GetName() == name);
                    RARE_ASSERT(rare::Thread::GetThis()->getName() == name);
                    RARE_ASSERT(rare::Thread::GetThis()->getId() == rare::GetThreadId());

                    for (int k = 0; k < 100000; ++k) {
                        ++count;
                    }

                    std::string renamed = name + "_done";
                    rare::Thread::SetName(renamed);
                    RARE_ASSERT(rare::Thread::GetName() == renamed);
                    RARE_ASSERT(rare::Thread::GetThis()->getName() == renamed);
                },
                name));
    }

    for (auto& t: threads) {
        RARE_LOG_DEBUG(g_logger) << t->getId();
        RARE_ASSERT(t->getId() > 0);
        t->join();
    }
    RARE_ASSERT(count == 500000);
}


/// 3. 生命周期：主线程未 join 直接析构，子线程应被正确 detach
static void test_detach_on_destruct() {
    std::atomic<bool> destroyed{false};
    std::atomic<bool> checked{false};
    std::atomic<int> state{-1};

    {
        rare::Thread worker(
                [&]() {
                    while (!destroyed.load(std::memory_order_acquire)) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    }
                    pthread_attr_t attr;
                    if (pthread_getattr_np(pthread_self(), &attr) == 0) {
                        int st = -1;
                        pthread_attr_getdetachstate(&attr, &st);
                        state.store(st, std::memory_order_release);
                        pthread_attr_destroy(&attr);
                    }
                    checked.store(true, std::memory_order_release);
                },
                "detach_worker");
    }

    destroyed.store(true, std::memory_order_release);
    while (!checked.load(std::memory_order_acquire)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    RARE_ASSERT(state.load(std::memory_order_acquire) == PTHREAD_CREATE_DETACHED);
}

static void sigusr1_handler(int) {
}

/// 4. 信号中断：验证等待原语遇 SIGUSR1 自动重试不抛异常
static void test_sync_eintr() {
    struct sigaction sa {};
    sa.sa_handler = sigusr1_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGUSR1, &sa, nullptr);

    pthread_t waiter_tid = pthread_self();

#if __cplusplus >= 202002L
    std::latch ready(1);
    std::thread notifier([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        pthread_kill(waiter_tid, SIGUSR1);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        ready.count_down();
    });
    ready.wait();
#else
    rare::Semaphore sem(0);
    std::thread notifier([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        pthread_kill(waiter_tid, SIGUSR1);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        sem.notify();
    });
    sem.wait();
#endif
    notifier.join();
}

/// 5. join 安全性：串行重复 join、自 join、多线程并发 join、嵌套 join 防死锁
static void test_join_safety() {
    {
        rare::Thread t(
                []() {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                },
                "serial_j");
        t.join();
        t.join();
    }

    {
        rare::Thread self_t(
                []() {
                    // 触发警告并且 return
                    rare::Thread::GetThis()->join();
                },
                "self_j");
        self_t.join();
    }

    {
        auto target = std::make_shared<rare::Thread>(
                []() {
                    std::this_thread::sleep_for(std::chrono::milliseconds(60));
                },
                "conc_j");
        std::atomic<int> finished{0};
        auto joiner = [&]() {
            target->join();
            finished.fetch_add(1, std::memory_order_release);
        };

        std::thread j1(joiner);
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        std::thread j2(joiner);
        j1.join();
        j2.join();
        RARE_ASSERT(finished.load(std::memory_order_acquire) == 2);
    }

    {
        std::atomic<bool> inner_done{false};
        rare::Thread outer(
                [&]() {
                    rare::Thread inner(
                            [&]() {
                                std::this_thread::sleep_for(std::chrono::milliseconds(30));
                                inner_done.store(true, std::memory_order_release);
                            },
                            "inner_j");
                    inner.join();
                },
                "outer_j");
        outer.join();
        RARE_ASSERT(inner_done.load(std::memory_order_acquire));
    }
}

// ============================================================================
// 二、跨分支性能基准测试（切到不同分支编译运行即可直接对比）
// ============================================================================

struct BenchStats {
    double avg_ms = 0;
    double med_ms = 0;
    double min_ms = 0;
    double max_ms = 0;
};

template<class Fn>
static BenchStats measure_rounds(int rounds, Fn&& fn) {
    std::vector<double> samples;
    samples.reserve(rounds);
    for (int r = 0; r < rounds; ++r) {
        auto t0 = Clock::now();
        fn();
        auto t1 = Clock::now();
        samples.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }
    std::sort(samples.begin(), samples.end());
    double sum = std::accumulate(samples.begin(), samples.end(), 0.0);
    return {sum / samples.size(), samples[samples.size() / 2], samples.front(), samples.back()};
}

static void print_bench(const std::string& name, const BenchStats& s, uint64_t ops, const std::string& unit) {
    double per_op_us = s.med_ms * 1000.0 / ops;
    double ops_per_sec = ops / (s.med_ms / 1000.0);
    std::cout << std::fixed << std::setprecision(3);
    std::cout << "[" << name << "]\n"
              << "  median = " << s.med_ms << " ms | avg = " << s.avg_ms << " ms"
              << " | min = " << s.min_ms << " ms | max = " << s.max_ms << " ms\n"
              << "  per_op = " << per_op_us << " us/" << unit;
    std::cout << std::setprecision(0) << " | throughput = " << ops_per_sec << " " << unit << "/s\n\n";
}

static void run_benchmarks() {
    constexpr int ROUNDS = 7;

    std::cout << "\n====================================================================\n";
    std::cout << "  rare::Thread 基准测试 (__cplusplus=" << __cplusplus
              << ", sizeof(rare::Thread)=" << sizeof(rare::Thread) << " bytes)\n";
    std::cout << "====================================================================\n\n";

    // Warm-up
    for (int i = 0; i < 100; ++i) {
        rare::Thread t(
                []() {
                },
                "warmup");
        t.join();
    }

    // 1. 串行 create + join
    {
        constexpr int N = 1500;
        auto s = measure_rounds(ROUNDS, []() {
            for (int i = 0; i < N; ++i) {
                rare::Thread t(
                        []() {
                        },
                        "bench_serial");
                t.join();
            }
        });
        print_bench("1. 串行 create + join (1500 threads)", s, N, "thread");
    }

    // 2. 批量并发拉起线程池 (64 线程 x 30 批)
    {
        constexpr int BATCHES = 30;
        constexpr int POOL_SIZE = 64;
        auto s = measure_rounds(ROUNDS, []() {
            for (int b = 0; b < BATCHES; ++b) {
                std::vector<rare::Thread::ptr> pool;
                pool.reserve(POOL_SIZE);
                for (int i = 0; i < POOL_SIZE; ++i) {
                    pool.emplace_back(std::make_shared<rare::Thread>(
                            []() {
                            },
                            "bench_pool"));
                }
                for (auto& t: pool) {
                    t->join();
                }
            }
        });
        print_bench("2. 批量并发拉起线程池 (64 x 30 = 1920 threads)", s, BATCHES * POOL_SIZE, "thread");
    }

    // 3. 析构自动 detach 路径
    {
        constexpr int N = 1000;
        auto s = measure_rounds(ROUNDS, []() {
            std::atomic<int> done{0};
            for (int i = 0; i < N; ++i) {
                rare::Thread t(
                        [&done]() {
                            done.fetch_add(1, std::memory_order_release);
                        },
                        "bench_detach");
            }
            while (done.load(std::memory_order_acquire) < N) {
                std::this_thread::yield();
            }
        });
        print_bench("3. 析构自动 detach 路径 (1000 threads)", s, N, "thread");
    }

    // 4. 运行期 8 线程并发计算 + TLS GetName()
    {
        constexpr int THREADS = 8;
        constexpr int ITERS = 5000000;
        std::atomic<uint64_t> sink{0};
        auto s = measure_rounds(ROUNDS, [&sink]() {
            std::vector<rare::Thread::ptr> pool;
            pool.reserve(THREADS);
            for (int i = 0; i < THREADS; ++i) {
                pool.emplace_back(std::make_shared<rare::Thread>(
                        [&sink]() {
                            uint64_t acc = 0;
                            for (int k = 0; k < ITERS; ++k) {
                                acc += rare::Thread::GetName().size() + static_cast<uint64_t>(k);
                            }
                            sink.fetch_add(acc, std::memory_order_relaxed);
                        },
                        "bench_calc_" + std::to_string(i)));
            }
            for (auto& t: pool) {
                t->join();
            }
        });
        print_bench("4. 运行期 8 线程并发计算 + TLS GetName() (4000万次)", s, static_cast<uint64_t>(THREADS) * ITERS,
                    "iter");
    }
}

int main() {
    // 功能与并发安全测试
    // test_basic();
    // test_detach_on_destruct();
    // test_sync_eintr();
    // test_join_safety();
    // RARE_LOG_INFO(g_logger) << "test_thread functional tests all passed";

    // 性能基准测试
    run_benchmarks();
    return 0;
}
