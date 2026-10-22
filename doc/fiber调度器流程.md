**以下代码仅保留便于理解流程的核心部分，省略了部分日志、断言和错误处理，保留了必要的说明注释。**
最近在看sylar老师的高性能服务器框架，最早是在2026年1月份在b站了解到的，但是当时完全没有了解过网络编程，无奈又看了黑马的教学。兜兜转转又准备毕设和其他的东西，这个项目就搁置了很久。最近上班没有太多事情，就想着重新了解一下这个框架。整体代码已经完成，但是很多东西第一次手写并不是很熟悉，就比如协程(Fiber)以及协程调度器(IOManager)，我当时并非看视频学习的，自以为功夫到家了因此基于源码来边写边学，没想到最后翻了大跟头。大概一个多月终于是对这块代码有一点头绪了。下面就分享一下自己的感悟吧。(图片由chatGPT Image2.5 生成, 学习途中应该首先感谢chatGPT老师的耐心指导)
## 模块关系图

![IOManager 模块关系图](./assert/iomanager_module_relation.png)

### 1.回调任务调度流程    

​    从一个最简单的例子讲起:

```cpp
#include "iomanager.h"
#include "logger.h"

static auto g_logger = RARE_LOG_ROOT();

void test_callback() {
    rare::IOManager iom(2, true, "chen");

    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "1普通任务完成";
    });

    iom.schedule([]() {
        RARE_LOG_INFO(g_logger) << "2普通任务完成";
    });
} // iom 析构：调用 stop()，完成剩余调度并等待工作线程退出

int main() {
    test_callback();
    return 0;
}
```

这里用到了调度器`IOManager`。首先从`IOManager`的构造函数讲起。`IOManager`继承自`Scheduler`和`TimerManager`，会先构造`Scheduler`和`TimerManager`，再执行`IOManager`的构造函数体。其中`Scheduler`比较关键。

```cpp
Scheduler(size_t threads = 1, bool use_caller = true, const std::string& name = "");
Scheduler::Scheduler(size_t threads, bool use_caller, const std::string& name) : m_name(name) {
	if (use_caller) {
        rare::Fiber::GetThis();
        --threads;
        t_scheduler = this;
        m_rootFiber.reset(new Fiber(std::bind(&Scheduler::run, this), 0, true));
        t_fiber = m_rootFiber.get();
        m_rootThread = rare::GetThreadId();
        m_threadIds.push_back(m_rootThread);
    } else {
        m_rootThread = -1;
    }
    m_threadCount = threads;
}
```

默认情况下（`use_caller = true`），调用构造函数的线程也会参与调度，称为调用线程（caller）；本例中它恰好是程序主线程。`Fiber::GetThis()`先确保调用线程的线程主协程存在，再额外创建根调度协程`m_rootFiber`，绑定的回调为`Scheduler::run()`。这里仅创建了根调度协程，还没有切进去执行。由于总线程数包含调用线程，额外创建的工作线程数量要减1，本例`iom(2, true, "chen")`因此会创建1个工作线程。创建完成`Scheduler`之后会创建`TimerManager`，这里不做赘述。下面讲解`IOManager`的初始化。

```cpp
IOManager(size_t threads = 1, bool use_caller = true, const std::string& name = "");
IOManager::IOManager(size_t threads, bool use_caller, const std::string& name)
        : Scheduler(threads, use_caller, name) {
        m_epfd = epoll_create1(EPOLL_CLOEXEC);
        int rt = pipe(m_tickleFds);
        epoll_event event;
        memset(&event, 0, sizeof(epoll_event));
        event.events = EPOLLIN | EPOLLET;
        event.data.fd = m_tickleFds[0];
        rt = fcntl(m_tickleFds[0], F_SETFL, O_NONBLOCK);
        rt = epoll_ctl(m_epfd, EPOLL_CTL_ADD, m_tickleFds[0], &event);
        contextResize(32);
        start();
    }
void Scheduler::start() {
    Mutex::Lock lock(&m_mutex);
    m_stopping = false;
    m_threads.resize(m_threadCount);
    for (size_t i = 0; i < m_threadCount; i++) {
        m_threads[i].reset(new Thread(std::bind(&Scheduler::run, this), m_name + "_" + std::to_string(i)));
        m_threadIds.push_back(m_threads[i]->getId());
    }
    lock.unlock();
}
```

`IOManager`初始化了pipe管道，监听了管道的读端。最后`start()`创建额外的工作线程，让工作线程执行`Scheduler::run()`。因此，本例的工作线程在构造阶段就已经开始调度，并不需要等待`IOManager`析构。

​    在执行到 `schedule(lambda)` 时，它先作为 `cb` 保存到任务队列。

```cpp
FiberAndThread(std::function<void()> f, int thr) : cb(f), thread(thr) {}
```

