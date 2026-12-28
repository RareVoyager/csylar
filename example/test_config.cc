#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <iomanip>
#include <iostream>
#include <list>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "config.h"
#include "logger.h"
#include "macro.h"

using Clock = std::chrono::steady_clock;

// ============================================================================
// 自定义结构体特化（跨分支 C++17 / C++20 通用）
// ============================================================================
struct Person {
    std::string name;
    int age = 0;
    uint8_t sex = 0;

    bool operator==(const Person& oth) const {
        return name == oth.name && age == oth.age && sex == oth.sex;
    }
    bool operator!=(const Person& oth) const {
        return !(*this == oth);
    }
    bool operator<(const Person& oth) const {
        if (name != oth.name) return name < oth.name;
        if (age != oth.age) return age < oth.age;
        return sex < oth.sex;
    }
};

namespace rare {
    template<>
    class LexicalCast<std::string, Person> {
    public:
        Person operator()(const std::string& v) {
            YAML::Node node = YAML::Load(v);
            Person p;
            if (!node.IsMap()) {
                return p;
            }
            p.name = node["name"].as<std::string>("");
            p.age = node["age"].as<int>(0);
            p.sex = static_cast<uint8_t>(node["sex"].as<int>(0));
            return p;
        }
    };

    template<>
    class LexicalCast<Person, std::string> {
    public:
        std::string operator()(const Person& p) {
            YAML::Node node;
            node["name"] = p.name;
            node["age"] = p.age;
            node["sex"] = static_cast<int>(p.sex);
            return YAML::Dump(node);
        }
    };
}// namespace rare

