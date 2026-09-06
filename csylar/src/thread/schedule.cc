#include "thread/schedule.h"

namespace rare
{
    static rare::Logger::ptr g_logger = RARE_LOG_NAME("system");
    static thread_local Scheduler* t_scheduler = nullptr;
    // 主协程
    static thread_local Fiber* t_scheduler_fiber = nullptr;

    Scheduler::Scheduler(size_t threads, bool use_caller, const std::string& name)
        : m_name(name)
    {

        RARE_ASSERT(threads > 0);
        if (use_caller)
        {
            // 初始化一个主协程
            rare::Fiber::GetThis();
            --threads;
            // 防止协程初始化失败
            RARE_ASSERT(GetThis() == nullptr);
            t_scheduler = this;
            m_rootFiber.reset(new Fiber(std::bind(&Scheduler::run, this), 0));
            t_scheduler_fiber = m_rootFiber.get();
            rare::Thread::SetName(m_name);
            m_rootThread = rare::GetThreadId();
            m_threadIds.push_back(m_rootThread);
        }
        else
        {
            m_rootThread = -1;
        }
        m_threadCount = threads;
    }

    Scheduler::~Scheduler()
    {
        RARE_ASSERT(m_stopping);
        if (GetThis() == this)
        {
            t_scheduler = nullptr;
        }
    }

    Scheduler* Scheduler::GetThis()
    {
        return t_scheduler;
    }


    Fiber* Scheduler::GetMainFiber()
    {
        return t_scheduler_fiber;
    }

    void Scheduler::start()
    {
        Mutex::Lock lock(&m_mutex);
        // 说明已经启动
        if (!m_stopping)
        {
            return;
        }
        m_stopping = false;
        RARE_ASSERT(m_threads.empty());
        m_threads.resize(m_threadCount);
        for (size_t i = 0; i < m_threadCount; i++)
        {
            m_threads[i].reset(new Thread(std::bind(&Scheduler::run, this), m_name + "_" + std::to_string(i)));
            m_threadIds.push_back(m_threads[i]->getId());
        }
        lock.unlock();
    }

    void Scheduler::stop()
    {
        m_autoStop = true;
        if (m_rootFiber && m_threadCount == 0 && (m_rootFiber->getState() == Fiber::TERM || m_rootFiber->getState() == Fiber::INIT))
        {
            RARE_LOG_INFO(g_logger) << this << "stopped";
            m_stopping = true;
            if (stopping())
            {
                return;
            }
        }

        if (m_rootThread != -1)
        {
            RARE_ASSERT(GetThis() == this);
        }
        else
        {
            RARE_ASSERT(GetThis() != this);
        }

        for (size_t i = 0; i < m_threadCount; i++)
        {
            tickle();
        }
        if (m_rootFiber)
        {
            tickle();
        }

        if (m_rootFiber)
        {
            if (!stopping())
            {
                m_rootFiber->call();
            }
        }

        std::vector<Thread::ptr> thrs;
        {
            Mutex::Lock lock(&m_mutex);
            thrs.swap(m_threads);
        }
        for (auto& i: thrs)
        {
            i->join();
        }
    }

    void Scheduler::switchTo(int thread)
    {
        RARE_ASSERT(Scheduler::GetThis() != nullptr);
        if (Scheduler::GetThis() == this)
        {
            if (thread == -1 || thread == rare::GetThreadId())
            {
                return;
            }
        }
        Fiber::YieldToHold();
    }

    std::ostream& Scheduler::dump(std::ostream& os)
    {
        os << "[Scheduler name=" << m_name
           << " size=" << m_threadCount
           << " active_count=" << m_activeThreadCount
           << " idle_count=" << m_idleThreadCount
           << " stopping=" << m_stopping
           << " ]" << std::endl
           << "    ";
        for (size_t i = 0; i < m_threadIds.size(); ++i)
        {
            if (i)
            {
                os << ", ";
            }
            os << m_threadIds[i];
        }
        return os;
    }

