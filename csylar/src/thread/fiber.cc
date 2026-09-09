#include "thread/fiber.h"

#include <atomic>
#include <boost/context/fixedsize_stack.hpp>
#include <sstream>

#include "config.h"
#include "logger.h"
#include "macro.h"
#include "thread/schedule.h"

namespace rare {
    //当前协程ID
    static std::atomic<uint64_t> s_fiber_id{0};
    //全局计数
    static std::atomic<uint64_t> s_fiber_count{0};

    // 当前正在运行的协程
    static thread_local Fiber* t_fiber = nullptr;
    // 当前线程原始主协程
    static thread_local Fiber::ptr t_threadFiber = nullptr;

    static ConfigVar<uint32_t>::ptr g_fiber_stack_size = Config::Lookup<uint32_t>(
            "fiber.stack_size", 1024 * 1024, "fiber stack size");

    static auto g_logger = RARE_LOG_ROOT();

    // 自定义的内存分配器
    class MallocStackAllocator {
    public:
        static void* Alloc(size_t size) {
            return malloc(size);
        }

        static void Dealloc(void* vp, size_t size) {
            return free(vp);
        }
    };

    using StackAllocator = MallocStackAllocator;

    // 默认无参构造
    Fiber::Fiber() {
        m_state = EXEC;
        SetThis(this);

        if (getcontext(&m_ctx)) {
            RARE_ASSERT2(false, "getcontext");
        }
        ++s_fiber_count;
    }

    // 外部使用的有参构造
    Fiber::Fiber(std::function<void()> cb, size_t stacksize, bool use_caller)
        : m_id(++s_fiber_id), m_cb(cb) {
        ++s_fiber_count;
        m_stacksizes = stacksize ? stacksize : g_fiber_stack_size->getValue();
        // 申请内存空间
        m_stack = StackAllocator::Alloc(m_stacksizes);
        if (getcontext(&m_ctx)) {
            RARE_ASSERT2(false, "getcontext");
        }
        // uc_link: 当前上下文执行完之后，自动切换到哪个上下文。nullptr表示 没有自动指定后继上下文。
        m_ctx.uc_link = nullptr;
        // ss_sp 是 stack pointer/base 的意思，这个上下文使用哪块内存作为自己的栈。
        m_ctx.uc_stack.ss_sp = m_stack;
        // 这块栈内存多大
        m_ctx.uc_stack.ss_size = m_stacksizes;

        // 把一个已有的 ucontext_t 修改成一个“未来第一次恢复时，从指定函数开始执行”的上下文。
        if (!use_caller) {
            makecontext(&m_ctx, &Fiber::MainFunc, 0);
        } else {
            makecontext(&m_ctx, &Fiber::CallerMainFunc, 0);
        }
    }

    Fiber::~Fiber() {
        --s_fiber_count;
        if (m_stack) {
            RARE_ASSERT(m_state == TERM || m_state == INIT || m_state == EXCEPT);
            StackAllocator::Dealloc(m_stack, m_stacksizes);
        } else {
            // 没有栈说明是主协程
            RARE_ASSERT(!m_cb);
            RARE_ASSERT(m_state == EXEC);
            if (t_fiber == this) {
                SetThis(nullptr);
            }
        }
    }


    // 重置协程函数并重置状态 Init/ Term状态 目的是重复利用内存
    void Fiber::reset(std::function<void()> cb) {
        RARE_ASSERT(m_stack);
        RARE_ASSERT(m_state == TERM || m_state == INIT || m_state == EXCEPT);

        m_cb = cb;
        // 重新初始化uncontext对象
        if (getcontext(&m_ctx)) {
            RARE_ASSERT2(false, "getcontext");
        }
        m_ctx.uc_link = nullptr;
        m_ctx.uc_stack.ss_sp = m_stack;
        m_ctx.uc_stack.ss_size = m_stacksizes;

        makecontext(&m_ctx, &Fiber::MainFunc, 0);
        m_state = INIT;
    }

    // 切换到当前协程并执行 一般是调度(Scheduler)主协程切换到子协程
    void Fiber::swapIn() {
        SetThis(this);
        RARE_ASSERT(m_state != EXEC);
        m_state = EXEC;

        if (swapcontext(&Scheduler::GetMainFiber()->m_ctx, &m_ctx)) {
            RARE_ASSERT2(false, "swapcontext");
        }
    }

