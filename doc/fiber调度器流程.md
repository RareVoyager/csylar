以下代码仅保留便于理解流程的核心部分，省略了部分日志、断言和错误处理，保留了必要的说明注释。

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

进入`Scheduler::run()`后，先设置当前线程所属调度器`t_scheduler`。随后比较当前线程ID与调用线程ID`m_rootThread`。对于额外工作线程，`Fiber::GetThis()`确保该线程的线程主协程存在，再把它设为当前线程的调度上下文；对于调用线程，构造时已经把根调度协程`m_rootFiber`设为调度上下文，这里不再替换。这里的`t_fiber`是`Scheduler`保存的调度上下文指针，与`Fiber`模块中表示当前正在运行协程的同名线程局部变量不是同一个变量。

接下来是任务调度的重点。进入`run()`时立即创建空闲协程`idle_fiber`；`cb_fiber`此时只是空智能指针，第一次取到回调任务时才创建，之后可以复用。当拿到的`FiberAndThread`已经包含Fiber时，直接切换到该Fiber；如果包含回调函数，就创建或复用`cb_fiber`来执行回调。任务Fiber完成或让出执行权后，返回`run()`，再根据状态决定重新入队、挂起或结束。本轮没有找到当前线程可以执行的任务时，切换到`idle_fiber`；这不代表其他线程已经完成全部任务。`idle_fiber`负责检查停止条件、等待I/O或pipe通知，并收集到期定时器回调。下面讲解它具体做了什么。

值得注意的是，虽然创建空闲协程时绑定的是`Scheduler::idle()`，实际上执行的是`IOManager::idle()`。协程绑定时代码写的是：

```cpp
Fiber::ptr idle_fiber(new Fiber(std::bind(&Scheduler::idle, this)));
```

`Scheduler::idle()`是虚函数。这里`this`的静态类型为`Scheduler*`，它指向的实际对象是`IOManager`，因此执行绑定的成员函数时会进行虚函数动态分派，最终调用`IOManager::idle()`。这解释的是“执行哪个idle函数”。

`idle_fiber`使用默认的`use_caller = false`，让出执行权或正常结束时通过`swapOut()`返回当前线程的调度上下文，即`Scheduler::GetMainFiber()`。对于额外工作线程，这个上下文是该线程的线程主协程；对于caller调用线程，这个上下文是根调度协程`m_rootFiber`。本例的调用线程恰好是程序主线程。返回后从`run()`中`idle_fiber->swapIn()`之后的位置继续执行。这解释的是“返回哪个Fiber”，与前面的虚函数分派是两个不同的问题。

本例既没有添加定时器，也没有注册业务I/O等待，因此idle不会从这两类来源产生新的业务回调；它仍然要处理pipe唤醒通知并检查停止条件。一次让出执行权不代表idle函数已经结束，下一次切入时会从挂起的位置继续。只有满足完整停止条件后，idle才退出并让其Fiber进入`TERM`，随后`run()`才能在无任务时退出。后面讲定时器如何工作时会详细说明。

#### 本节测试代码的执行流程图

下图对应本节`iom(2, true, "chen")`提交两个普通回调的测试代码。先看顶部的调用线程与工作线程如何并发进入调度，再看中间`swapIn()`、回调执行和`swapOut()`的往返，最后看idle与退出流程。两个线程共享任务队列，但各自的`run()`局部变量和调度上下文相互独立；图中展开的Fiber往返发生在同一个执行线程内。

![第一章测试代码的执行流程与多线程Fiber切换](./assert/fiber_callback_switch_detail.png)

[查看原尺寸图片](./assert/fiber_callback_switch_detail.png) · [查看可编辑SVG](./assert/fiber_callback_switch_detail.svg)

### 2.定时器添加流程

​    下面添加一个简单的定时器任务，每秒打印输出一下。

```cpp
rare::Timer::ptr s_timer;
void test_timer() {
    rare::IOManager iom(2);
    s_timer = iom.addTimer(1000,[]() {
                static int i = 0;
                RARE_LOG_INFO(g_logger) << "hello timer i=" << i;
                if (++i == 3) {
                    s_timer->cancel();
                }
            },true);
}

int main(int argc, char** argv) {
    test_timer();
    return 0;
}

```

