#include "thread.h"

#include <pthread.h>

#include <system_error>
#include <utility>

#include "logger.h"
#include "util.h"


namespace rare {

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
        try {
            m_thread = std::thread(&Thread::run, this);
        } catch (const std::system_error& e) {
            RARE_LOG_ERROR(system_logger) << "std::thread create failed: " << e.what() << " name=" << m_name;
            throw;
        }
        m_ready.wait();
    }

    Thread::~Thread() {
        rare::Mutex::Lock lock(&m_mutex);
        if (m_thread.joinable()) {
            m_thread.detach();
        }
    }

    void Thread::join() {
        if (this == t_thread) {
            RARE_LOG_WARN(system_logger) << "thread cannot join itself, name=" << m_name;
            return;
        }

        rare::Mutex::Lock lock(&m_mutex);
        if (m_thread.joinable()) {
            m_thread.join();
        }
    }

    void Thread::run() {
        t_thread = this;
        t_thread_name = m_name;
        m_id = rare::GetThreadId();

        // 给线程设置一个名字 在GDB等工具查看多线程程序时容易判断每个线程负责什么工作 最多 16 个字符(包含一个'\0')。
        // 返回0设置成功，非0错误码
        pthread_setname_np(pthread_self(), t_thread_name.substr(0, 15).c_str());
        std::function<void()> cb;

        // swap 将 callback 回调拿出，线程的回调函数为空
        cb.swap(m_cb);
        // 在此之后不再访问this的成员变量，防止外部立刻detach()
        m_ready.count_down();
        if (cb) {
            cb();
        }
        t_thread = nullptr;
    }

}// namespace rare