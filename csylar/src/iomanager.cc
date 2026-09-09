#include "iomanager.h"

namespace rare {
    static auto g_logger = RARE_LOG_ROOT();

    enum EpollCtlOp {};

    static std::ostream& operator<<(std::ostream& os, const EpollCtlOp& op) {
        switch ((int)op) {
#define XX(ctl) \
    case ctl:   \
        return os << #ctl;
            XX(EPOLL_CTL_ADD);
            XX(EPOLL_CTL_MOD);
            XX(EPOLL_CTL_DEL);
        default:
            return os << (int)op;
        }
#undef XX
    }

    static std::ostream& operator<<(std::ostream& os, EPOLL_EVENTS events) {
        if (!events) {
            return os << "0";
        }
        bool first = true;
#define XX(E)          \
    if (events & E) {  \
        if (!first) {  \
            os << "|"; \
        }              \
        os << #E;      \
        first = false; \
    }
        XX(EPOLLIN);
        XX(EPOLLPRI);
        XX(EPOLLOUT);
        XX(EPOLLRDNORM);
        XX(EPOLLRDBAND);
        XX(EPOLLWRNORM);
        XX(EPOLLWRBAND);
        XX(EPOLLMSG);
        XX(EPOLLERR);
        XX(EPOLLHUP);
        XX(EPOLLRDHUP);
        XX(EPOLLONESHOT);
        XX(EPOLLET);
#undef XX
        return os;
    }

    IOManager::IOManager(size_t threads, bool use_caller, const std::string& name)
        : Scheduler(threads, use_caller, name) {
        // 创建 epollfd
        m_epfd = epoll_create1(EPOLL_CLOEXEC);
        RARE_ASSERT(m_epfd > 0);
        // 创建管道，用于进程间通信
        int rt = pipe(m_tickleFds);
        // 成功返回0，失败返回-1，并且设置errno。
        RARE_ASSERT(!rt);

        epoll_event event;
        memset(&event, 0, sizeof(epoll_event));
        // 注册读事件 设置边缘触发模式
        event.events = EPOLLIN | EPOLLET;
        // fd 关联pipe的读端
        event.data.fd = m_tickleFds[0];

        // 对一个打开的文件描述符执行一系列控制操作
        // F_SETFL: 获取/设置文件状态标志
        // O_NONBLOCK: 使I/O变成非阻塞模式，在读取不到数据或是写入缓冲区已满会马上return，而不会阻塞等待。
        rt = fcntl(m_tickleFds[0], F_SETFL, O_NONBLOCK);
        RARE_ASSERT(!rt);

        // 将pipe的读端注册到epoll
        rt = epoll_ctl(m_epfd, EPOLL_CTL_ADD, m_tickleFds[0], &event);
        RARE_ASSERT(!rt);
        contextResize(32);
        // 启动调度器
        start();
    }
    IOManager::~IOManager() {
        stop();
        close(m_epfd);
        close(m_tickleFds[0]);
        close(m_tickleFds[1]);
        for (size_t i = 0; i < m_fdContexts.size(); i++) {
            if (m_fdContexts[i]) {
                delete m_fdContexts[i];
            }
        }
    }

    void IOManager::contextResize(size_t size) {
        m_fdContexts.resize(size);
        for (size_t i = 0; i < m_fdContexts.size(); ++i) {
            // 没有就new新的
            if (!m_fdContexts[i]) {
                m_fdContexts[i] = new FdContext();
                m_fdContexts[i]->fd = i;
            }
        }
    }

