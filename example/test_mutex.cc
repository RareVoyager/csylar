#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <numeric>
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
// 二、跨分支性能基准工具（起跑发令枪剔除线程创建开销 + 多轮中位数）
// ============================================================================

struct BenchStats {
    double med_ms = 0;
    double avg_ms = 0;
    double min_ms = 0;
    double max_ms = 0;
};

template<class Fn>
static BenchStats run_rounds(int rounds, Fn&& run_once_ms) {
    // 1 轮热身，消除冷缓存与 CPU 降频影响
    (void)run_once_ms();

    std::vector<double> samples;
    samples.reserve(rounds);
    for (int r = 0; r < rounds; ++r) {
        samples.push_back(run_once_ms());
    }
    std::sort(samples.begin(), samples.end());
    double sum = std::accumulate(samples.begin(), samples.end(), 0.0);
    return {samples[samples.size() / 2], sum / samples.size(), samples.front(), samples.back()};
}

static void print_row(const char* label, const BenchStats& s, uint64_t total_ops) {
    double ns_per_op = s.med_ms * 1e6 / total_ops;
    double mops = (total_ops / (s.med_ms / 1000.0)) / 1e6;
    std::cout << std::fixed << std::setprecision(2) << "  " << std::left << std::setw(22) << label
              << " | med=" << std::right << std::setw(7) << s.med_ms << " ms"
              << " | avg=" << std::setw(7) << s.avg_ms << " ms"
              << " | min=" << std::setw(7) << s.min_ms << " ms"
              << " | " << std::setw(6) << ns_per_op << " ns/op"
              << " | " << std::setw(5) << mops << " Mops/s\n";
}

// 轻量不可被优化掉的纯 CPU 计算，模拟临界区内的真实业务开销
static inline uint64_t do_work(uint64_t seed, int steps) {
    uint64_t x = seed + 0x9e3779b97f4a7c15ULL;
    for (int i = 0; i < steps; ++i) {
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        x *= 0x2545F4914F6CDD1DULL;
    }
    return x;
}

