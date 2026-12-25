#include "mutex.h"

#include "macro.h"
#include "schedule.h"

namespace rare {
    Spinlock::Spinlock() {
        pthread_spin_init(&m_spinlock, PTHREAD_PROCESS_PRIVATE);
    }

    Spinlock::~Spinlock() {
        pthread_spin_destroy(&m_spinlock);
    }

    void Spinlock::lock() {
        pthread_spin_lock(&m_spinlock);
    }
    void Spinlock::unlock() {
        pthread_spin_unlock(&m_spinlock);
    }

    FiberSemaphore::FiberSemaphore(size_t initial_concurrency) : m_concurrecy(initial_concurrency) {
    }

    FiberSemaphore::~FiberSemaphore() {
        RARE_ASSERT(m_waiters.empty());
    }

    bool FiberSemaphore::tryWait() {
        RARE_ASSERT(Scheduler::GetThis());
        {
            MutexType::Lock lock(&m_mutex);
            if (m_concurrecy > 0u) {
                --m_concurrecy;
                return true;
            }
            return false;
        }
    }

    void FiberSemaphore::wait() {
        RARE_ASSERT(Scheduler::GetThis());
        {
            MutexType::Lock lock(&m_mutex);
            if (m_concurrecy > 0u) {
                --m_concurrecy;
                return;
            }
            m_waiters.push_back(std::make_pair(Scheduler::GetThis(), Fiber::GetThis()));
        }
        Fiber::YieldToHold();
    }

    void FiberSemaphore::notify() {
        MutexType::Lock lock(&m_mutex);
        if (!m_waiters.empty()) {
            auto next = m_waiters.front();
            m_waiters.pop_front();
            next.first->schedule(next.second);
        } else {
            ++m_concurrecy;
        }
    }

}// namespace rare