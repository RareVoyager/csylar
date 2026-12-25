/*************************************************
 * 描述：
 *
 * File：mutex.h
 * Author：Cipher
 * Date：2026/1/8-18:57
 * Update：
 * ************************************************/

#ifndef RARE_MUTEX_H
#define RARE_MUTEX_H
#include <pthread.h>

#include <atomic>
#include <list>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <utility>

#include "fiber.h"
#include "noncopyable.h"


namespace rare {
    template<typename _ClassT>
    struct ScopedLockImpl : public Noncopyable {
    public:
        ScopedLockImpl(_ClassT* mutex) : m_mutex(mutex) {
            m_mutex->lock();
            m_locked = true;
        }

        ~ScopedLockImpl() {
            unlock();
        }

        void lock() {
            if (!m_locked) {
                m_mutex->lock();
                m_locked = true;
            }
        }

        void unlock() {
            if (m_locked) {
                m_mutex->unlock();
                m_locked = false;
            }
        }

    private:
        _ClassT* m_mutex;
        bool m_locked;
    };

    template<typename _ClassT>
    struct ReadScopedLockImpl : public Noncopyable {
    public:
        ReadScopedLockImpl(_ClassT* mutex) : m_rdmutex(mutex) {
            m_rdmutex->rdlock();
            m_locked = true;
        }

        ~ReadScopedLockImpl() {
            unlock();
        }

        void lock() {
            if (!m_locked) {
                m_rdmutex->rdlock();
                m_locked = true;
            }
        }

        // 调用std::shared_mutex
        void unlock() {
            if (m_locked) {
                m_rdmutex->rdunlock();
                m_locked = false;
            }
        }

    private:
        _ClassT* m_rdmutex;
        bool m_locked;
    };

    template<typename _ClassT>
    struct WriteScopedLockImpl : public Noncopyable {
    public:
        WriteScopedLockImpl(_ClassT* mutex) : m_wrmutex(mutex) {
            m_wrmutex->wrlock();
            m_locked = true;
        }

        ~WriteScopedLockImpl() {
            unlock();
        }

        void lock() {
            if (!m_locked) {
                m_wrmutex->wrlock();
                m_locked = true;
            }
        }

        // std::shared_mutex::unlock()
        void unlock() {
            if (m_locked) {
                m_wrmutex->wrunlock();
                m_locked = false;
            }
        }

    private:
        _ClassT* m_wrmutex;
        bool m_locked;
    };

    /**
     * @brief 基于std::mutex来重写
     */
    class Mutex : public Noncopyable {
    public:
        using Lock = ScopedLockImpl<Mutex>;

        Mutex() = default;
        ~Mutex() = default;

        void lock() {
            m_mutex.lock();
        }

        void unlock() {
            m_mutex.unlock();
        }

        bool try_lock() {
            return m_mutex.try_lock();
        }

    private:
        std::mutex m_mutex;
    };

    class RWMutex : public Noncopyable {
    public:
        // 读锁，可能多个线程共享
        typedef ReadScopedLockImpl<RWMutex> ReadLock;
        // 写锁，独占式
        typedef WriteScopedLockImpl<RWMutex> WriteLock;

        RWMutex() = default;

        ~RWMutex() = default;

        void rdlock() {
            m_mutex.lock_shared();
        }

        void rdunlock() {
            m_mutex.unlock_shared();
        }

        void wrlock() {
            m_mutex.lock();
        }

        void wrunlock() {
            m_mutex.unlock();
        }

        // 兼容c++
        void lock_shared() {
            m_mutex.lock_shared();
        }
        void unlock_shared() {
            m_mutex.unlock_shared();
        }
        void lock() {
            m_mutex.lock();
        }
        void unlock() {
            m_mutex.unlock();
        }

    private:
        std::shared_mutex m_mutex;
    };

    /// @brief 自旋锁
    class Spinlock : public Noncopyable {
    public:
        typedef ScopedLockImpl<Spinlock> Lock;

        Spinlock();

        ~Spinlock();

        void lock();

        void unlock();

    private:
        pthread_spinlock_t m_spinlock;
    };


    /// @brief 自旋锁 std实现
    class CASLock : public Noncopyable {
    public:
        typedef ScopedLockImpl<CASLock> Lock;
        CASLock() {
            m_locked.clear();
        }
        ~CASLock() = default;
        void lock() {
            while (true) {
                // 尝试原子抢锁
                if (!m_locked.test_and_set(std::memory_order_acquire)) {
                    return;
                }
                while (m_locked.test(std::memory_order_relaxed)) {
#if defined(__x86_64__) || defined(__i386__)
                    __builtin_ia32_pause();
#elif defined(__aarch64__)
                    asm volatile("yield" ::: "memory");
#else
                    std::this_thread::yield();
#endif
                }
            }
        }

        void unlock() {
            m_locked.clear(std::memory_order_release);
        }

    private:
        // 原子布尔标志
        std::atomic_flag m_locked;
    };

    class Scheduler;
    class FiberSemaphore : Noncopyable {
    public:
        typedef Spinlock MutexType;
        FiberSemaphore(size_t initial_concurrency = 0);
        ~FiberSemaphore();

        bool tryWait();
        void wait();
        void notify();

        size_t getConcurrency() const {
            return m_concurrecy;
        }
        void reset() {
            m_concurrecy = 0;
        }


    private:
        MutexType m_mutex;
        std::list<std::pair<Scheduler*, Fiber::ptr> > m_waiters;
        size_t m_concurrecy;
    };

}// namespace rare

#endif// RARE_MUTEX_H
