#ifndef __RARE__IOMANAGER_H__
#define __RARE__IOMANAGER_H__

#include "thread/schedule.h"


#include <fcntl.h>
#include <sys/epoll.h>
#include <unistd.h>

namespace rare {
class IOManager : public Scheduler {
public:
    typedef std::shared_ptr<IOManager> ptr;
    typedef RWMutex RWMutexType;

    enum Event { NONE = 0x0, READ = 0x1, WRITE = 0x4 };
private:
    //socket时间上下文
    struct FdContext {
        typedef Mutex MutexType;
        // 事件上下文
        struct EventContext {
            Scheduler* scheduler = nullptr;
            Fiber::ptr fiber;
            std::function<void()> cb;
        };
        /**
         * @brief 获取对应上下文
         */
        EventContext& getContext(Event event) {
            switch(event) {
            case IOManager::READ:
                return read;
            case IOManager::WRITE:
                return write;
            default:
                RARE_ASSERT2(false, "getContext");
            }
        }

        /**
         * @brief 重置事件上下文
         */
        void resetContext(EventContext& ctx) {
            ctx.scheduler = nullptr;
            ctx.fiber.reset();
            ctx.cb = nullptr;
        }

        /**
         * @brief 触发事件
         */
        void triggerEvent(Event event) {
            RARE_ASSERT(events & event);
            // 触发该事件就将该事件从注册事件中删掉
            events = (Event)(events & ~event);
            EventContext& ctx = getContext(event);
            if(ctx.cb) {
                ctx.scheduler->schedule(&ctx.cb);
            } else {
                ctx.scheduler->schedule(&ctx.fiber);
            }
            ctx.scheduler = nullptr;
            return;
        }

        EventContext read;    // 读事件
        EventContext write;   // 写事件
        int fd;               // 事件关联句柄
        Event events = NONE;  // 已经注册的事件
        MutexType mutex;
    };
public:
    IOManager(size_t threads = 1, bool use_caller = true,
              const std::string& name = "");
    ~IOManager();
    // 1 success 0 retry -1 error
    int addEvent(int fd, Event event, std::function<void()> cb = nullptr);
    int delEvent(int fd, Event event);
    bool cancelEvent(int fd, Event event);

    bool cancalALL(int fd);

    void contextResize(size_t size);

    static IOManager* GetThis();
protected:
    void tickle() override;
    bool stopping() override;
    bool stopping(uint64_t& timeout);
    void idle() override;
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
}  // namespace rare

#endif