#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "hook.h"
#include "iomanager.h"
#include "logger.h"
#include "util.h"


auto g_logger = RARE_LOG_ROOT();

int sock = 0;

void test_fiber() {
    RARE_LOG_INFO(g_logger) << "test_fiber sock=" << sock;

    // sleep(3);

    // close(sock);
    // rare::IOManager::GetThis()->cancelAll(sock);

    sock = socket(AF_INET, SOCK_STREAM, 0);
    fcntl(sock, F_SETFL, O_NONBLOCK);

    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(8089);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr.s_addr);

    if (!connect(sock, (const sockaddr*)&addr, sizeof(addr))) {
    } else if (errno == EINPROGRESS) {
        RARE_LOG_INFO(g_logger) << "add event errno=" << errno << " " << strerror(errno);
        rare::IOManager::GetThis()->addEvent(sock, rare::IOManager::READ, []() {
            RARE_LOG_INFO(g_logger) << "read callback";
        });
        rare::IOManager::GetThis()->addEvent(sock, rare::IOManager::WRITE, []() {
            RARE_LOG_INFO(g_logger) << "write callback";
            // close(sock);
            rare::IOManager::GetThis()->cancelEvent(sock, rare::IOManager::READ);
            close(sock);
        });
    } else {
        RARE_LOG_INFO(g_logger) << "else " << errno << " " << strerror(errno);
    }
}


void say_hello() {
    RARE_LOG_INFO(g_logger) << "hello world";
}
void test1() {
    // std::cout << "EPOLLIN=" << EPOLLIN << " EPOLLOUT=" << EPOLLOUT << std::endl;
    rare::IOManager iom(2, true, "IOM");
    for (int i = 0; i < 100; i++) {
        iom.schedule(&say_hello);
    }
}

rare::Timer::ptr s_timer;
void test_timer() {
    rare::IOManager iom(1, true, "chen");
    s_timer = iom.addTimer(
            100,
            []() {
                static int i = 0;
                RARE_LOG_INFO(g_logger) << "hello timer i=" << i;
                if (++i == 3) {
                    // s_timer->reset(2000, true);
                    s_timer->cancel();
                }
            },
            true);
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通任务1";
    });
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通任务2";
    });
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通任务3";
    });
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通任务4";
    });
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通任务5";
    });
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通任务6";
    });
}

void test2() {
    using namespace std::chrono_literals;
    rare::IOManager iom(1, true, "chen");


    iom.addTimer(
            3000,
            []() {
                RARE_LOG_INFO(g_logger) << "定时器任务完成";
            },
            false);
    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "普通耗时任务完成";
    });
}
// 下方是可以独立选择运行的学习 demo；上方原有测试函数保留。
// 编译：cmake --build build/debug --target test_iomanager -j2
// 列表：./build/debug/example/test_iomanager --help
// 全部：timeout 60s ./build/debug/example/test_iomanager all
// 每个 demo 都在 IOManager 完成析构 / 工作线程退出后检查结果。
namespace {
    using namespace std::chrono_literals;

    const char* g_demo_name = "";
    std::chrono::steady_clock::time_point g_demo_start;

