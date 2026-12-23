#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "logger.h"
#include "macro.h"
#include "mutex.h"
#include "thread.h"

using Clock = std::chrono::steady_clock;

// ============================================================================
//  性能基准：高竞争写锁对比（含 CASLock 单层 test_and_set 缓存行风暴现状）+ 读多写少对比
// ============================================================================
template<class Fn>
static double bench_ms(Fn&& fn) {
    auto t0 = Clock::now();
    fn();
    auto t1 = Clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
}

template<class LockType, class AcquireFn>
static void bench_exclusive_contention(const char* label, int threads, int iters_per_thread, AcquireFn&& acquire) {
    LockType mtx;
    uint64_t counter = 0;

    double ms = bench_ms([&]() {
        std::vector<std::thread> pool;
        pool.reserve(threads);
        for (int i = 0; i < threads; ++i) {
            pool.emplace_back([&]() {
                for (int k = 0; k < iters_per_thread; ++k) {
                    acquire(mtx, counter);
                }
            });
        }
        for (auto& t: pool) {
            t.join();
        }
    });

    RARE_ASSERT(counter == static_cast<uint64_t>(threads) * iters_per_thread);
    double ops_per_sec = counter / (ms / 1000.0);
    std::cout << std::fixed << std::setprecision(2) << "  " << std::left << std::setw(28) << label
              << " time = " << std::right << std::setw(8) << ms << " ms"
              << " | throughput = " << std::setprecision(0) << ops_per_sec << " ops/s\n";
}

static void run_lock_benchmarks() {
    std::cout << "\n===== 4. 锁性能摸底基准 (高竞争 8 线程 x 200,000 次 = 160 万次临界区) =====\n";
    constexpr int THREADS = 8;
    constexpr int ITERS = 200000;

    bench_exclusive_contention<rare::Mutex>("rare::Mutex (pthread)", THREADS, ITERS, [](rare::Mutex& m, uint64_t& c) {
        rare::Mutex::Lock lk(&m);
        ++c;
    });
    bench_exclusive_contention<std::mutex>("std::mutex (标准库对照)", THREADS, ITERS, [](std::mutex& m, uint64_t& c) {
        std::lock_guard<std::mutex> lk(m);
        ++c;
    });
    bench_exclusive_contention<rare::Spinlock>("rare::Spinlock (pthread)", THREADS, ITERS,
                                               [](rare::Spinlock& m, uint64_t& c) {
                                                   rare::Spinlock::Lock lk(&m);
                                                   ++c;
                                               });
    bench_exclusive_contention<rare::CASLock>("rare::CASLock (当前单层TAS)", THREADS, ITERS,
                                              [](rare::CASLock& m, uint64_t& c) {
                                                  rare::CASLock::Lock lk(&m);
                                                  ++c;
                                              });

    // 读多写少场景：7 读线程 + 1 写线程（每线程 200,000 次）
    std::cout << "\n===== 5. 读写锁摸底基准 (7 读 + 1 写, 每线程 200,000 次) =====\n";
    auto bench_rw = [](const char* label, auto read_fn, auto write_fn) {
        uint64_t shared_val = 0;
        std::atomic<uint64_t> read_sum{0};
        double ms = bench_ms([&]() {
            std::vector<std::thread> pool;
            for (int i = 0; i < 7; ++i) {
                pool.emplace_back([&]() {
                    uint64_t local = 0;
                    for (int k = 0; k < ITERS; ++k) {
                        local += read_fn(shared_val);
                    }
                    read_sum.fetch_add(local, std::memory_order_relaxed);
                });
            }
            pool.emplace_back([&]() {
                for (int k = 0; k < ITERS; ++k) {
                    write_fn(shared_val);
                }
            });
            for (auto& t: pool) {
                t.join();
            }
        });
        RARE_ASSERT(shared_val == ITERS);
        std::cout << std::fixed << std::setprecision(2) << "  " << std::left << std::setw(28) << label
                  << " time = " << std::right << std::setw(8) << ms << " ms"
                  << " (read_sum=" << read_sum.load() << ")\n";
    };

    {
        rare::RWMutex rw;
        bench_rw(
                "rare::RWMutex (pthread)",
                [&](const uint64_t& v) {
                    rare::RWMutex::ReadLock lk(&rw);
                    return v;
                },
                [&](uint64_t& v) {
                    rare::RWMutex::WriteLock lk(&rw);
                    ++v;
                });
    }
    {
        std::shared_mutex sm;
        bench_rw(
                "std::shared_mutex (对照)",
                [&](const uint64_t& v) {
                    std::shared_lock<std::shared_mutex> lk(sm);
                    return v;
                },
                [&](uint64_t& v) {
                    std::unique_lock<std::shared_mutex> lk(sm);
                    ++v;
                });
    }
}

int main() {

    run_lock_benchmarks();
    std::cout.flush();
    return 0;
}