    // success -1 error
    int IOManager::addEvent(int fd, Event event, std::function<void()> cb) {
        // 初始化一个 FdContext
        FdContext* fd_ctx = nullptr;
        RWMutexType::ReadLock lock(&m_mutex);

        // 从 m_fdContexts 中拿到对应的 FdContext
        if (m_fdContexts.size() > fd) {
            fd_ctx = m_fdContexts[fd];
            lock.unlock();
        } else {
            // fd 大于 size(),需要扩容才能承载。
            // TODO: 扩容后大小可能仍然小于fd
            lock.unlock();
            RWMutexType::WriteLock lock2(&m_mutex);
            // 扩容
            contextResize(fd * 1.5);
            fd_ctx = m_fdContexts[fd];
        }
        FdContext::MutexType::Lock lock2(&fd_ctx->mutex);
        // 一个句柄一般不会重复加同一个事件， 可能是两个不同的线程在操控同一个句柄添加事件
        if (fd_ctx->events & event) {
            RARE_LOG_ERROR(g_logger) << "addEvent assert fd = " << fd << ", event = " << event
                                     << ", fd_ctx.event = " << fd_ctx->events;
            RARE_ASSERT(!(fd_ctx->events & event));
        }

        // 如果已经注册了事件, 则是修改操作，没有就是添加操作
        int op = fd_ctx->events ? EPOLL_CTL_MOD : EPOLL_CTL_ADD;
        epoll_event epevent;
        // 设置边缘触发模式，添加原有的事件以及要注册的事件
        epevent.events = EPOLLET | fd_ctx->events | event;
        // 将fd_ctx存到data的指针中
        epevent.data.ptr = fd_ctx;

        int rt = epoll_ctl(m_epfd, op, fd_ctx->fd, &epevent);
        if (rt) {
            RARE_LOG_ERROR(g_logger) << "epoll_ctl(" << m_epfd << "," << op << ", " << fd << ", " << epevent.events
                                     << ") :" << rt << " (" << errno << ") (" << strerror(errno) << ")";
            return -1;
        }

        // 待执行的事件数量+1
        ++m_pendingEventCount;
        // 将 fd_ctx 的注册事件更新, 区别于上面的epoll_ctl(), 是维护自己的events
        fd_ctx->events = (Event)(fd_ctx->events | event);
        // 这个 fd 的事件对应的执行上下文
        FdContext::EventContext& event_ctx = fd_ctx->getContext(event);

        RARE_ASSERT(!event_ctx.scheduler && !event_ctx.fiber && !event_ctx.cb);
        // 获取当前调度器
        event_ctx.scheduler = Scheduler::GetThis();
        if (cb) {
            event_ctx.cb.swap(cb);
        } else {
            // 记录当前正在执行的协程
            event_ctx.fiber = Fiber::GetThis();
            RARE_ASSERT(event_ctx.fiber->getState() == Fiber::EXEC);
        }

        return 0;
    }
    int IOManager::delEvent(int fd, Event event) {
        RWMutexType::ReadLock lock(&m_mutex);
        if (m_fdContexts.size() <= fd) {
            return false;
        }
        FdContext* fd_ctx = m_fdContexts[fd];
        lock.unlock();

        FdContext::MutexType::Lock lock2(&fd_ctx->mutex);
        if (!(fd_ctx->events & event)) {
            return false;
        }

        // 将事件从注册事件中移除
        Event new_events = (Event)(fd_ctx->events & ~event);
        // 如果还有事件就是修改，否则是删除
        int op = new_events ? EPOLL_CTL_MOD : EPOLL_CTL_DEL;
        epoll_event epevent;
        epevent.events = EPOLLET | new_events;
        epevent.data.ptr = fd_ctx;

        int rt = epoll_ctl(m_epfd, op, fd_ctx->fd, &epevent);
        if (rt) {
            RARE_LOG_ERROR(g_logger) << "epoll_ctl(" << m_epfd << "," << op << ", " << fd << ", " << epevent.events
                                     << ") :" << rt << " (" << errno << ") (" << strerror(errno) << ")";
            return false;
        }
        // 待执行的事件数量--
        --m_pendingEventCount;
        // 更新事件
        fd_ctx->events = new_events;
        FdContext::EventContext& event_ctx = fd_ctx->getContext(event);
        fd_ctx->resetContext(event_ctx);
        return true;
    }

    bool IOManager::cancelEvent(int fd, Event event) {
        RWMutexType::ReadLock lock(&m_mutex);
        if (m_fdContexts.size() <= fd) {
            return false;
        }
        FdContext* fd_ctx = m_fdContexts[fd];
        lock.unlock();

        FdContext::MutexType::Lock lock2(&fd_ctx->mutex);
        if (!(fd_ctx->events & event)) {
            return false;
        }
        // 将事件从注册事件中移除
        Event new_events = (Event)(fd_ctx->events & ~event);
        // 如果还有事件就是修改，否则是删除
        int op = new_events ? EPOLL_CTL_MOD : EPOLL_CTL_DEL;
        epoll_event epevent;
        epevent.events = EPOLLET | new_events;
        epevent.data.ptr = fd_ctx;
        int rt = epoll_ctl(m_epfd, op, fd_ctx->fd, &epevent);
        if (rt) {
            RARE_LOG_ERROR(g_logger) << "epoll_ctl(" << m_epfd << "," << op << ", " << fd << ", " << epevent.events
                                     << ") :" << rt << " (" << errno << ") (" << strerror(errno) << ")";
            return false;
        }
        fd_ctx->triggerEvent(event);
        // 待执行的事件数量--
        --m_pendingEventCount;
        return true;
    }