    void demo_log(const std::string& message) {
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - g_demo_start).count();
        // 原有日志前缀包含线程 ID、线程名和 Fiber ID；这里补充相对毫秒数。
        RARE_LOG_INFO(g_logger) << "[" << g_demo_name << " +" << elapsed << "ms] " << message;
    }

    // 使用项目已解析的原生 nanosleep 指针，绕开 hook，真正阻塞当前 OS 线程。
    // 不使用忙循环消耗 CPU，也不改变线程的 hook 开关。
    void block_thread_for_5s() {
        timespec remaining{5, 0};
        while (nanosleep_f(&remaining, &remaining) != 0) {
            if (errno != EINTR) {
                throw std::runtime_error("原生 nanosleep 失败");
            }
        }
    }

    // 1. 当前线程占唯一名额：schedule 只入队，析构中的 stop 才进入调度。
    // 预期：提交结束 -> 普通任务1 -> 普通任务2 -> 析构返回。
    bool demo_tasks() {
        std::vector<int> order;
        bool queued_only = false;
        {
            rare::IOManager iom(1, true, "tasks");
            iom.schedule([&]() {
                order.push_back(1);
                demo_log("普通任务1完成");
            });
            iom.schedule([&]() {
                order.push_back(2);
                demo_log("普通任务2完成");
            });
            queued_only = order.empty();
            demo_log("提交结束：任务尚未执行，接下来离开 iom 作用域");
        }
        demo_log("iom 析构返回：两个任务均已完成");
        return queued_only && order == std::vector<int>({1, 2});
    }

    // 2. 没有普通任务，idle 用最近到期时间作为 epoll_wait 的超时。
    // 预期：约 +1000ms 打印一次，然后自动退出。
    bool demo_timer_once() {
        int calls = 0;
        {
            rare::IOManager iom(1, true, "once");
            iom.addTimer(1000, [&]() {
                ++calls;
                demo_log("单次定时器完成");
            });
        }
        return calls == 1;
    }

    // 3. 循环定时器：每次到期重新入集合，第3次主动 cancel 后才能退出。
    // 预期：约 +500 / +1000 / +1500ms 打印，共3次。
    bool demo_timer_repeat() {
        rare::Timer::ptr timer;
        int calls = 0;
        bool cancelled = false;
        {
            rare::IOManager iom(1, true, "repeat");
            timer = iom.addTimer(500, [&]() {
                demo_log("循环定时器，第" + std::to_string(++calls) + "次");
                if (calls == 3) {
                    cancelled = timer->cancel();
                    demo_log("取消循环定时器");
                }
            }, true);
        }
        // iom 已销毁后不再调用 timer 的 cancel/reset/refresh。
        return calls == 3 && cancelled;
    }

    // 4. 单线程 + sleep hook：耗时任务先开始，但在 sleep_for 处挂起。
    // 预期：约 +3000ms 定时器完成 -> 约 +5000ms 普通任务完成。
    bool demo_sleep_hook() {
        std::vector<int> order;
        {
            rare::IOManager iom(1, true, "hook");
            iom.addTimer(3000, [&]() {
                order.push_back(1);
                demo_log("3秒定时器完成");
            });
            iom.schedule([&]() {
                demo_log("普通任务开始：sleep_for(5s) 会让出协程");
                std::this_thread::sleep_for(5s);
                order.push_back(2);
                demo_log("5秒普通任务完成");
            });
        }
        return order == std::vector<int>({1, 2});
    }

    // 5、6. 单线程 + 真正阻塞：交换添加顺序，比较最终执行顺序。
    // 两种顺序均预期：约 +5000ms 普通任务完成 -> 已超时的定时器完成。
    bool demo_blocking(bool timer_first) {
        std::vector<int> order;
        {
            rare::IOManager iom(1, true, "block");
            auto on_timer = [&]() {
                order.push_back(1);
                demo_log("3秒定时器完成：因为线程被占用，已经延迟");
            };
            auto work = [&]() {
                demo_log("普通任务开始：原生 nanosleep 连续阻塞线程5秒");
                block_thread_for_5s();
                order.push_back(2);
                demo_log("5秒普通任务完成");
            };
            if (timer_first) {
                iom.addTimer(3000, on_timer);
                iom.schedule(work);
            } else {
                iom.schedule(work);
                iom.addTimer(3000, on_timer);
            }
        }
        return order == std::vector<int>({2, 1});
    }

    bool demo_block_timer_first() {
        return demo_blocking(true);
    }

    bool demo_block_task_first() {
        return demo_blocking(false);
    }

    // 7. 明确创建2个工作线程（use_caller=false），避免混淆线程名额。
    // 一个线程真正阻塞5秒，另一个仍能处理3秒定时器。
    bool demo_multi_thread() {
        std::atomic<int> sequence{0};
        std::atomic<int> timer_position{0};
        std::atomic<int> work_position{0};
        std::atomic<pid_t> timer_tid{0};
        std::atomic<pid_t> work_tid{0};
        {
            rare::IOManager iom(2, false, "multi");
            iom.addTimer(3000, [&]() {
                timer_tid = rare::GetThreadId();
                timer_position = ++sequence;
                demo_log("3秒定时器完成：由另一个工作线程执行");
            });
            iom.schedule([&]() {
                work_tid = rare::GetThreadId();
                demo_log("普通任务开始：当前工作线程真正阻塞5秒");
                block_thread_for_5s();
                work_position = ++sequence;
                demo_log("5秒普通任务完成");
            });
        }
        return timer_position == 1 && work_position == 2 && timer_tid != work_tid;
    }

    bool make_nonblocking_pipe(int (&fds)[2]) {
        if (::pipe(fds) != 0) {
            demo_log("pipe 创建失败");
            return false;
        }
        int flags = ::fcntl(fds[0], F_GETFL, 0);
        if (flags == -1 || ::fcntl(fds[0], F_SETFL, flags | O_NONBLOCK) == -1) {
            ::close(fds[0]);
            ::close(fds[1]);
            demo_log("设置管道读端非阻塞失败");
            return false;
        }
        return true;
    }

    // 8. 业务管道 READ 就绪：走 idle 中 FdContext / triggerEvent 分支。
    // 定时器只负责写入；READ 回调才真正读取数据，并按 ET 要求读到 EAGAIN。
    bool demo_io_read() {
        int fds[2];
        if (!make_nonblocking_pipe(fds)) {
            return false;
        }
        bool received = false;
        bool written = false;
        bool timed_out = false;
        // 回调在 iom 析构的 stop 中运行，引用的局部变量必须活得比 iom 久。
        rare::Timer::ptr watchdog;
        {
            rare::IOManager iom(1, true, "read");
            if (iom.addEvent(fds[0], rare::IOManager::READ, [&]() {
                    std::string data;
                    char buffer[64];
                    ssize_t n = 0;
                    while (true) {
                        n = ::read(fds[0], buffer, sizeof(buffer));
                        if (n > 0) {
                            data.append(buffer, n);
                        } else if (n < 0 && errno == EINTR) {
                            continue;
                        } else {
                            break;
                        }
                    }
                    received = data == "hello" && n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
                    watchdog->cancel();
                    demo_log("READ回调执行，读到：" + data);
                }) == 0) {
                // 防止写入失败或事件未触发时，演示程序一直等待该 READ。
                watchdog = iom.addTimer(1500, [&]() {
                    timed_out = true;
                    demo_log("READ等待超时，取消等待并使检查失败");
                    iom.cancelEvent(fds[0], rare::IOManager::READ);
                });
                iom.addTimer(200, [&]() {
                    demo_log("定时器回调写入管道：hello");
                    written = ::write(fds[1], "hello", 5) == 5;
                    if (!written) {
                        iom.cancelEvent(fds[0], rare::IOManager::READ);
                    }
                });
            }
        }
        ::close(fds[0]);
        ::close(fds[1]);
        return received && written && !timed_out;
    }

    // 9. 没有写入任何数据，比较 delEvent 与 cancelEvent。
    // delEvent：只移除等待；cancelEvent：移除等待，并把关联回调入队。
    bool demo_io_cancel() {
        int fds[2];
        if (!make_nonblocking_pipe(fds)) {
            return false;
        }
        int callbacks = 0;
        bool ok = true;
        for (bool cancel : {false, true}) {
            {
                rare::IOManager iom(1, true, cancel ? "cancel" : "delete");
                int rt = iom.addEvent(fds[0], rare::IOManager::READ, [&]() {
                    ++callbacks;
                    demo_log("READ回调执行：这是取消触发，并没有管道数据");
                });
                if (rt != 0) {
                    ok = false;
                } else {
                    iom.addTimer(100, [&, cancel]() {
                        demo_log(cancel ? "调用 cancelEvent(READ)" : "调用 delEvent(READ)");
                        bool removed = cancel ? iom.cancelEvent(fds[0], rare::IOManager::READ)
                                              : iom.delEvent(fds[0], rare::IOManager::READ);
                        ok = removed && ok;
                        if (!removed) {
                            iom.cancelAll(fds[0]);
                        }
                    });
                }
            }
            ok = (callbacks == (cancel ? 1 : 0)) && ok;
        }
        ::close(fds[0]);
        ::close(fds[1]);
        return ok;
    }

    struct DemoCase {
        const char* name;
        const char* description;
        bool (*run)();
    };

    const DemoCase kDemos[] = {
            {"tasks", "单线程普通任务入队、析构调度、回调执行顺序", demo_tasks},
            {"timer-once", "1秒单次定时器，回调完成后自动退出", demo_timer_once},
            {"timer-repeat", "500毫秒循环定时器，触发3次后取消", demo_timer_repeat},
            {"sleep-hook", "单线程：3秒定时器先于 sleep_for(5s) 完成", demo_sleep_hook},
            {"block-timer-first", "先添加定时器，再添加真正阻塞5秒的任务", demo_block_timer_first},
            {"block-task-first", "先添加真正阻塞5秒的任务，再添加定时器", demo_block_task_first},
            {"multi-thread", "2个工作线程：真正阻塞5秒时仍处理3秒定时器", demo_multi_thread},
            {"io-read", "业务管道可读：epoll -> triggerEvent -> schedule -> run", demo_io_read},
            {"io-cancel", "对比 delEvent 不触发回调、cancelEvent 触发回调", demo_io_cancel},
    };

    void print_demo_help(const char* program) {
        std::cout << "用法：" << program << " [demo名称|all|--help]\n"
                  << "不带参数默认运行 tasks；每项打印 PASS/FAIL，并用退出码表示结果。\n"
                  << "例如：timeout 15s " << program << " sleep-hook\n";
        for (const auto& demo : kDemos) {
            std::cout << "  " << demo.name << "\t" << demo.description << '\n';
        }
        std::cout << "  all\t依次运行全部9项；耗时约25秒，建议外层 timeout 60s\n";
    }
}// namespace

int main(int argc, char** argv) {
    std::string selected = argc > 1 ? argv[1] : "tasks";
    if (argc > 2 || selected == "--help" || selected == "-h") {
        print_demo_help(argv[0]);
        return argc > 2 ? 2 : 0;
    }
    int completed = 0;
    bool passed = true;
    for (const auto& demo : kDemos) {
        if (selected != "all" && selected != demo.name) {
            continue;
        }
        g_demo_name = demo.name;
        g_demo_start = std::chrono::steady_clock::now();
        demo_log(std::string("开始：") + demo.description);
        bool ok = demo.run();
        std::cout << (ok ? "PASS " : "FAIL ") << demo.name << std::endl;
        passed = ok && passed;
        ++completed;
    }
    if (completed == 0) {
        std::cerr << "未知 demo：" << selected << '\n';
        print_demo_help(argv[0]);
        return 2;
    }
    return passed ? 0 : 1;
}
