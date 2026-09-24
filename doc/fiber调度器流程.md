以下代码仅保留最核心功能，断言以及注释全部删除了。	

## 模块关系图

![IOManager 模块关系图](./assert/iomanager_module_relation.png)

​	从一个最简单的例子讲起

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

​	这里用到了调度器的定时器模块。首先从**IOManager**的构造函数讲起。**IOManager**继承自**Schedule**和**TimerManager**，会先构造**Schedule**和**TimerManager**，再构造**IOManager**。其中**Schedule**比较关键。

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

​	默认情况下使用调度器的主线程是调用构造函数的那个线程，主协程调度器**m_rootFiber**会绑定**Schedule::run()**方法。由于当前线程也参与后续回调函数的执行，因此创建子线程的时候数量要 -1。创建完成**Schedule**之后会创建**TimerManager**，仅对成员变量赋值这里不做赘述。下面讲解**IOManager**的初始化。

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

​	**IOManager**初始化了pipe管道，监听了管道的写端。最后**start()**初始化所有的子线程，为子线程绑定了**Schedule::run()**。此时**IOManager**初始化完成。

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

​	此时**addTimer()**已经完成，但是并没有真正执行任务。真正执行任务的时机是**IOManager**析构的时候, 使用的是C++的**RAII**特性。析构时关键是方法**Schedule::stop()**。

```cpp
IOManager::~IOManager() {
    stop();
    ...
}

void Scheduler::stop() {
    m_autoStop = true;
    if (m_rootFiber && m_threadCount == 0 &&
        (m_rootFiber->getState() == Fiber::TERM || m_rootFiber->getState() == Fiber::INIT)) {
        m_stopping = true;
        if (stopping()) 
            return;
    }
    if (m_rootThread != -1) 
    	RARE_ASSERT(GetThis() == this);
    else 
    	RARE_ASSERT(GetThis() != this);
    m_stopping = true;
    for (size_t i = 0; i < m_threadCount; i++) 
        tickle();
    if (m_rootFiber) 
        tickle();
        
    if (m_rootFiber) 
        if (!stopping()) 
           m_rootFiber->call();

    std::vector<Thread::ptr> thrs;
    {
        Mutex::Lock lock(&m_mutex);
        thrs.swap(m_threads);
    }
    for (auto& i: thrs) {
        i->join();
    }
}
```

​	如果当前线程有主协程(说明这个线程也是主线程)并且不具备停止条件，可能任务链表中依旧有任务。那么切换到主协程开始执行任务调度，也就是切换到**Scheduler::run()**。

```cpp
void Scheduler::run() {
    setThis();
    // 如果当前不是 rootThread，那么当前工作线程第一次进入调度器时。把当前线程本身包装成主协程
    if (rare::GetThreadId() != m_rootThread) {
        t_fiber = Fiber::GetThis().get();
    }
     // 空闲协程，在没有任务时执行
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
            // 执行结束后重新回到这里，表示当前线程不再执行这个任务
            --m_activeThreadCount;

            // 检测执行后的状态，说明主动让出了cpu，此时应该重新加入队列
            if (ft.fiber->getState() == Fiber::READY) {
                schedule(ft.fiber);
            }
            // 其他则认为是某种挂起状态, 需要手动添加到调度队列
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
                // 释放只能指针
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

​	接下来是任务调度的重点。进入**Schedule::run()**会创建两个协程，一个是任务协程**cb_fiber**用来消耗掉**m_fibers**中的任务,一个是空闲协程**idle_fiber**。当拿到的**FiberAndThread**是协程时，直接执行；如果是回调函数的话交给**cb_fiber**包装成**Fiber**然后来执行。如果既没有Fiber也没有回调函数，说明非定时器任务已经处理完了，需要切换到**idle_fiber**查找是否存在定时器任务了，此时切换到**Schedule::idle()**。下面讲解拿取定时器任务的流程。

​	值得注意的是，尽管切换到**Schedule::idle()**，实际上执行的是**IOManager::idle()**, 原因是我们创建对象的时候创建的是**IOManager**，协程绑定时代码写的是:

```cpp
Fiber::ptr idle_fiber(new Fiber(std::bind(&Scheduler::idle, this)));
```

由于**Scheduler::idle()** 是虚函数。实际创建的对象是 **IOManager**，因此 **this** 的动态类型是 **IOManager***。当协程之后执行该成员函数调用时，会进行虚函数动态分派，最终调用 **IOManager::idle()**。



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