    bool IOManager::cancalALL(int fd) {
        RWMutexType::ReadLock lock(&m_mutex);
        if (m_fdContexts.size() <= fd) {
            return false;
        }
        FdContext* fd_ctx = m_fdContexts[fd];
        lock.unlock();

        FdContext::MutexType::Lock lock2(&fd_ctx->mutex);
        if (!fd_ctx->events) {
            return false;
        }
        int op = EPOLL_CTL_DEL;
        epoll_event epevent;
        // 没有事件
        epevent.events = 0;
        epevent.data.ptr = fd_ctx;
        int rt = epoll_ctl(m_epfd, op, fd, &epevent);
        if (rt) {
            RARE_LOG_ERROR(g_logger) << "epoll_ctl(" << m_epfd << "," << op << ", " << fd << ", " << epevent.events
                                     << ") :" << rt << " (" << errno << ") (" << strerror(errno) << ")";
            return false;
        }
        if (fd_ctx->events & READ) {
            fd_ctx->triggerEvent(READ);
            --m_pendingEventCount;
        }

        if (fd_ctx->events & WRITE) {
            fd_ctx->triggerEvent(WRITE);
            --m_pendingEventCount;
        }

        RARE_ASSERT(fd_ctx->events == 0);
        return true;
    }

    // 父类动态转换成子类指针
    IOManager* IOManager::GetThis() {
        return dynamic_cast<IOManager*>(Scheduler::GetThis());
    }
    // 通知有任务
    void IOManager::tickle() {
        // 是否存在空闲线程
        if (!hasIdleThreads()) {
            return;
        }
        int rt = write(m_tickleFds[1], "T", 1);
        RARE_ASSERT(rt == 1);
    }
    bool IOManager::stopping() {
        uint64_t timeout = 0;
        return stopping(timeout);
    }
    bool IOManager::stopping(uint64_t& timeout) {
        timeout = getNextTimer();

        return timeout == ~0ull && m_pendingEventCount == 0 && Scheduler::stopping();
    }

    // 调度器无任务时执行
    void IOManager::idle() {
        RARE_LOG_INFO(g_logger) << "idle";
        epoll_event* events = new epoll_event[64]();
        std::shared_ptr<epoll_event> shared_events(events, [](epoll_event* ptr) {
            delete[] ptr;
        });
        while (true) {
            uint64_t next_timeout = 0;
            if (stopping(next_timeout)) {
                RARE_LOG_INFO(g_logger) << "name = " << getName() << ", idle stopping exit";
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

                /**
                 * 阻塞在这里，但有3中情况能够唤醒epoll_wait
                 * 1. 超时时间到了
                 * 2. 关注的 soket 有数据来了
                 * 3. 通过 tickle 往 pipe 里发数据，表明有任务来了
                 */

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

    void IOManager::onTimerInsertedAtFront() {
        tickle();
    }

    IOManager::FdContext::EventContext& IOManager::FdContext::getContext(Event event) {
        switch (event) {
        case IOManager::READ:
            return read;
        case IOManager::WRITE:
            return write;
        default:
            RARE_ASSERT2(false, "getContext");
        }
    }

    void IOManager::FdContext::resetContext(EventContext& ctx) {
        ctx.scheduler = nullptr;
        ctx.fiber.reset();
        ctx.cb = nullptr;
    }

    void IOManager::FdContext::triggerEvent(Event event) {
        RARE_ASSERT(events & event);
        // 触发该事件就将该事件从注册事件中删掉
        events = (Event)(events & ~event);
        EventContext& ctx = getContext(event);
        if (ctx.cb) {
            ctx.scheduler->schedule(&ctx.cb);
        } else {
            ctx.scheduler->schedule(&ctx.fiber);
        }
        ctx.scheduler = nullptr;
        return;
    }

}// namespace rare