调用线程提交两个回调后，离开`test_callback()`的作用域，`iom`生命周期结束，进入`IOManager`的析构流程。此时工作线程已经并发执行`run()`，两个回调可能尚未执行、正在执行，也可能已经完成。下面继续说明调用线程进入`Scheduler::stop()`后的路径，这里保留的是关键代码。

```cpp
IOManager::~IOManager() {
    stop();
}

void Scheduler::stop() {
    m_autoStop = true;
    if (m_rootFiber && m_threadCount == 0 &&
        (m_rootFiber->getState() == Fiber::TERM || m_rootFiber->getState() == Fiber::INIT)) {
        m_stopping = true;
        if (stopping()) 
            return;
    }

    m_stopping = true;
    tickle();
        
    if (m_rootFiber) 
        if (!stopping()) 
           m_rootFiber->call();

    for (auto& i: m_threads) {
        i->join();
    }
}
```

这里的代码含义是，如果启用了调用线程参与调度，并且当前尚未满足完整停止条件，就通过`m_rootFiber->call()`进入根调度协程，执行`Scheduler::run()`。前面的`m_stopping = true`表示已经请求停止，而`stopping()`检查是否已经具备完整退出条件，两者不能混为一谈。如果工作线程已经完成任务且满足停止条件，调用线程可以不进入根调度协程，直接等待工作线程退出。工作线程和调用线程执行的是同一个`run()`函数，但分别运行在各自的调度上下文中。接下来重点分析这个函数。

```cpp
void Scheduler::run() {
    setThis();
    // 额外工作线程首次进入时，确保线程主协程存在，并把它设为调度上下文
    if (rare::GetThreadId() != m_rootThread) {
        t_fiber = Fiber::GetThis().get();
    }
     // 空闲协程，在本轮没有找到当前线程可执行的任务时进入
    Fiber::ptr idle_fiber(new Fiber(std::bind(&Scheduler::idle, this)));
    Fiber::ptr cb_fiber;
    // 本次从队列中取出的任务
    FiberAndThread ft;
    while (true) {
    	// 先清除上一次任务
        ft.reset();
        // 是否需要唤醒其他工作线程
        bool tickle_me = false;
        // 当前线程这一轮是否成功拿到了一个任务
        bool is_active = false;
        // 找一个当前线程可执行的任务
        {
            Mutex::Lock lock(&m_mutex);
            auto it = m_fibers.begin();
            while (it != m_fibers.end()) {
                // 情况1: 当前任务指定了工作线程
                if (it->thread != -1 && it->thread != rare::GetThreadId()) {
                    ++it;
                    tickle_me = true;
                    continue;
                }
                // 当前任务包含Fiber 或 callback
                RARE_ASSERT(it->fiber || it->cb);
                // 情况2: 任务已经在执行了
                if (it->fiber && it->fiber->getState() == Fiber::EXEC) {
                    ++it;
                    continue;
                }

                // 找到可运行的任务，从m_fibers 中拿取一个任务，任务队列删除这个任务，活跃线程数量++
                ft = *it;
                m_fibers.erase(it++);
                ++m_activeThreadCount;
                is_active = true;
                break;
            }
            // 如果还有别的任务, 应该唤醒别的线程
            tickle_me |= it != m_fibers.end();
        }
        if (tickle_me)
            tickle();
        // 真正执行任务，如果ft已经是一个Fiber了，直接swapIn()
        if (ft.fiber && (ft.fiber->getState() != Fiber::TERM && ft.fiber->getState() != Fiber::EXCEPT)) {
            ft.fiber->swapIn();
            // Fiber完成或让出执行权后回到这里，本线程暂时不再执行该任务
            --m_activeThreadCount;

            // 检测执行后的状态，说明主动让出了cpu，此时应该重新加入队列
            if (ft.fiber->getState() == Fiber::READY) {
                schedule(ft.fiber);
            }
            // 其他非结束状态设为HOLD，等待I/O、定时器或其他持有者再次调度
            else if (ft.fiber->getState() != Fiber::TERM && ft.fiber->getState() != Fiber::EXCEPT) {
                ft.fiber->state(Fiber::HOLD);
            }
            // 清理当前任务引用
            ft.reset();
        }
        // 如果只是回调函数，需要先包装成Fiber
        else if (ft.cb) {
            if (cb_fiber) {
                // Fiber 复用
                cb_fiber->reset(ft.cb);
            } else {
                cb_fiber.reset(new Fiber(ft.cb));
            }

            ft.reset();
            cb_fiber->swapIn();
            --m_activeThreadCount;
            if (cb_fiber->getState() == Fiber::READY) {
                schedule(cb_fiber);
                // 释放本地智能指针引用，任务队列仍持有这个Fiber
                cb_fiber.reset();
            } else if (cb_fiber->getState() == Fiber::EXCEPT || cb_fiber->getState() == Fiber::TERM) {
                cb_fiber->reset(nullptr);
            } else {
                cb_fiber->state(Fiber::HOLD);
                cb_fiber.reset();
            }
        }
        // 没有任务的情况，既没有Fiber也没有callback
        else {
            // 计数修正
            if (is_active) {
                --m_activeThreadCount;
                continue;
            }
            if (idle_fiber->getState() == Fiber::TERM) {
                RARE_LOG_INFO(g_logger) << "idle fiber term";
                break;
            }
            // 切换到idle协程，可能是epoll_wait() 等待
            ++m_idleThreadCount;
            idle_fiber->swapIn();
            --m_idleThreadCount;
            if (idle_fiber->getState() != Fiber::TERM && idle_fiber->getState() != Fiber::EXCEPT) {
                idle_fiber->state(Fiber::HOLD);
            }
        }
    }
}
```