    // 切换到当前协程并执行 一般是子协程切换到调度主协程(Scheduler)
    void Fiber::swapOut() {
        SetThis(Scheduler::GetMainFiber());

        if (swapcontext(&m_ctx, &Scheduler::GetMainFiber()->m_ctx)) {
            RARE_ASSERT2(false, "swapcontext");
        }
    }

    // 从协程主协程切换到当前协程
    void Fiber::call() {
        SetThis(this);
        m_state = EXEC;
        if (swapcontext(&t_threadFiber->m_ctx, &m_ctx)) {
            RARE_ASSERT2(false, "swapcontext");
        }
    }

    // 切换为线程的主协程
    void Fiber::back() {
        SetThis(t_threadFiber.get());
        if (swapcontext(&m_ctx, &t_threadFiber->m_ctx)) {
            RARE_ASSERT2(false, "swapcontext");
        }
    }

    void Fiber::SetThis(Fiber* f) {
        t_fiber = f;
    }

    Fiber::ptr Fiber::GetThis() {
        if (t_fiber) {
            return t_fiber->shared_from_this();
        }

        // 此时已经设置t_fiber了, 因此不会触发断言
        Fiber::ptr main_fiber(new Fiber);
        RARE_ASSERT(t_fiber == main_fiber.get());

        t_threadFiber = main_fiber;
        return t_fiber->shared_from_this();
    }

    // 协程切换到后台，状态修改为 Ready
    void Fiber::YieldToReady() {
        Fiber::ptr cur = GetThis();
        cur->m_state = READY;
        cur->swapOut();
    }
    // 协程切换到后台，状态修改为 Hold
    void Fiber::YieldToHold() {
        Fiber::ptr cur = GetThis();
        RARE_ASSERT(cur->m_state == EXEC);
        // cur->m_state = HOLD;
        cur->swapOut();
    }

    // 返回协程总数
    uint64_t Fiber::TotalFibers() {
        return s_fiber_count;
    }

    void Fiber::MainFunc() {
        Fiber::ptr cur = GetThis();
        RARE_ASSERT(cur);
        try {
            cur->m_cb();
            cur->m_cb = nullptr;
            cur->m_state = TERM;
        } catch (std::exception& ex) {
            cur->m_state = EXCEPT;
            RARE_LOG_ERROR(g_logger) << "Fiber Except" << ex.what()
                                     << " fiber_id=" << cur->getId() << std::endl
                                     << rare::BacktraceToString();
        } catch (...) {
            cur->m_state = EXCEPT;
            RARE_LOG_ERROR(g_logger)
                    << "Fiber Except" << " fiber_id=" << cur->getId() << std::endl
                    << rare::BacktraceToString();
        }
        // 获取裸指针，此时引用计数 -1，防止析构错误
        Fiber* raw_ptr = cur.get();
        cur.reset();
        raw_ptr->swapOut();
        RARE_ASSERT2(false,
                     "never reach fiber_id=" + std::to_string(raw_ptr->getId()));
    }

    void Fiber::CallerMainFunc() {
        Fiber::ptr cur = GetThis();
        RARE_ASSERT(cur);
        try {
            cur->m_cb();
            cur->m_cb = nullptr;
            cur->m_state = TERM;
        } catch (std::exception& ex) {
            cur->m_state = EXCEPT;
            RARE_LOG_ERROR(g_logger) << "Fiber Except" << ex.what()
                                     << " fiber_id=" << cur->getId() << std::endl
                                     << rare::BacktraceToString();
        } catch (...) {
            cur->m_state = EXCEPT;
            RARE_LOG_ERROR(g_logger)
                    << "Fiber Except" << " fiber_id=" << cur->getId() << std::endl
                    << rare::BacktraceToString();
        }

        Fiber* raw_ptr = cur.get();
        cur.reset();
        raw_ptr->back();
        RARE_ASSERT2(false,
                     "never reach fiber_id=" + std::to_string(raw_ptr->getId()));
    }

    uint64_t Fiber::GetFiberId() {
        if (t_fiber) {
            return t_fiber->getId();
        }
        return 0;
    }
};// namespace rare