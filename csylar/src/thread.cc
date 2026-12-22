#include "thread.h"

#include <semaphore.h>

#include <cerrno>
#include <stdexcept>
#include <utility>

#include "logger.h"
#include "util.h"


namespace rare {
    Semaphore::Semaphore(uint32_t count) {
        if (sem_init(&m_sem, 0, count)) {
            throw std::logic_error("sem_init failed");
        }
    }

    Semaphore::~Semaphore() {
        sem_destroy(&m_sem);
    }

    void Semaphore::wait() {
        while (sem_wait(&m_sem) == -1) {
            if (errno == EINTR) {
                continue;
            }
            throw std::logic_error("sem_wait failed");
        }
    }

    void Semaphore::notify() {
        if (sem_post(&m_sem)) {
            throw std::logic_error("sem_post failed");
        }
    }


    static thread_local Thread* t_thread = nullptr;
    static thread_local std::string t_thread_name = "UNKNOW";

    static Logger::ptr system_logger = RARE_LOG_NAME("system");

    Thread* Thread::GetThis() {
        return t_thread;
    }

    const std::string& Thread::GetName() {
        return t_thread_name;
    }


    void Thread::SetName(const std::string& name) {
        if (t_thread) {
            t_thread->m_name = name;
        }
        t_thread_name = name;
    }


    Thread::Thread(std::function<void()> cb, const std::string& name)
        : m_cb(std::move(cb)),
          m_name(name.empty() ? "UNKNOW" : name) {
        int rt = pthread_create(&m_thread, nullptr, &Thread::run, this);
        if (rt) {
            RARE_LOG_ERROR(system_logger) << "pthread_create thread faild rt = " << rt << "thread name = " << name;
            throw std::logic_error("pthread_create thread error");
        }
        m_semaphore.wait();
    }

    Thread::~Thread() {
        rare::Mutex::Lock lock(&m_mutex);
        if (m_thread) {
            pthread_detach(m_thread);
            m_thread = 0;
        }
    }

    void Thread::join() {
        if (this == t_thread) {
            RARE_LOG_WARN(system_logger) << "thread cannot join itself, name=" << m_name;
            return;
        }

        rare::Mutex::Lock lock(&m_mutex);
        if (m_thread) {
            int rt = pthread_join(m_thread, nullptr);
            if (rt) {
                RARE_LOG_ERROR(system_logger)
                        << "pthread_join thread faild rt = " << rt << " thread name = " << m_name;
                throw std::logic_error("pthread_join thread error");
            }
            m_thread = 0;
        }
    }

    void* Thread::run(void* arg) {
        auto thread = static_cast<Thread*>(arg);
        t_thread = thread;
        thread->m_id = rare::GetThreadId();
        t_thread_name = thread->m_name;

        // 给线程设置一个名字 在GDB等工具查看多线程程序时容易判断每个线程负责什么工作 最多 16 个字符(包含一个'\0')。
        // 返回0设置成功，非0错误码
        pthread_setname_np(pthread_self(), t_thread_name.substr(0, 15).c_str());
        std::function<void()> cb;

        // swap 将 callback 回调拿出，线程的回调函数为空
        cb.swap(thread->m_cb);
        thread->m_semaphore.notify();
        if (cb) {
            cb();
        }
        t_thread = nullptr;
        return nullptr;
    }

}// namespace rare