    void Scheduler::run()
    {
        RARE_LOG_DEBUG(g_logger) << m_name << " run";
        // set_hook_enable();
        setThis();
        // 如果当前不是 rootThread，那么当前工作线程第一次进入调度器时。把当前线程本身包装成主协程
        if (rare::GetThreadId() != m_rootThread)
        {
            t_scheduler_fiber = Fiber::GetThis().get();
        }

        // 空闲协程，在没有任务时执行
        Fiber::ptr idle_fiber(new Fiber(std::bind(&Scheduler::idle, this)));
        Fiber::ptr cb_fiber;
        // 本次从队列中取出的任务
        FiberAndThread ft;
        while (true)
        {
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
                while (it != m_fibers.end())
                {
                    // 情况1: 当前任务指定了工作线程
                    if (it->thread != -1 && it->thread != rare::GetThreadId())
                    {
                        ++it;
                        tickle_me = true;
                        continue;
                    }
                    //切薄任务包含Fiber 或callback
                    RARE_ASSERT(it->fiber || it->cb);
                    // 情况2: 任务已经在执行了
                    if (it->fiber && it->fiber->getState() == Fiber::EXEC)
                    {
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
            // 通知其他线程
            if (tickle_me)
            {
                tickle();
            }

            // 真正执行任务
            // ft已经是一个Fiber了，直接swapIn()
            if (ft.fiber && (ft.fiber->getState() != Fiber::TERM && ft.fiber->getState() != Fiber::EXCEPT))
            {
                ft.fiber->swapIn();
                // 执行结束后重新回到这里，表示当前线程不再执行这个任务
                --m_activeThreadCount;

                // 检测执行后的状态
                // 说明主动让出了cpu，此时应该重新加入队列
                if (ft.fiber->getState() == Fiber::READY)
                {
                    // schedule(ft.fiber);
                }
                // 其他则认为是某种挂起状态
                else if (ft.fiber->getState() != Fiber::TERM && ft.fiber->getState() != Fiber::EXCEPT)
                {
                    ft.fiber->state(Fiber::HOLD);
                }
                // 清理当前任务引用
                ft.reset();
            }
            // 如果只是回调函数，需要先包装成Fiber
            else if (ft.cb)
            {
                if (cb_fiber)
                {
                    // Fiber的重置
                    cb_fiber->reset(ft.cb);
                }
                else
                {
                    // shared_ptr 的重置
                    cb_fiber.reset(new Fiber(ft.cb));
                }

                ft.reset();
                cb_fiber->swapIn();
                --m_activeThreadCount;
                if (cb_fiber->getState() == Fiber::READY)
                {
                    // schedule(cb_fiber);
                    cb_fiber.reset();
                }
                else if (cb_fiber->getState() == Fiber::EXCEPT || cb_fiber->getState() == Fiber::TERM)
                {
                    cb_fiber = nullptr;
                }
                else
                {
                    cb_fiber->state(Fiber::HOLD);
                    cb_fiber.reset();
                }
            }
            // 没有任务的情况，既没有Fiber也没有callback
            else
            {
                // 计数修正
                if (is_active)
                {
                    --m_activeThreadCount;
                    continue;
                }
                if (idle_fiber->getState() == Fiber::TERM)
                {
                    RARE_LOG_INFO(g_logger) << "idle fiber term";
                    break;
                }
                // 切换到idle协程，可能是epoll_wait() 等待
                ++m_idleThreadCount;
                idle_fiber->swapIn();
                --m_idleThreadCount;
                if (idle_fiber->getState() != Fiber::TERM && idle_fiber->getState() != Fiber::EXCEPT)
                {
                    idle_fiber->state(Fiber::HOLD);
                }
            }
        }
    }

    void Scheduler::setThis()
    {
        t_scheduler = this;
    }

    bool Scheduler::stopping()
    {
        Mutex::Lock lock(&m_mutex);
        return m_autoStop && m_stopping && m_fibers.empty() && m_activeThreadCount == 0;
    }


    void Scheduler::tickle()
    {
        RARE_LOG_INFO(g_logger) << "tickle";
    }
    void Scheduler::idle()
    {
        RARE_LOG_INFO(g_logger) << "idle";
        while (!stopping())
        {
            rare::Fiber::YieldToHold();
        }
    }
    SchedulerSwitcher::SchedulerSwitcher(Scheduler* target)
    {
        m_caller = Scheduler::GetThis();
        if (target)
        {
            target->switchTo();
        }
    }
    SchedulerSwitcher::~SchedulerSwitcher()
    {
        if (m_caller)
        {
            m_caller->switchTo();
        }
    }
}// namespace rare