​    这里的IOManager初始化和之前一样, 不做过多赘述。





​	后面添加了一个**循环定时器**任务，作用是每一秒打印一次输出，打印三次后退主动出。**addTimer()**添加定时器任务流程如下，首先将传入的**cb回调函数**包装成**Timer**，再添加到链表中。如果添加位置是第一个(当前这个**Timer**按照时间排序是最早的**Timer**)并且当前没有唤醒，那么会进行一次唤醒操作。也就是**onTimerInsertedAtFront()**, 最终会执行**tickle()**, 也就是向管道的写端写入一个字符，会触发读端事件，从而唤醒**epoll_wait**，否则的话无事发生。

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

​	此时**addTimer()**已经完成，但是并没有真正执行任务。真正执行任务的时机是**IOManager**析构的时候, 使用的是C++的**RAII**特性。析构时关键是方法**Schedule::stop()**，上面也已经详细说过了，这里也不再描述。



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
            // 从 ptr 中拿出 FdContext
            FdContext* fd_ctx = static_cast<FdContext*>(event.data.ptr);
            FdContext::MutexType::Lock lock(&fd_ctx->mutex);
            if (event.events & (EPOLLERR | EPOLLHUP)) {
                // 将读写事件都加上
                event.events |= (EPOLLIN | EPOLLOUT) & fd_ctx->events;
            }
            int real_events = NONE;
            // 读事件好了
            if (event.events & EPOLLIN) {
                real_events |= READ;
            }
            // 写事件好了
            if (event.events & EPOLLOUT) {
                real_events |= WRITE;
            }
            // 没事件
            if ((fd_ctx->events & real_events) == NONE) {
                continue;
            }
            // 剩余的事件
            int left_events = (fd_ctx->events & ~real_events);
            // 如果执行完该事件还有事件则修改，若无事件则删除
            int op = left_events ? EPOLL_CTL_MOD : EPOLL_CTL_DEL;
            // 更新新的事件
            event.events = EPOLLET | left_events;
            // 重新注册事件
            int rt2 = epoll_ctl(m_epfd, op, fd_ctx->fd, &event);
            if (rt2) {
                RARE_LOG_ERROR(g_logger)
                        << "epoll_ctl(" << m_epfd << "," << op << ", " << fd_ctx->fd << ", " << event.events
                        << ") :" << rt2 << " (" << errno << ") (" << strerror(errno) << ")";
                continue;
            }
            // 读事件好了，执行读事件
            if (real_events & READ) {
                fd_ctx->triggerEvent(READ);
                --m_pendingEventCount;
            }
            // 写事件好了，执行写事件
            if (real_events & WRITE) {
                fd_ctx->triggerEvent(WRITE);
                --m_pendingEventCount;
            }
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
    // 小于当前时间的Timer都是已经过了时间的Timer，it是当前时间要执行的Timer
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



​	切换到**IOManager::idle()**，首先检查第一个定时器的时间(**stopping(uint64_t&)**的实现)是否需要停止，如果需要停止直接切回主协程也就是**Schedule::run()**，否则的话开始**epoll_wait()**阻塞,最多3秒。如果epoll_wait()返回值 >= 0 或者错误码不是**EINTR**则退出while循环。进入**listExpiredCb()**拿取定时器回调任务。

​	在**listExpiredCb()**中读锁(非独占)简单判断了是否为空，写锁再判断，因为切换的时候可能会有别的线程拿走任务。先判断服务器时间是否被调后，主要就是判断当前时间和上次执行时间是否在一小时内，同时会更新最后一次执行时间(**m_previouseTime**)。**detectClockRollover()**返回true则说明时间被调整过，false说明没有调整过服务器时间。

​	拿到这些过了时间的begin(),end() 迭代器，组成一个范围，把这些定时器添加到**expired**数组中，里面的回调函数就是待执行的回调函数。此时重置cbs大小。循环遍历**expired**数组，将回调函数添加进入传出参数cbs中，如果是一个循环定时器就再次进入。否则的话讲回调函数设置为空。此时拿到了这一轮可以执行的所有回调，添加到任务队列中。然后对响应的fd进行重新设置
