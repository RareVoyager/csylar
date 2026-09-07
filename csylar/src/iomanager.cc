#include "iomanager.h"

namespace rare
{
    IOManager::IOManager(size_t threads, bool use_caller, const std::string& name)
    {
        m_epfd = epoll_create(5000);
        RARE_ASSERT(m_epfd > 0);
        int rt = pipe(m_tickleFds);
        RARE_ASSERT(rt);

        epoll_event event;
        memset(&event, 0, sizeof(epoll_event));
        event.events = EPOLLIN | EPOLLET;
        event.data.fd = m_tickleFds[0];
        rt = fcntl(m_tickleFds[0], F_SETFL, O_NONBLOCK);
        RARE_ASSERT(rt);

        rt = epoll_ctl(m_epfd, EPOLL_CTL_ADD, m_tickleFds[0], &event);
        RARE_ASSERT(rt);
        m_fdContexts.resize(64);
        start();
    }
    IOManager::~IOManager()
    {
        stop();
        close(m_epfd);
        close(m_tickleFds[0]);
        close(m_tickleFds[1]);
        for (size_t i = 0; i < m_fdContexts.size(); i++)
        {
            delete m_fdContexts[i];
        }
    }

    void IOManager::contextResize(size_t size)
    {
        m_fdContexts.resize(size);
        for (size_t i = 0; i < m_fdContexts.size(); ++i)
        {
            if (!m_fdContexts[i])
            {
                m_fdContexts[i] = new FdContext();
                m_fdContexts[i]->fd = i;
            }
        }
    }

    // 1 success 0 retry -1 error
    int IOManager::addEvent(int fd, Event event, std::function<void()> cb)
    {
        FdContext* fd_ctx = nullptr;
        RWMutexType::ReadLock lock(&m_mutex);
        if (m_fdContexts.size() > fd)
        {
            fd_ctx = m_fdContexts[fd];
            lock.unlock();
        }
        else
        {
            lock.unlock();
            RWMutexType::WriteLock lock2(&m_mutex);
            contextResize(m_fdContexts.size() * 1.5);
            fd_ctx = m_fdContexts[fd];
        }
        // FdContext::Mutex::Lock lock2(&fd_ctx->mutex);
        if (fd_ctx->m_event & event)
        {
        }
        return 0;
    }
    int IOManager::delEvent(int fd, Event event)
    {
        return 0;
    }
    bool IOManager::cancelEvent(int fd, Event event)
    {
        return true;
    }

    bool IOManager::cancalALL(int fd)
    {
        return true;
    }


    IOManager* IOManager::GetThis()
    {
        return nullptr;
    }
}// namespace rare