​    进入`Scheduler::run()`后，先设置当前线程所属调度器`t_scheduler`。随后比较当前线程ID与调用线程ID`m_rootThread`。对于额外工作线程，`Fiber::GetThis()`确保该线程的线程主协程存在，再把它设为当前线程的调度上下文；对于调用线程，构造时已经把根调度协程`m_rootFiber`设为调度上下文，这里不再替换。这里的`t_fiber`是`Scheduler`保存的调度上下文指针，与`Fiber`模块中表示当前正在运行协程的同名线程局部变量不是同一个变量。

​    接下来是任务调度的重点。进入`run()`时立即创建空闲协程`idle_fiber`；`cb_fiber`此时只是空智能指针，第一次取到回调任务时才创建，之后可以复用。当拿到的`FiberAndThread`已经包含Fiber时，直接切换到该Fiber；如果包含回调函数，就创建或复用`cb_fiber`来执行回调。任务Fiber完成或让出执行权后，返回`run()`，再根据状态决定重新入队、挂起或结束。本轮没有找到当前线程可以执行的任务时，切换到`idle_fiber`；这不代表其他线程已经完成全部任务。`idle_fiber`负责检查停止条件、等待I/O或pipe通知，并收集到期定时器回调。下面讲解它具体做了什么。

​    值得注意的是，虽然创建空闲协程时绑定的是`Scheduler::idle()`，实际上执行的是`IOManager::idle()`。协程绑定时代码写的是：

```cpp
Fiber::ptr idle_fiber(new Fiber(std::bind(&Scheduler::idle, this)));
```

​    `Scheduler::idle()`是虚函数。这里`this`的静态类型为`Scheduler*`，它指向的实际对象是`IOManager`，因此执行绑定的成员函数时会进行虚函数动态分派，最终调用`IOManager::idle()`。这解释的是“执行哪个idle函数”。

​    `idle_fiber`使用默认的`use_caller = false`，让出执行权或正常结束时通过`swapOut()`返回当前线程的调度上下文，即`Scheduler::GetMainFiber()`。对于额外工作线程，这个上下文是该线程的线程主协程；对于caller调用线程，这个上下文是根调度协程`m_rootFiber`。本例的调用线程恰好是程序主线程。返回后从`run()`中
`idle_fiber->swapIn()`之后的位置继续执行。这解释的是“返回哪个Fiber”，与前面的虚函数分派是两个不同的问题。

​    本例既没有添加定时器，也没有注册业务I/O等待，因此idle不会从这两类来源产生新的业务回调；它仍然要处理pipe唤醒通知并检查停止条件。一次让出执行权不代表idle函数已经结束，下一次切入时会从挂起的位置继续。只有满足完整停止条件后，idle才退出并让其Fiber进入`TERM`，随后`run()`才能在无任务时退出。后面讲定时器以及文件描述符的读写事件如何工作时会详细说明。

#### 本节测试代码的执行流程图

下图对应本节`iom(2, true, "chen")`提交两个普通回调的测试代码。先看顶部的调用线程与工作线程如何并发进入调度，再看中间`swapIn()`、回调执行和`swapOut()`的往返，最后看idle与退出流程。两个线程共享任务队列，但各自的`run()`局部变量和调度上下文相互独立；图中展开的Fiber往返发生在同一个执行线程内。

![第一章测试代码的执行流程与多线程Fiber切换](./assert/fiber_callback_switch_detail.png)

### 2.定时器添加流程

​    下面讲解定时器模块添加流程。

```cpp
#include "iomanager.h"

static auto g_logger = RARE_LOG_ROOT();
rare::Timer::ptr timer;
void test_timer() {
    rare::IOManager iom(1, true, "timer_demo");

    timer = iom.addTimer(1000, [&]() {
        static int cnt = 0;
        ++cnt;
        if(cnt == 5){ timer->cancel();}
        RARE_LOG_INFO(g_logger) << "[timer] 1000ms定时器执行";
    }, true);

    RARE_LOG_INFO(g_logger) << "[timer] 登记完成，进入调度";
}

int main() {
    test_timer();
    return 0;
}

```

