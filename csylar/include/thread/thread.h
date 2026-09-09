/*************************************************
 * 描述：
 *
 * File：thread.h
 * Author：Cipher
 * Date：2026/1/8-10:00
 * Update：
 * ************************************************/

#ifndef RARE_THREAD_H
#define RARE_THREAD_H
#include <semaphore.h>

#include <string>

extern "C" {
#include <pthread.h>
}

#include <sys/types.h>

#include <functional>
#include <memory>
#include <thread>
using tid_t = pid_t;

namespace rare {
#pragma region Semaphore
    class Semaphore {
    public:
        Semaphore(uint32_t count = 0);

        ~Semaphore();

        void wait();

        void notify();

    private:
        Semaphore(const Semaphore&) = delete;

        Semaphore(const Semaphore&&) = delete;

        Semaphore& operator=(const Semaphore&) = delete;

    private:
        sem_t m_sem;
    };
#pragma endregion Semaphore

#pragma region Thread
    /**
     * @brief: 使用pthread 实现多线程，以及互斥量
     * TODO: 下个版本使用 c++标准库的 thread
     */
    class Thread {
    public:
        typedef std::shared_ptr<Thread> ptr;

        /**
         * @brief: 构造函数 构造一个线程
         * @param cb 执行的回调任务
         * @param name 线程名称
         */
        Thread(std::function<void()> cb, const std::string& name);

        /**
         * @brief: 析构函数，将线程分离
         */
        ~Thread();

        void join();

        const std::string& getName() const {
            return m_name;
        }
        pid_t getId() const {
            return m_id;
        }

        static void* run(void* arg);

        static Thread* GetThis();

        static const std::string& GetName();

        static void SetName(const std::string& name);

    private:
        Thread(const Thread&) = delete;

        Thread(const Thread&&) = delete;

        Thread& operator=(const Thread&) = delete;

    private:
        pid_t m_id = -1;
        pthread_t m_thread = 0;
        std::function<void()> m_cb;
        std::string m_name;

        Semaphore m_semaphore;
    };
#pragma endregion Thread
}// namespace rare


#endif//RARE_THREAD_H