#ifndef __RARE_FIBER_H
#define __RARE_FIBER_H

#include <ucontext.h>

#include <cstdint>
#include <functional>
#include <memory>

namespace rare {

    class Fiber : public std::enable_shared_from_this<Fiber> {
    public:
        typedef std::shared_ptr<Fiber> ptr;
        enum State {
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
        // 构造时一个协程，初始化id，新增全局计数，初始化私有成员变量
        // use_caller: true 协程结束时切换回主协程 false: 协程结束时切换回调度协程
        Fiber(std::function<void()> cb, size_t stacksize = 0, bool use_caller = false);
        ~Fiber();

        // 重置协程函数并重置状态 Init/ Term状态
        void reset(std::function<void()> cb);

        // 切换到当前协程并执行 一般是主协程切换到子协程
        void swapIn();
        // 切换到当前协程并执行 一般是子协程切换到主协程
        void swapOut();

        /**
         * @brief 将当前线程切换到执行状态
         * @pre 执行的为当前线程的主协程
         */
        void call();

        /**
         * @brief 将当前线程切换到后台
         * @pre 执行的为该协程
         * @post 返回到线程的主协程
         */
        void back();

    public:
        // 设置当前协程
        static void SetThis(Fiber* f);
        // 返回当前协程
        static Fiber::ptr GetThis();
        // 协程切换到后台，状态修改为Ready
        static void YieldToReady();
        // 协程切换到后台，状态修改为Hold
        static void YieldToHold();
        // 返回创建的协程总数量
        static uint64_t TotalFibers();

        // 获取协程Id
        static uint64_t GetFiberId();

        /**
         * @brief 协程执行函数
         * @post 执行完成返回到线程调度协程
         */
        static void MainFunc();


        /**
         * @brief 协程执行函数
         * @post 执行完成返回到线程主协程
         */
        static void CallerMainFunc();

        // 获取协程id
        uint64_t getId() {
            return m_id;
        }
        /**
         * @brief 返回协程状态
         */
        State getState() const {
            return m_state;
        }
        void state(State state) {
            m_state = state;
        }

    private:
        // 协程id
        uint64_t m_id = 0;
        // 协程栈大小
        uint32_t m_stacksizes = 0;
        // 协程运行状态
        State m_state = INIT;
        // 协程上下文
        ucontext_t m_ctx;
        // 协程运行栈指针
        void* m_stack = nullptr;
        // 协程执行的回调函数
        std::function<void()> m_cb;
    };
};// namespace rare

#endif