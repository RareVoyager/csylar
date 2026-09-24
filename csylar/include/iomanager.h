/*************************************************
 * 描述: io调度模块
 *
 * File: iomanager.h
 * Author: Rare
 * Date: 2026/09/07-15:12
 * Update:
 * ************************************************/

#ifndef __RARE__IOMANAGER_H__
#define __RARE__IOMANAGER_H__

#include <fcntl.h>
#include <sys/epoll.h>
#include <unistd.h>

#include "thread/schedule.h"
#include "timer.h"

namespace rare {
    class IOManager : public Scheduler, public TimerManager {
    public:
        typedef std::shared_ptr<IOManager> ptr;
        typedef RWMutex RWMutexType;

        enum Event {
            /// @brief 无事件
            NONE = 0x0,
            /// @brief 读事件 EPOLLIN
            READ = 0x1,
            /// @brief 写事件 EPOLLOUT
            WRITE = 0x4,
        };

    private:
        /**
         * @brief socket 事件上下文类
         */
        struct FdContext {
            typedef Mutex MutexType;
            // 事件上下文
            struct EventContext {
                Scheduler* scheduler = nullptr;
                Fiber::ptr fiber;
                std::function<void()> cb;
            };

            /**
             * @brief 获取事件上下文类
             * @param[in] event 事件类型
             * @return 返回对应事件的上下文
             */
            EventContext& getContext(Event event);

            /**
             * @brief 重置事件上下文
             * @param[in, out] ctx 待重置的上下文类
             */
            void resetContext(EventContext& ctx);

            /**
             * @brief 触发事件
             * @param[in] event 事件类型
             */
            void triggerEvent(Event event);

            EventContext read;  // 读事件
            EventContext write; // 写事件
            int fd;             // 事件关联句柄
            Event events = NONE;// 已经注册的事件
            MutexType mutex;
        };

    public:
        IOManager(size_t threads = 1, bool use_caller = true, const std::string& name = "");
        ~IOManager();

        /**
         * @brief 添加事件
         * @param[in] fd socket句柄
         * @param[in] event 事件类型
         * @param[in] cb 事件回调函数
         * @return 添加成功返回0,失败返回-1
         */
        int addEvent(int fd, Event event, std::function<void()> cb = nullptr);

        /**
         * @brief 删除事件
         * @param[in] fd socket句柄
         * @param[in] event 事件类型
         * @attention 不会触发事件
         */
        int delEvent(int fd, Event event);

        /**
         * @brief 取消事件
         * @param[in] fd socket句柄
         * @param[in] event 事件类型
         * @attention 如果事件存在则触发事件
         */
        bool cancelEvent(int fd, Event event);

        /**
         * @brief 取消所有事件
         * @param[in] fd socket句柄
         */
        bool cancelAll(int fd);


        static IOManager* GetThis();

    protected:
        void tickle() override;
        bool stopping() override;
        /**
         * @brief 判断 IOManager 是否满足停止条件，并返回最近定时器的等待时间
         * @param[out] timeout 最近一个定时器距离到期的毫秒数；若不存在定时器，则为 ~0ull
         * @return true  无待执行调度任务、无活跃任务、无待处理 IO 事件、无定时器，且调度器已进入停止状态
         * @return false 尚不满足停止条件
         */
        bool stopping(uint64_t& timeout);
        void idle() override;

        void onTimerInsertedAtFront() override;

        void contextResize(size_t size);

    private:
        // epoll 文件句柄
        int m_epfd = 0;
        // pipe文件句柄，fd[0]表示读端, fd[1]表示写端
        int m_tickleFds[2];

        // 等待执行的事件数量
        std::atomic<size_t> m_pendingEventCount = 0;
        RWMutexType m_mutex;
        // socket事件上下文容器
        std::vector<FdContext*> m_fdContexts;
    };
}// namespace rare

#endif