// ============================================================================
// 一、功能正确性、热更新回调与历史 Bug 回归检测
// ============================================================================
static void test_correctness_and_bugs() {
    std::cout << "\n[一、功能正确性与历史 Bug 回归测试]\n";

    auto root_logger = RARE_LOG_ROOT();
    auto old_level = root_logger->getLevel();
    // 屏蔽内部重复 Lookup / 预期负向测试的日志刷屏，保持对比输出干净
    root_logger->setLevel(rare::LogLevel::FATAL);

    // 1. 基础标量 + 序列/集合容器 + 自定义结构体加载
    auto cfg_port = rare::Config::Lookup("test.system.port", 8080, "port");
    auto cfg_ratio = rare::Config::Lookup("test.system.ratio", 1.5, "ratio");
    auto cfg_name = rare::Config::Lookup("test.system.name", std::string("init"), "name");
    auto cfg_vec = rare::Config::Lookup("test.system.int_vec", std::vector<int>{1, 2, 3}, "vec");
    auto cfg_list = rare::Config::Lookup("test.system.int_list", std::list<int>{1, 2}, "list");
    auto cfg_set = rare::Config::Lookup("test.system.int_set", std::set<int>{1, 2}, "set");
    auto cfg_uset = rare::Config::Lookup("test.system.int_uset", std::unordered_set<int>{1}, "uset");
    auto cfg_user = rare::Config::Lookup("test.class.user", Person{"nobody", 0, 0}, "person");

    // 2. 监听器回调（验证变更触发、同值去重、删除监听、并发注册 ID 安全）
    int cb_fired = 0;
    int last_old = 0, last_new = 0;
    uint64_t cb_id = cfg_port->addListener([&](const int& o, const int& n) {
        ++cb_fired;
        last_old = o;
        last_new = n;
    });

    YAML::Node doc = YAML::Load(R"(
test:
  system:
    port: 9090
    ratio: 3.14159
    name: "csylar modern config"
    int_vec: [10, 20, 30, 40]
    int_list: [2, 4, 6, 8]
    int_set: [114, 6, 9, 6, 3]
    int_uset: [7, 8, 9]
  class:
    user:
      name: "chen"
      age: 24
      sex: 1
)");
    rare::Config::LoadFromYaml(doc);

    RARE_ASSERT(cfg_port->getValue() == 9090);
    RARE_ASSERT(std::abs(cfg_ratio->getValue() - 3.14159) < 1e-9);
    RARE_ASSERT(cfg_name->getValue() == "csylar modern config");
    RARE_ASSERT((cfg_vec->getValue() == std::vector<int>{10, 20, 30, 40}));
    RARE_ASSERT((cfg_list->getValue() == std::list<int>{2, 4, 6, 8}));
    RARE_ASSERT((cfg_set->getValue() == std::set<int>{3, 6, 9, 114}));
    RARE_ASSERT((cfg_uset->getValue() == std::unordered_set<int>{7, 8, 9}));
    RARE_ASSERT((cfg_user->getValue() == Person{"chen", 24, 1}));

    // 验证回调精确触发 1 次，相同值不重复触发，删除后不再触发
    RARE_ASSERT(cb_fired == 1 && last_old == 8080 && last_new == 9090);
    cfg_port->setValue(9090);
    RARE_ASSERT(cb_fired == 1);
    cfg_port->delListener(cb_id);
    cfg_port->setValue(9091);
    RARE_ASSERT(cb_fired == 1);

    std::cout << "  [基础功能] PASS: 标量 / vector / list / set / unordered_set / Person / 热更新回调全部正确\n";

#if __cplusplus >= 202002L
    // C++20 专属验证：Concepts 自动扩展支持 std::deque + YAML bool("true"/"false") 直读
    auto cfg_deque = rare::Config::Lookup("test.cxx20.deque", std::deque<int>{1}, "c++20 concept deque");
    auto cfg_bool = rare::Config::Lookup("test.cxx20.keepalive", false, "yaml bool");
    rare::Config::LoadFromYaml(YAML::Load("test:\n  cxx20:\n    deque: [5, 10, 15]\n    keepalive: true\n"));
    RARE_ASSERT((cfg_deque->getValue() == std::deque<int>{5, 10, 15}));
    RARE_ASSERT(cfg_bool->getValue() == true);
    std::cout << "  [C++20扩展] PASS: Concept 自动支持 std::deque<int> 且 YAML bool(true/false) 直读正常\n";
#endif

    // 3. 历史 Bug 回归检测 1：std::map<std::string, int> 反序列化（旧版错写了 YAML::Dump(it->first)）
    {
        auto cfg_map = rare::Config::Lookup("test.bug.int_map",
                                            std::map<std::string, int>{{"init", 0}}, "map bug check");
        bool ok = cfg_map->fromString("a: 10\nbbb: 1000\ncaq: 2554\nyyq: 2663\n");
        const auto m = cfg_map->getValue();
        if (ok && m.size() == 4 && m.at("a") == 10 && m.at("bbb") == 1000 &&
            m.at("caq") == 2554 && m.at("yyq") == 2663) {
            std::cout << "  [Bug回归-1] PASS: std::map<string, int> 反序列化正常 (it->second)\n";
        } else {
            std::cout << "  [Bug回归-1] FAIL(复现旧版Bug): map 反序列化错读 it->first，导致解析失败!\n";
        }
    }

    // 4. 历史 Bug 回归检测 2：std::set<Person> 结构体集合往返（旧版多套了一层 YAML::Dump）
    {
        std::set<Person> orig{{"alice", 20, 0}, {"bob", 25, 1}};
        std::string dumped = rare::LexicalCast<std::set<Person>, std::string>()(orig);
        std::set<Person> restored = rare::LexicalCast<std::string, std::set<Person>>()(dumped);
        if (restored == orig) {
            std::cout << "  [Bug回归-2] PASS: std::set<Person> 序列化/反序列化往返一致\n";
        } else {
            std::cout << "  [Bug回归-2] FAIL(复现旧版Bug): set 序列化双重 YAML::Dump 导致结构体字段丢失!\n";
        }
    }

    root_logger->setLevel(old_level);
}

// ============================================================================
// 二、跨分支性能基准工具（预热 + 多轮中位数）
// ============================================================================
struct BenchStats {
    double med_ms = 0;
    double avg_ms = 0;
    double min_ms = 0;
    double max_ms = 0;
};

template<class Fn>
static BenchStats measure_rounds(int rounds, Fn&& fn) {
    (void)fn();// 预热 1 轮
    std::vector<double> samples;
    samples.reserve(rounds);
    for (int i = 0; i < rounds; ++i) {
        samples.push_back(fn());
    }
    std::sort(samples.begin(), samples.end());
    double sum = std::accumulate(samples.begin(), samples.end(), 0.0);
    return {samples[samples.size() / 2], sum / samples.size(), samples.front(), samples.back()};
}

