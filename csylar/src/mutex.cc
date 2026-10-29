#include "mutex.h"
#include "macro.h"
#include "schedule.h"

namespace rare {
    /**
     * @brief: 读写锁的具体实现s
     */
    RWMutex::RWMutex() {
        pthread_rwlock_init(&m_rwlock, nullptr);
    }

    RWMutex::~RWMutex() {
        pthread_rwlock_destroy(&m_rwlock);
    }

    void RWMutex::rdlock() {
        // 核心是共享
        pthread_rwlock_rdlock(&m_rwlock);
    }

    void RWMutex::wrlock() {
        // 核心是独占
        pthread_rwlock_wrlock(&m_rwlock);
    }

    void RWMutex::unlock() {
        pthread_rwlock_unlock(&m_rwlock);
    }

    Mutex::Mutex() {
        pthread_mutex_init(&m_mutex, nullptr);
    }

    Mutex::~Mutex() {
        pthread_mutex_destroy(&m_mutex);
    }

    void Mutex::lock() {
        pthread_mutex_lock(&m_mutex);
    }

    void Mutex::unlock() {
        pthread_mutex_unlock(&m_mutex);
    }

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

    CASLock::CASLock() {
        m_locked.clear();
    }

    CASLock::~CASLock() = default;

    void CASLock::lock() {
        // 返回 true 说明已经被占用，继续下一轮检查
        // 返回 false 说明原值未锁定，然后会将其设置为true
        // std::memory_order_acquire: 当前线程成功获取锁后，后面的内存访问不能被重排到获取锁之前。
        while (std::atomic_flag_test_and_set_explicit(&m_locked, std::memory_order_acquire))
            ;
    }

    void CASLock::unlock() {
        // std::memory_order_release: 当前线程在释放锁之前进行的内存访问，不能被重排到释放锁之后。
        std::atomic_flag_clear_explicit(&m_locked, std::memory_order_release);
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