template<class LockType, class AcquireFn>
static BenchStats bench_exclusive_sync(int rounds, int threads, int iters_per_thread, AcquireFn&& acquire) {
    return run_rounds(rounds, [&]() -> double {
        LockType mtx;
        uint64_t counter = 0;
        std::atomic<int> ready{0};
        std::atomic<bool> go{false};
        std::atomic<int> done{0};

        std::vector<std::thread> pool;
        pool.reserve(threads);
        for (int i = 0; i < threads; ++i) {
            pool.emplace_back([&, i]() {
                ready.fetch_add(1, std::memory_order_release);
                while (!go.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
                for (int k = 0; k < iters_per_thread; ++k) {
                    acquire(mtx, counter, static_cast<uint64_t>(i + k));
                }
                done.fetch_add(1, std::memory_order_release);
            });
        }

        while (ready.load(std::memory_order_acquire) < threads) {
            std::this_thread::yield();
        }
        auto t0 = Clock::now();
        go.store(true, std::memory_order_release);
        while (done.load(std::memory_order_acquire) < threads) {
            std::this_thread::yield();
        }
        auto t1 = Clock::now();

        for (auto& t: pool) {
            t.join();
        }
        RARE_ASSERT(counter == static_cast<uint64_t>(threads) * iters_per_thread);
        return std::chrono::duration<double, std::milli>(t1 - t0).count();
    });
}

// ============================================================================
// 三、4 组核心性能基准
// ============================================================================

/// [1] 单线程无竞争加解锁（100 万次）：测纯封装与内联开销
static void bench_uncontended() {
    // 测试次数
    constexpr int ROUNDS = 5;
    // 加锁次数
    constexpr int ITERS = 1000000;
    std::cout << "\n--- [1] 单线程无竞争加解锁 (" << ITERS << " ops, " << ROUNDS << " 轮中位数) ---\n";

    auto run_single = [&](auto lock_op) {
        return run_rounds(ROUNDS, [&]() -> double {
            uint64_t c = 0;
            auto t0 = Clock::now();
            for (int i = 0; i < ITERS; ++i) {
                lock_op(c);
            }
            auto t1 = Clock::now();
            RARE_ASSERT(c == ITERS);
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        });
    };

    rare::Mutex rm;
    print_row("rare::Mutex", run_single([&](uint64_t& c) {
                  rare::Mutex::Lock lk(&rm);
                  ++c;
              }),
              ITERS);

    std::mutex sm;
    print_row("std::mutex (对照)", run_single([&](uint64_t& c) {
                  std::lock_guard<std::mutex> lk(sm);
                  ++c;
              }),
              ITERS);

    rare::RWMutex rrw;
    print_row("rare::RWMutex(Read)", run_single([&](uint64_t& c) {
                  rare::RWMutex::ReadLock lk(&rrw);
                  ++c;
              }),
              ITERS);
    print_row("rare::RWMutex(Write)", run_single([&](uint64_t& c) {
                  rare::RWMutex::WriteLock lk(&rrw);
                  ++c;
              }),
              ITERS);

    rare::Spinlock rs;
    print_row("rare::Spinlock", run_single([&](uint64_t& c) {
                  rare::Spinlock::Lock lk(&rs);
                  ++c;
              }),
              ITERS);

    rare::CASLock rc;
    print_row("rare::CASLock", run_single([&](uint64_t& c) {
                  rare::CASLock::Lock lk(&rc);
                  ++c;
              }),
              ITERS);
}

/// [2] 高竞争极短临界区（8 线程 x 20 万次 = 160 万次）
static void bench_high_contention_short() {
    constexpr int ROUNDS = 5;
    constexpr int THREADS = 8;
    constexpr int ITERS = 200000;
    constexpr uint64_t TOTAL = static_cast<uint64_t>(THREADS) * ITERS;
    std::cout << "\n--- [2] 高竞争极短临界区 (" << THREADS << " 线程 x " << ITERS << " = " << TOTAL << " ops) ---\n";

    print_row("rare::Mutex",
              bench_exclusive_sync<rare::Mutex>(ROUNDS, THREADS, ITERS,
                                                [](rare::Mutex& m, uint64_t& c, uint64_t) {
                                                    rare::Mutex::Lock lk(&m);
                                                    ++c;
                                                }),
              TOTAL);
    print_row("std::mutex (对照)",
              bench_exclusive_sync<std::mutex>(ROUNDS, THREADS, ITERS,
                                               [](std::mutex& m, uint64_t& c, uint64_t) {
                                                   std::lock_guard<std::mutex> lk(m);
                                                   ++c;
                                               }),
              TOTAL);
    print_row("rare::Spinlock",
              bench_exclusive_sync<rare::Spinlock>(ROUNDS, THREADS, ITERS,
                                                   [](rare::Spinlock& m, uint64_t& c, uint64_t) {
                                                       rare::Spinlock::Lock lk(&m);
                                                       ++c;
                                                   }),
              TOTAL);
    print_row("rare::CASLock",
              bench_exclusive_sync<rare::CASLock>(ROUNDS, THREADS, ITERS,
                                                  [](rare::CASLock& m, uint64_t& c, uint64_t) {
                                                      rare::CASLock::Lock lk(&m);
                                                      ++c;
                                                  }),
              TOTAL);
}

/// [3] 读多写少场景（7 读 + 1 写，每线程 10 万次，读临界区含轻量只读运算）
static void bench_read_heavy() {
    constexpr int ROUNDS = 5;
    constexpr int READERS = 7;
    constexpr int ITERS = 100000;
    constexpr uint64_t TOTAL = static_cast<uint64_t>(READERS + 1) * ITERS;
    std::cout << "\n--- [3] 读多写少场景 (" << READERS << " 读 + 1 写, 各 " << ITERS << " = " << TOTAL << " ops) ---\n";

    auto run_rw = [&](auto read_fn, auto write_fn) {
        return run_rounds(ROUNDS, [&]() -> double {
            uint64_t shared_val = 0;
            std::atomic<uint64_t> sink{0};
            std::atomic<int> ready{0};
            std::atomic<bool> go{false};
            std::atomic<int> done{0};

            std::vector<std::thread> pool;
            pool.reserve(READERS + 1);
            for (int i = 0; i < READERS; ++i) {
                pool.emplace_back([&]() {
                    ready.fetch_add(1, std::memory_order_release);
                    while (!go.load(std::memory_order_acquire)) {
                        std::this_thread::yield();
                    }
                    uint64_t acc = 0;
                    for (int k = 0; k < ITERS; ++k) {
                        acc += read_fn(shared_val);
                    }
                    sink.fetch_add(acc, std::memory_order_relaxed);
                    done.fetch_add(1, std::memory_order_release);
                });
            }
            pool.emplace_back([&]() {
                ready.fetch_add(1, std::memory_order_release);
                while (!go.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
                for (int k = 0; k < ITERS; ++k) {
                    write_fn(shared_val);
                }
                done.fetch_add(1, std::memory_order_release);
            });

            while (ready.load(std::memory_order_acquire) < READERS + 1) {
                std::this_thread::yield();
            }
            auto t0 = Clock::now();
            go.store(true, std::memory_order_release);
            while (done.load(std::memory_order_acquire) < READERS + 1) {
                std::this_thread::yield();
            }
            auto t1 = Clock::now();

            for (auto& t: pool) {
                t.join();
            }
            RARE_ASSERT(shared_val == ITERS);
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        });
    };

    {
        rare::RWMutex rw;
        print_row("rare::RWMutex",
                  run_rw(
                          [&](const uint64_t& v) {
                              rare::RWMutex::ReadLock lk(&rw);
                              return do_work(v, 16);
                          },
                          [&](uint64_t& v) {
                              rare::RWMutex::WriteLock lk(&rw);
                              ++v;
                          }),
                  TOTAL);
    }
    {
        std::shared_mutex sm;
        print_row("std::shared_mutex(对照)",
                  run_rw(
                          [&](const uint64_t& v) {
                              std::shared_lock<std::shared_mutex> lk(sm);
                              return do_work(v, 16);
                          },
                          [&](uint64_t& v) {
                              std::unique_lock<std::shared_mutex> lk(sm);
                              ++v;
                          }),
                  TOTAL);
    }
    {
        rare::Mutex m;
        print_row("rare::Mutex (全互斥对照)",
                  run_rw(
                          [&](const uint64_t& v) {
                              rare::Mutex::Lock lk(&m);
                              return do_work(v, 16);
                          },
                          [&](uint64_t& v) {
                              rare::Mutex::Lock lk(&m);
                              ++v;
                          }),
                  TOTAL);
    }
}

/// [4] 中等临界区竞争（4 线程 x 5 万次，临界区内做 ~100ns 计算，观察自旋锁 vs 互斥锁拐点）
static void bench_medium_critical_section() {
    constexpr int ROUNDS = 5;
    constexpr int THREADS = 4;
    constexpr int ITERS = 50000;
    constexpr uint64_t TOTAL = static_cast<uint64_t>(THREADS) * ITERS;
    std::cout << "\n--- [4] 中等临界区竞争 (" << THREADS << " 线程 x " << ITERS << " = " << TOTAL
              << " ops, 临界区含运算) ---\n";

    std::atomic<uint64_t> sink{0};
    auto make_op = [&](auto lock_guard_fn) {
        return [&, lock_guard_fn](auto& m, uint64_t& c, uint64_t seed) {
            uint64_t r = lock_guard_fn(m, c, seed);
            if (r == 0xdeadbeefULL) {
                sink.fetch_add(r, std::memory_order_relaxed);
            }
        };
    };

    print_row("rare::Mutex",
              bench_exclusive_sync<rare::Mutex>(ROUNDS, THREADS, ITERS,
                                                make_op([](rare::Mutex& m, uint64_t& c, uint64_t s) {
                                                    rare::Mutex::Lock lk(&m);
                                                    ++c;
                                                    return do_work(s + c, 48);
                                                })),
              TOTAL);
    print_row("std::mutex (对照)",
              bench_exclusive_sync<std::mutex>(ROUNDS, THREADS, ITERS,
                                               make_op([](std::mutex& m, uint64_t& c, uint64_t s) {
                                                   std::lock_guard<std::mutex> lk(m);
                                                   ++c;
                                                   return do_work(s + c, 48);
                                               })),
              TOTAL);
    print_row("rare::Spinlock",
              bench_exclusive_sync<rare::Spinlock>(ROUNDS, THREADS, ITERS,
                                                   make_op([](rare::Spinlock& m, uint64_t& c, uint64_t s) {
                                                       rare::Spinlock::Lock lk(&m);
                                                       ++c;
                                                       return do_work(s + c, 48);
                                                   })),
              TOTAL);
    print_row("rare::CASLock",
              bench_exclusive_sync<rare::CASLock>(ROUNDS, THREADS, ITERS,
                                                  make_op([](rare::CASLock& m, uint64_t& c, uint64_t s) {
                                                      rare::CASLock::Lock lk(&m);
                                                      ++c;
                                                      return do_work(s + c, 48);
                                                  })),
              TOTAL);
}

int main() {
    std::cout << "=======================================================================================\n";
    std::cout << "  rare::Mutex 模块基准测试 (__cplusplus=" << __cplusplus << ")\n";
    std::cout << "  sizeof: Mutex=" << sizeof(rare::Mutex) << "B, RWMutex=" << sizeof(rare::RWMutex)
              << "B, Spinlock=" << sizeof(rare::Spinlock) << "B, CASLock=" << sizeof(rare::CASLock) << "B\n";
    std::cout << "=======================================================================================\n";
    bench_uncontended();
    bench_high_contention_short();
    bench_read_heavy();
    bench_medium_critical_section();
    return 0;
}
