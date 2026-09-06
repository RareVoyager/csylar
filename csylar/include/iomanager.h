#ifndef __RARE__IOMANAGER_H__
#define __RARE__IOMANAGER_H__

#include "thread/schedule.h"


#include <fcntl.h>
#include <sys/epoll.h>
#include <unistd.h>

namespace rare
{
    class IOManager : public Scheduler
    {
    public:
        typedef std::shared_ptr<IOManager> ptr;
        typedef RWMutex RWMutexType;

        enum Event
        {
            NONO = 0x0,
            READ = 0x1,
            WRITE = 0x2
        };

    private:
        struct FdContext
        {
            typedef Mutex MutexType;
            struct EventContext
            {
                Scheduler* scheduler = nullptr;
                Fiber::ptr fiber;
                std::function<void()> cb;
            };

            EventContext read;// 读事件

            EventContext write;  // 写事件
            int fd;              // 事件关联句柄
            Event m_event = NONE;// 已经注册的事件
            Mutex mutex;
        };

    public:
        IOManager(size_t threads = 1, bool use_caller = true, const std::string& name = "");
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
        void idle() override;

    private:
        int m_epfd = 0;
        int m_tickleFds[2];

        std::atomic<size_t> m_pendingEventCount = 0;
        RWMutexType m_mutex;
        std::vector<FdContext*> m_fdContexts;
    };
}// namespace rare

#endif