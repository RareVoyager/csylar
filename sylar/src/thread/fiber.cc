#include <atomic>
#include <sstream>

#include <boost/context/fixedsize_stack.hpp>
#include <include/config/config.h>
#include <include/logger/logger.h>
#include <include/macro.h>
#include <include/thread/fiber.h>

namespace rare
{
    static std::atomic<uint64_t> s_fiber_id{0};
    static std::atomic<uint64_t> s_fiber_count{0};

    static thread_local Fiber* t_fiber = nullptr;
    static thread_local std::shared_ptr<Fiber::ptr> t_fiber = nullptr;

    static ConfigVar<uint32_t>::ptr g_fiber_stack_size = Config::Lookup<uint32_t>("fiber.stack_size", 1024 * 1024, "fiber stack size");

    class MallocStackAllocator
    {
    public:
        static void* Alloc(size_t size)
        {
            return malloc(size);
        }

        static void Dealloc(void* vp, size_t size)
        {
            return free(vp);
        }
    };

    using StackAllocator = MallocStackAllocator;

    Fiber::Fiber()
    {
        m_state = EXEC;
        SetThis(this);

        if (getcontext(&m_ctx))
        {
            RARE_ASSERT2(false, "getcontext");
        }
        ++s_fiber_count;
    }
    Fiber::Fiber(std::function<void()> cb, size_t stacksize)
        : m_id(++s_fiber_id), m_cb(cb)
    {
        ++s_fiber_count;
        m_stacksizes = stacksize ? stacksize : g_fiber_stack_size->getValue();
        // 申请内存空间
        m_stack = StackAllocator::Alloc(m_stacksizes);
        if (getcontext(&m_ctx))
        {
            RARE_ASSERT2(false, "getcontext");
        }
        // 关联上下文
        m_ctx.uc_link = nullptr;
        m_ctx.uc_stack.ss_sp = m_stack;
        m_ctx.uc_stack.ss_size = m_stacksizes;


        makecontext(&m_ctx, &Fiber::MainFunc, 0);
    }

    Fiber::~Fiber()
    {
        --s_fiber_count;
        if (m_stack)
        {
            RARE_ASSERT(m_state == TERM || m_state == INIT);
            StackAllocator::Dealloc(m_stack, m_stacksizes);
        }
        else
        {
            // 没有栈说明是主协程
            RARE_ASSERT(!m_cb);
            RARE_ASSERT(m_state == EXEC);
            if (t_fiber == this)
            {
                SetThis(nullptr);
            }
        }
    }
};// namespace rare