​    这里的IOManager初始化和之前一样, 不做过多赘述。

​    后面添加了一个**定时器**任务，作用是每一秒打印一次输出，打印五次后退主动出。`addTimer()`添加定时器任务流程如下，首先将传入的**cb回调函数**包装成`Timer`，包含定时时长为1000ms，`recurring`表明他是一个循环定时器，将这个`Timer`对象添加到集合中。如果添加位置是第一个(当前这个`Timer`按照时间排序是最早的`Timer`并且当前没有唤醒，那么会进行一次唤醒操作。也就是`onTimerInsertedAtFront()`, 最终会执行`tickle()`, 也就是向管道的写端写入一个字符，会触发读端事件，从而唤醒`epoll_wait()`，否则的话无事发生。

```cpp
Timer::ptr TimerManager::addTimer(uint64_t ms, std::function<void()> cb, bool recurring) {
   Timer::ptr timer(new Timer(ms, cb, recurring, this));
    RWMutexType::WriteLock lock(&m_mutex);
    addTimer(timer, lock);
    return timer;
}

void TimerManager::addTimer(Timer::ptr val, RWMutexType::WriteLock& lock) {
    auto it = m_timers.insert(val).first;
    bool at_front = (it == m_timers.begin() && !m_tickled);
    if (at_front) {
        m_tickled = true;
    }
    lock.unlock();
    if (at_front) {
        onTimerInsertedAtFront();
    }
}
void IOManager::onTimerInsertedAtFront() {
    tickle();
}
void IOManager::tickle() {
    if (!hasIdleThreads()) {
        return;
    }
    int rt = write(m_tickleFds[1], "T", 1);
}
```

​    此时**addTimer()**已经完成，但是并没有真正执行任务。由于没有子线程, 因此真正执行任务的时机是**IOManager**析构的时候, 执行了`stop()`方法, 利用了C++的**RAII**特性。析构时关键是方法**Scheduler::stop()**，上面也已经详细说过了，这里也不再描述。由于没有普通任务，也就是说当前线程(由 main() 调用测试函数，创建 IOManager 的调用线程是主线程。创建参数threads = 1、use_caller = true 表示唯一的调度参与线程就是这个调用线程，不创建额外工作线程。)在执行到`Scheduler::stop()`时会切换到`Scheduler::run()`,这也是当`use_caller = true`并且`IOManager`的`threads = 1`执行任务的唯一方式。前面的run()函数执行Fiber或callback的流程我们已经分析过了，下面重点来讲一下本次没有拿到任务的情况。

```cpp
// 没有任务的情况，既没有Fiber也没有callback
else {
    // 计数修正
    if (is_active) {
        --m_activeThreadCount;
        continue;
    }
    if (idle_fiber->getState() == Fiber::TERM) {
        RARE_LOG_INFO(g_logger) << "idle fiber term";
        break;
    }
    // 切换到idle协程，可能是epoll_wait() 等待
    ++m_idleThreadCount;
    idle_fiber->swapIn();
    --m_idleThreadCount;
    if (idle_fiber->getState() != Fiber::TERM && idle_fiber->getState() != Fiber::EXCEPT) {
        idle_fiber->state(Fiber::HOLD);
    }
}
```

​    可以看到没有任务是会切换到`idle_fiber`空闲协程，这个协程由当前线程所创建，创建好之后进入到下面的流程。

```cpp
void IOManager::idle() {
    epoll_event* events = new epoll_event[64]();
    std::shared_ptr<epoll_event> shared_events(events, [](epoll_event* ptr) {
        delete[] ptr;
    });
    while (true) {
        uint64_t next_timeout = 0;
        if (stopping(next_timeout)) {
            break;
        }
        int rt = 0;
        do {
            // 单位毫秒
            static const int MAX_TIMEOUT = 3000;
            if (next_timeout != ~0ull) {
                // 睡眠时间为next_timeout，但不超过MAX_TIMEOUT
                next_timeout = (int)next_timeout > MAX_TIMEOUT ? MAX_TIMEOUT : (int)next_timeout;
            } else {
                // 没定时器任务就睡眠MAX_TIMEOUT
                next_timeout = MAX_TIMEOUT;
            }
            rt = epoll_wait(m_epfd, events, 64, next_timeout);
            if (rt < 0 && errno == EINTR) {
            } else {
                break;
            }
        } while (true);
        std::vector<std::function<void()>> cbs;
        // 拿到定时器的callback
        listExpiredCb(cbs);
        if (!cbs.empty()) {
            Scheduler::schedule(cbs.begin(), cbs.end());
            cbs.clear();
        }
        for (int i = 0; i < rt; i++) {
            epoll_event& event = events[i];
            if (event.data.fd == m_tickleFds[0]) {
                uint8_t dummy;
                // 将发来的一个字节的数据读掉
                while (read(m_tickleFds[0], &dummy, 1) > 0)
                    ;
                continue;
            }
            /// Event相关操作，这里不做赘述
        }
        // 执行完epoll_wait返回的事件
        // 获得当前协程
        Fiber::ptr cur = Fiber::GetThis();
        // 获得裸指针
        auto raw_ptr = cur.get();
        // 释放局部共享引用，不修改协程状态。
        cur.reset();
        // 执行完返回scheduler的MainFiber 继续下一轮
        raw_ptr->swapOut();
    }
}

void TimerManager::listExpiredCb(std::vector<std::function<void()>>& cbs) {
    uint64_t now_ms = rare::GetCurrentMS();
    std::vector<Timer::ptr> expired;
    {
        RWMutexType::ReadLock lock(&m_mutex);
        if (m_timers.empty()) {
            return;
        }
    }
    RWMutexType::WriteLock lock(&m_mutex);
    if (m_timers.empty()) {
        return;
    }
    // 判断服务器时间是否调后了
    bool rollover = detectClockRollover(now_ms);
    if (!rollover && (*m_timers.begin())->m_next > now_ms) {
        return;
    }
    // 定义一个当前时间的定时器
    Timer::ptr now_timer(new Timer(now_ms));
    /**
     * 若系统时间改动则将m_timers的所有Timer视为过期的
     * 否则返回第一个 >= now_ms的迭代器，在此迭代器之前的定时器全都已经超时
     */
    auto it = rollover ? m_timers.end() : m_timers.lower_bound(now_timer);
    // 筛选出当前时间等于next时间执行的Timer
    while (it != m_timers.end() && (*it)->m_next == now_ms) {
        ++it;
    }
    // 将这些Timer都加入到expired中
    // insert(插入位置, 要插入数据的起始迭代器, 要插入数据的结束迭代器)
    expired.insert(expired.begin(), m_timers.begin(), it);
    // 将已经放入expired的定时器删掉
    m_timers.erase(m_timers.begin(), it);
    cbs.reserve(expired.size());
    // 将expired的timer放入到cbs中
    for (auto& timer: expired) {
        cbs.push_back(timer->m_cb);
        // 如果是循环定时器，则再次放入定时器集合中
        if (timer->m_recurring) {
            timer->m_next = now_ms + timer->m_ms;
            m_timers.insert(timer);
        } else {
            timer->m_cb = nullptr;
        }
    }
}
```

​    切换到`IOManager::idle()`,获取下一个任务执行时间后进入`listExpiredCb()`拿取定时器回调任务。这里有可能获取失败,我们只关注获取成功的情况。

​	在`listExpiredCb()`中读锁(非独占)简单判断了是否为空，写锁再判断，因为切换的时候可能会有别的线程拿走任务。`detectClockRollover()`的判断逻辑是当前时间早于上次记录时间，并且向后倒退超过一小时。返回true则说明时间被调整过，false表示没有检测到符合这个条件的回拨。定义一个现在时间的`Timer`，寻找那些已经超时的定时器，放到vector<>中，里面的回调函数就是待执行的回调函数。循环遍历`expired`数组，将回调函数添加进入传出参数cbs中，如果是一个循环定时器就再次进入。否则的话讲回调函数设置为空。此时拿到了这一轮可以执行的所有回调，添加到任务队列中。此时拿到了这一轮到期的定时器任务。消耗完用来唤醒`epoll_wait()`而写入的字符后切回`Scheduler::run()`。后续的流程我们又比较熟悉了。

### 3.事件添加与调度流程

​    前面已经讲过普通回调以及定时器的调度流程，下面继续讲解文件描述符读写事件的添加与调度。这里用到的接口主要有`addEvent()`、`delEvent()`、`cancelEvent()`以及`cancelAll()`。

​    这里仍然从一个简单的例子讲起。先登记一个读事件再删除，接着登记一个读事件再取消，然后同时登记读写事件并取消，最后通过真正发送数据触发一次读事件。这样可以在一个测试函数中看清楚几个接口的区别。

```cpp
#include "iomanager.h"
#include "logger.h"

static auto g_logger = RARE_LOG_ROOT();

bool test_event_apis() {
    int fds[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, fds) != 0) {
        std::perror("socketpair");
        return false;
    }

    bool deleted_callback_ran = false;
    int cancelled_callbacks = 0;
    char received = '\0';
    bool registered = false;

    // 没有额外工作线程；直接登记事件，最后由 stop() 进入调度。
    rare::IOManager iom(1, true, "event_apis");
    do {
        // 1. delEvent：删除 READ 等待，不执行它的回调。
        if (iom.addEvent(fds[0], rare::IOManager::READ, [&]() {
                deleted_callback_ran = true;
                RARE_LOG_ERROR(g_logger) << "错误：被 delEvent 删除的回调执行了";
            }) != 0) break;
        if (!iom.delEvent(fds[0], rare::IOManager::READ)) break;

        // 2. cancelEvent：删除 READ 等待，并把对应回调加入任务队列。
        if (iom.addEvent(fds[0], rare::IOManager::READ, [&]() {
                ++cancelled_callbacks;
                RARE_LOG_INFO(g_logger) << "[1] cancelEvent：READ回调执行";
            }) != 0) break;
        if (!iom.cancelEvent(fds[0], rare::IOManager::READ)) break;

        // 3. cancelAll：取消这个 fd 的全部等待。READ、WRITE 必须分别添加。
        if (iom.addEvent(fds[0], rare::IOManager::READ, [&]() {
                ++cancelled_callbacks;
                RARE_LOG_INFO(g_logger) << "[2] cancelAll：READ回调执行";
            }) != 0) break;
        if (iom.addEvent(fds[0], rare::IOManager::WRITE, [&]() {
                ++cancelled_callbacks;
                RARE_LOG_INFO(g_logger) << "[3] cancelAll：WRITE回调执行";
            }) != 0) break;
        if (!iom.cancelAll(fds[0])) break;

        // 4. 正常就绪：再次登记 READ，向另一端发送一个字节。
        if (iom.addEvent(fds[0], rare::IOManager::READ, [&]() {
                // 本例总共只发送一个字节，不处理连续数据流。
                ssize_t n;
                do {
                    n = ::recv(fds[0], &received, 1, MSG_DONTWAIT);
                } while (n < 0 && errno == EINTR);
                if (n != 1) received = '\0';
                RARE_LOG_INFO(g_logger) << "[4] 正常READ回调：收到 " << received;
            }) != 0) break;

        ssize_t n;
        do {
            n = ::send(fds[1], "A", 1, MSG_NOSIGNAL);
        } while (n < 0 && errno == EINTR);
        if (n != 1) break;
        registered = true;
    } while (false); // 出错时跳出，统一清理，避免留下 READ 等待。

    if (!registered) {
        RARE_LOG_ERROR(g_logger) << "登记或发送失败，取消剩余事件";
        iom.cancelAll(fds[0]);
    }

    RARE_LOG_INFO(g_logger) << "[0] 登记结束，进入调度";
    iom.stop(); // 排空已入队回调，等待正常 READ 回调完成。

    ::close(fds[0]);
    ::close(fds[1]);
    return registered && !deleted_callback_ran
           && cancelled_callbacks == 3 && received == 'A';
}

int main() {
    bool ok = test_event_apis();
    RARE_LOG_INFO(g_logger) << (ok ? "检查通过" : "检查失败");
    return ok ? 0 : 1;
}
```

​    这里的`IOManager`初始化和前面一样，不做过多赘述。接下来讲一下测试代码。首先创建了一对已经连通的socket，也就是`fds[0]`和`fds[1]`。两端都设置为非阻塞，本例通过`fds[1]`发送一个字节，再从`fds[0]`接收。这里的socket对是测试使用的业务fd，和`IOManager`内部用于通知的pipe不是同一个东西。

​    接下来执行第一个`addEvent()`。这个接口的作用是登记一个fd的读事件或者写事件，并保存对应的回调。`READ`表示关注读就绪，`WRITE`表示关注写就绪。其中写就绪表示当前fd具备写入条件，并不表示框架已经替我们发送了数据。本框架的`addEvent()`一次只接受一个方向，因此同时关注读写时需要分别调用两次。

```cpp
int addEvent(int fd, Event event, std::function<void()> cb = nullptr);

int delEvent(int fd, Event event);
bool cancelEvent(int fd, Event event);
bool cancelAll(int fd);
```

​    先看一下事件是如何保存的。每个fd对应一个`FdContext`，其中读事件和写事件各自有一份`EventContext`。下面只保留和理解本次流程有关的成员。

```cpp
struct FdContext {
    struct EventContext {
        Scheduler* scheduler = nullptr;
        Fiber::ptr fiber;
        std::function<void()> cb;
    };

    EventContext read;       // READ对应的执行上下文
    EventContext write;      // WRITE对应的执行上下文
    int fd;
    Event events = NONE;     // 当前仍然登记的事件
};
```

​    可以看到，fd本身和它所关注的事件由`FdContext`记录，对应的回调函数以及所属调度器由`EventContext`记录。本例传入了回调函数，因此保存到`cb`中。这里还没有把回调包装成Fiber，也没有把它放入`Scheduler`的任务队列。

​    进入`addEvent()`后，首先根据fd找到对应的`FdContext`，不存在时会分配或者扩容。随后判断这个fd是否已经登记过其他事件。如果没有，就是`EPOLL_CTL_ADD`；如果已经登记了另一个方向的事件，就使用`EPOLL_CTL_MOD`，把新旧事件一起提交给epoll。下面省略了扩容、加锁以及部分检查，仅展开本例传入回调时的核心逻辑。

```cpp
int IOManager::addEvent(int fd, Event event, std::function<void()> cb) {
    // 这里省略前面的查找、扩容与加锁，直接使用已经分配好的上下文。
    FdContext* fd_ctx = m_fdContexts[fd];

    int op = fd_ctx->events ? EPOLL_CTL_MOD : EPOLL_CTL_ADD;
    epoll_event epevent{};
    epevent.events = EPOLLET | fd_ctx->events | event;
    epevent.data.ptr = fd_ctx;

    if (epoll_ctl(m_epfd, op, fd_ctx->fd, &epevent)) {
        return -1;
    }

    ++m_pendingEventCount;
    fd_ctx->events = (Event)(fd_ctx->events | event);

    FdContext::EventContext& event_ctx = fd_ctx->getContext(event);
    event_ctx.scheduler = Scheduler::GetThis();
    event_ctx.cb.swap(cb); // 本例只展开传入cb的分支。
    return 0;
}
```

​    这里的`epevent.data.ptr`保存了`fd_ctx`指针，后续`epoll_wait()`返回这个fd的事件时，就可以通过这个指针找到对应的回调。`m_pendingEventCount`记录的是仍然登记、尚未被移除的读写等待数量，不是任务队列中回调的数量。同一个fd同时登记READ和WRITE时，这个计数会增加2。

​    另外，`event_ctx.scheduler`取的是当前线程所属的调度器，也就是`Scheduler::GetThis()`。本例开启了`use_caller = true`，构造时已经设置了调用线程的调度器上下文，因此可以直接在这里登记回调，不需要再通过`iom.schedule()`包一层。至此，fds[0]的读事件已经登记完成。

​    `delEvent()`先计算移除当前方向之后，还剩下哪些事件。如果还有另外一个方向，就修改epoll监听；如果已经没有事件了，就删除这个fd的监听。成功之后再更新框架内部的状态，并清除该方向保存的执行上下文。下面只保留epoll更新成功之后的处理。

```cpp
// new_events = fd_ctx->events & ~event;
// 先通过epoll_ctl()修改或删除监听，成功后继续：

--m_pendingEventCount;
fd_ctx->events = new_events;
FdContext::EventContext& event_ctx = fd_ctx->getContext(event);
fd_ctx->resetContext(event_ctx);
```

​    这里的重点是最后调用了`resetContext()`，清除保存的回调、Fiber以及调度器指针，并没有把回调放入任务队列。因此第一个回调不会执行，`deleted_callback_ran`仍然为`false`。移除事件监听也不等于关闭fd，`fds[0]`仍然可以继续使用。

​    接着又登记了一个READ，然后执行`cancelEvent()`。`cancelEvent()`的前半部分和`delEvent()`类似，先通过epoll移除对应方向的监听，但是成功之后不会直接清空执行上下文，而是调用`triggerEvent()`。

```cpp
// 先通过epoll_ctl()修改或删除监听，成功后继续：

fd_ctx->triggerEvent(event);
--m_pendingEventCount;
```

下面来看这个`triggerEvent()`做了什么。

```cpp
void IOManager::FdContext::triggerEvent(Event event) {
    events = (Event)(events & ~event);
    EventContext& ctx = getContext(event);

    if (ctx.cb) {
        ctx.scheduler->schedule(&ctx.cb);
    } else {
        ctx.scheduler->schedule(&ctx.fiber);
    }
    ctx.scheduler = nullptr;
}
```

​    首先从`events`中移除本次触发的方向，再找到这个方向对应的执行上下文。如果保存的是回调，就交给调度器的任务队列；如果保存的是Fiber，就把这个Fiber交给任务队列。本例全部传入了回调，因此只看`ctx.cb`这个分支。需要注意的是，**`triggerEvent()`只是将回调加入任务队列，并没有在这里执行回调。**这里的`schedule(&ctx.cb)`会把回调转交给队列，后续再由`run()`取出来，包装或者复用Fiber执行。调用`cancelEvent()`也不要求READ真的就绪，本例此时还没有发送数据，取消操作仍然会主动让它的回调入队。

​    因此，`delEvent()`和`cancelEvent()`的关键区别就清楚了：前者删除等待并清除上下文，后者删除等待后把对应回调加入任务队列。

​    接着进入`cancelAll()`这一组测试。这里先分别登记READ和WRITE，同一个`FdContext`中就保存了两个方向的回调，`m_pendingEventCount`也增加2。随后调用`cancelAll(fds[0])`，删除这个fd的全部监听，并分别触发仍然登记的两个方向。

```cpp
// 先通过EPOLL_CTL_DEL删除这个fd的监听，成功后继续：

if (fd_ctx->events & READ) {
    fd_ctx->triggerEvent(READ);
    --m_pendingEventCount;
}
if (fd_ctx->events & WRITE) {
    fd_ctx->triggerEvent(WRITE);
    --m_pendingEventCount;
}
```

​    这里仍然是通过`triggerEvent()`入队，因此先加入READ回调，再加入WRITE回调。需要注意，`cancelAll()`中的“全部”是指传入这个fd上仍然登记的读写等待，并不是取消整个`IOManager`的所有fd，也不会撤回前面已经加入任务队列的回调。

​    本例中的socket此时可能本来就具备写入条件，但是还没有运行空闲协程，也没有通过`epoll_wait()`处理它。因此这里的WRITE回调入队，是`cancelAll()`主动触发的，不需要等待一次真正的写就绪通知。

​    执行到这里，任务队列中已经有三个回调，但是它们都还没有执行。接下来再次登记一个READ，作为最后真正接收数据的回调，然后通过`fds[1]`发送字符`A`。

```cpp
// 前面已经为fds[0]登记最后一次READ回调。
::send(fds[1], "A", 1, MSG_NOSIGNAL);
```

​    发送成功后，数据已经进入`fds[0]`可以读取的接收缓冲区。不过`send()`本身并不会直接调用READ回调，最后这个回调仍然保存在`FdContext`里，等待epoll通知后再入队。此时打印`[0] 登记结束，进入调度`，随后主动执行`iom.stop()`。

​    进入`Scheduler::run()`之后，会先从任务队列中拿取已经排队的回调。因此本例先依次执行`[1]`、`[2]`、`[3]`。这些回调都只是打印和计数，不会调用`recv()`，所以不会把最后那个READ准备接收的字符读走。前面的普通回调调度流程已经详细讲过。

​    这里由根调度协程切入任务Fiber，执行回调。回调正常结束后，任务Fiber会通过`swapOut()`返回根调度协程，继续执行`run()`。所以即使是`cancelEvent()`或者`cancelAll()`主动触发的回调，真正执行时走的也是这条普通回调调度路径。

​    当这三个回调全部执行完成，任务队列就空了。不过此时最后那个READ仍然处于登记状态，`m_pendingEventCount`为1，尚未满足完整停止条件。因此不能因为调用了`stop()`，或者任务队列暂时为空，就立刻退出。

​    没有拿到任务时，`run()`会切换到空闲协程，进入`IOManager::idle()`。本例没有定时器，等待时间会使用框架设置的上限，但是字符`A`已经在接收缓冲区中，所以`epoll_wait()`可以直接返回这个READ事件。前面讲定时器时，已经分析过`idle()`整体循环。这里重点看业务fd就绪后的处理，省略内部pipe通知以及本例没有遇到的错误事件处理。

```cpp
FdContext* fd_ctx = static_cast<FdContext*>(event.data.ptr);

int real_events = NONE;
if (event.events & EPOLLIN) {
    real_events |= READ;
}
if (event.events & EPOLLOUT) {
    real_events |= WRITE;
}
if ((fd_ctx->events & real_events) == NONE) {
    continue;
}

int left_events = fd_ctx->events & ~real_events;
int op = left_events ? EPOLL_CTL_MOD : EPOLL_CTL_DEL;
event.events = EPOLLET | left_events;

// epoll_ctl()成功后，再触发已经就绪的方向。
if (epoll_ctl(m_epfd, op, fd_ctx->fd, &event)) {
    continue;
}
if (real_events & READ) {
    fd_ctx->triggerEvent(READ);
    --m_pendingEventCount;
}
if (real_events & WRITE) {
    fd_ctx->triggerEvent(WRITE);
    --m_pendingEventCount;
}
```

​    首先通过`event.data.ptr`拿到之前保存的`FdContext`，再把epoll返回的读写标记转换成框架自己的`READ`、`WRITE`。本例返回的是`EPOLLIN`，因此`real_events`包含READ。

​    随后计算`left_events`，也就是从原来登记的方向中去掉本次已经就绪的方向。本例只登记了READ，去掉之后就没有其他事件了，因此使用`EPOLL_CTL_DEL`移除监听。移除成功后，调用`triggerEvent(READ)`，将最后那个READ回调加入任务队列，`m_pendingEventCount`由1变成0。这里又回到了前面已经分析过的`triggerEvent()`。空闲协程处理完本轮事件后，通过`swapOut()`切回根调度协程。这一步位于`idle()`的外层循环里面，只是暂时让出执行权，并不代表`idle()`函数已经结束。
​    以上就算**IOManager**的整体分析了。