static void print_bench(const char* title, const BenchStats& s, uint64_t total_ops, const char* unit) {
    double us_per_op = (s.med_ms * 1000.0) / static_cast<double>(total_ops);
    double throughput = static_cast<double>(total_ops) / (s.med_ms / 1000.0);
    std::cout << "\n[" << title << "]\n"
              << std::fixed << std::setprecision(3)
              << "  median = " << s.med_ms << " ms | avg = " << s.avg_ms
              << " ms | min = " << s.min_ms << " ms | max = " << s.max_ms << " ms\n"
              << "  per_op = " << us_per_op << " us/" << unit
              << " | throughput = " << static_cast<uint64_t>(throughput) << " " << unit << "/s\n";
}

static void test_benchmarks() {
    constexpr int ROUNDS = 7;

    auto root_logger = RARE_LOG_ROOT();
    auto old_level = root_logger->getLevel();
    root_logger->setLevel(rare::LogLevel::FATAL);

    // 准备测试数据：2000 个整数 & 1000 个浮点数
    constexpr int INT_COUNT = 2000;
    std::vector<int> src_ints(INT_COUNT);
    for (int i = 0; i < INT_COUNT; ++i) {
        src_ints[i] = (i % 2 == 0) ? (i * 137 + 42) : -(i * 97 + 13);
    }
    const std::string yaml_ints = rare::LexicalCast<std::vector<int>, std::string>()(src_ints);

    constexpr int DBL_COUNT = 1000;
    std::vector<double> src_dbls(DBL_COUNT);
    for (int i = 0; i < DBL_COUNT; ++i) {
        src_dbls[i] = (i - 500) * 3.1415926535 + 0.123456;
    }

    // [1] vector<int> 反序列化 (fromString: 2000 ints x 40 = 80,000 elem)
    {
        constexpr int ITERS = 40;
        std::atomic<int64_t> sink{0};
        auto s = measure_rounds(ROUNDS, [&]() {
            auto t0 = Clock::now();
            int64_t sum = 0;
            for (int k = 0; k < ITERS; ++k) {
                auto v = rare::LexicalCast<std::string, std::vector<int>>()(yaml_ints);
                sum += v.front() + v.back() + static_cast<int64_t>(v.size());
            }
            sink.fetch_add(sum, std::memory_order_relaxed);
            auto t1 = Clock::now();
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        });
        print_bench("1. vector<int> YAML 反序列化 (2000 ints x 40 = 8万元素)", s, INT_COUNT * ITERS, "elem");
    }

    // [2] vector<int> 序列化 (toString: 2000 ints x 40 = 80,000 elem)
    {
        constexpr int ITERS = 40;
        std::atomic<size_t> sink{0};
        auto s = measure_rounds(ROUNDS, [&]() {
            auto t0 = Clock::now();
            size_t total_len = 0;
            for (int k = 0; k < ITERS; ++k) {
                std::string out = rare::LexicalCast<std::vector<int>, std::string>()(src_ints);
                total_len += out.size();
            }
            sink.fetch_add(total_len, std::memory_order_relaxed);
            auto t1 = Clock::now();
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        });
        print_bench("2. vector<int> YAML 序列化 (2000 ints x 40 = 8万元素)", s, INT_COUNT * ITERS, "elem");
    }

    // [3] vector<double> 浮点序列化 + 反序列化往返 (1000 doubles x 25 = 25,000 elem)
    {
        constexpr int ITERS = 25;
        std::atomic<size_t> sink{0};
        auto s = measure_rounds(ROUNDS, [&]() {
            auto t0 = Clock::now();
            size_t acc = 0;
            for (int k = 0; k < ITERS; ++k) {
                std::string dumped = rare::LexicalCast<std::vector<double>, std::string>()(src_dbls);
                auto restored = rare::LexicalCast<std::string, std::vector<double>>()(dumped);
                acc += restored.size() + dumped.size();
            }
            sink.fetch_add(acc, std::memory_order_relaxed);
            auto t1 = Clock::now();
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        });
        print_bench("3. vector<double> YAML 往返序列化+反序列化 (1000 doubles x 25)", s, DBL_COUNT * ITERS, "elem");
    }

    // [4] Config::LoadFromYaml 多容器配置树端到端热重载 (200 次完整树加载)
    {
        auto b_port = rare::Config::Lookup("bench.srv.port", 8000, "");
        auto b_rate = rare::Config::Lookup("bench.srv.rate", 0.5, "");
        auto b_host = rare::Config::Lookup("bench.srv.host", std::string("127.0.0.1"), "");
        auto b_vec = rare::Config::Lookup("bench.srv.ports", std::vector<int>{}, "");
        auto b_set = rare::Config::Lookup("bench.srv.tags", std::set<int>{}, "");
        auto b_usr = rare::Config::Lookup("bench.srv.admin", Person{}, "");
        (void)b_port; (void)b_rate; (void)b_host; (void)b_vec; (void)b_set; (void)b_usr;

        auto make_tree = [](int base) {
            std::ostringstream oss;
            oss << "bench:\n  srv:\n"
                << "    port: " << (8000 + base) << "\n"
                << "    rate: " << (1.25 + base * 0.1) << "\n"
                << "    host: \"192.168.2." << base << "\"\n"
                << "    ports: [";
            for (int i = 0; i < 64; ++i) {
                if (i) oss << ", ";
                oss << (base * 100 + i);
            }
            oss << "]\n    tags: [";
            for (int i = 0; i < 64; ++i) {
                if (i) oss << ", ";
                oss << (i * 3 + base);
            }
            oss << "]\n    admin:\n      name: \"admin_" << base << "\"\n      age: " << (20 + base) << "\n      sex: 1\n";
            return YAML::Load(oss.str());
        };
        YAML::Node tree_a = make_tree(1);
        YAML::Node tree_b = make_tree(2);

        constexpr int RELOADS = 200;
        auto s = measure_rounds(ROUNDS, [&]() {
            auto t0 = Clock::now();
            for (int i = 0; i < RELOADS; ++i) {
                rare::Config::LoadFromYaml((i & 1) ? tree_a : tree_b);
            }
            auto t1 = Clock::now();
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        });
        RARE_ASSERT(b_vec->getValue().size() == 64 && b_set->getValue().size() == 64);
        print_bench("4. LoadFromYaml 端到端多容器热重载 (200 次配置树更新)", s, RELOADS, "reload");
    }

    // [5] 8 线程并发只读 Config::Lookup<int>(name) + getValue() (8 x 20万 = 160万次)
    //     对比 stage2-extras 单参 Lookup 误用独占 WriteLock vs master 共享 ReadLock
    {
        constexpr int THREADS = 8;
        constexpr int ITERS_PER_THREAD = 200000;
        auto target = rare::Config::Lookup("bench.concurrent.port", 8088, "");
        RARE_ASSERT(target != nullptr);

        auto s = measure_rounds(ROUNDS, [&]() {
            std::atomic<int> ready{0};
            std::atomic<bool> go{false};
            std::atomic<int> done{0};
            std::atomic<int64_t> sink{0};

            std::vector<std::thread> pool;
            pool.reserve(THREADS);
            for (int t = 0; t < THREADS; ++t) {
                pool.emplace_back([&]() {
                    ready.fetch_add(1, std::memory_order_release);
                    while (!go.load(std::memory_order_acquire)) {
                        std::this_thread::yield();
                    }
                    int64_t local_sum = 0;
                    for (int k = 0; k < ITERS_PER_THREAD; ++k) {
                        auto var = rare::Config::Lookup<int>("bench.concurrent.port");
                        local_sum += var->getValue();
                    }
                    sink.fetch_add(local_sum, std::memory_order_relaxed);
                    done.fetch_add(1, std::memory_order_release);
                });
            }

            while (ready.load(std::memory_order_acquire) < THREADS) {
                std::this_thread::yield();
            }
            auto t0 = Clock::now();
            go.store(true, std::memory_order_release);
            while (done.load(std::memory_order_acquire) < THREADS) {
                std::this_thread::yield();
            }
            auto t1 = Clock::now();

            for (auto& th: pool) {
                th.join();
            }
            RARE_ASSERT(sink.load() == static_cast<int64_t>(THREADS) * ITERS_PER_THREAD * 8088);
            return std::chrono::duration<double, std::milli>(t1 - t0).count();
        });
        print_bench("5. 8 线程并发只读 Config::Lookup<int> + getValue (160万次)", s,
                    static_cast<uint64_t>(THREADS) * ITERS_PER_THREAD, "lookup");
    }

    root_logger->setLevel(old_level);
}

int main() {
    std::cout << "\n====================================================================\n"
              << "  rare::Config 功能与性能基准 (__cplusplus=" << __cplusplus << ")\n"
              << "====================================================================\n";

    test_correctness_and_bugs();
    test_benchmarks();

    std::cout << "\n====================================================================\n";
    return 0;
}
