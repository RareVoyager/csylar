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

        void unlock() {
            if (m_locked) {
                m_rdmutex->unlock();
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

        void unlock() {
            if (m_locked) {
                m_wrmutex->unlock();
                m_locked = false;
            }
        }

    private:
        _ClassT* m_wrmutex;
        bool m_locked;
    };

    class Mutex : public Noncopyable {
    public:
        typedef ScopedLockImpl<Mutex> Lock;

        Mutex();

        ~Mutex();

        void lock();

        void unlock();

    private:
        pthread_mutex_t m_mutex;
    };

    class RWMutex : public Noncopyable {
    public:
        // 读锁，可能多个线程共享
        typedef ReadScopedLockImpl<RWMutex> ReadLock;
        // 写锁，独占式
        typedef WriteScopedLockImpl<RWMutex> WriteLock;

        RWMutex();

        ~RWMutex();

        void rdlock();

        void wrlock();

        void unlock();

    private:
        pthread_rwlock_t m_rwlock;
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


    /// @brief 原子锁
    class CASLock : public Noncopyable {
    public:
        typedef ScopedLockImpl<CASLock> Lock;
        CASLock();
        ~CASLock();
        void lock();

        void unlock();

    private:
        // 原子布尔标志
        volatile std::atomic_flag m_locked;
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
