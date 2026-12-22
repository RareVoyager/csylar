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

#include <sys/types.h>

#include <functional>
#include <latch>
#include <memory>
#include <string>
#include <thread>

#include "mutex.h"


namespace rare {


    /**
     * @brief: std::thread封装
     */
    class Thread {
    public:
        using ptr = std::shared_ptr<Thread>;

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

        static Thread* GetThis();

        static const std::string& GetName();

        static void SetName(const std::string& name);

    private:
        // 删除移动构造，拷贝构造等
        Thread(const Thread&) = delete;
        Thread& operator=(const Thread&) = delete;
        Thread(Thread&&) = delete;
        Thread& operator=(Thread&&) = delete;

        void run();

    private:
        /// 操作系统内核线程 ID (Linux LWP TID，由 GetThreadId() 获取)
        pid_t m_id = -1;
        /// 线程执行的回调函数（启动后会被 swap 到线程栈局部变量中执行）
        std::function<void()> m_cb;
        /// 线程名称（同时用于日志输出与 Linux 内核线程名）
        std::string m_name;
        /// 保护 m_thread 的 join()/detach() 状态，避免多线程并发 join 竞态
        rare::Mutex m_mutex;
        /// 启动就绪门闩：确保子线程完成 m_id 与 thread_local 初始化后，构造函数再返回
        std::latch m_ready{1};
        /// 底层标准库线程对象（置于成员末尾，保证依赖成员先构造、后析构）
        std::thread m_thread;
    };
}// namespace rare


#endif// RARE_THREAD_H