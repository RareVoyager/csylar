#ifndef RARE_FIBER_H
#define RARE_FIBER_H

#include <include/thread/thread.h>
#include <memory>
#include <ucontext.h>

namespace rare
{

    class Fiber : std::enable_shared_from_this<Fiber>
    {
    public:
        typedef std::shared_ptr<Fiber> ptr;
        enum State
        {
            INIT, /// 初始化状态
            HOLD, /// 暂停状态
            EXEC, /// 执行中状态
            TERM, /// 结束状态
            READY,/// 准备好可执行
            EXCEPT/// 异常状态
        };

    private:
        // 禁止无参构造
        Fiber();

    public:
        Fiber(std::function<void()> cb, size_t stacksize = 0);
        ~Fiber();

        // 重置协程函数并重置状态 Init/ Term状态
        void reset(std::function<void> cb);

        // 切换到当前协程执行
        void swapIn();
        // 切换到后台
        void swapOut();

    public:
        设置当前协程
        static void SetThis(Fiber* f);
        // 返回当前协程
        static Fiber::ptr GetThis();
        void swapIn();
        // 协程切换到后台，状态修改为Ready
        static void YieldToReady();
        // 协程切换到后台，状态修改为Hold
        static void YieldToHold();
        // 返回创建的协程总数量
        static uint64_t TotalFibers();

        static uint64_t GetFiberId();
        static void MainFunc();

    private:
        uint64_t m_id = 0;
        uint32_t m_stacksizes = 0;
        State m_state = INIT;
        ucontext_t m_ctx;
        void* m_stack = nullptr;
        std::function<void()> m_cb;

        uint64_t getId() return
        {
            m_id;
        };
    };
};// namespace rare

#endif