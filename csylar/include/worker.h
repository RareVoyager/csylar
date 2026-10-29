#ifndef __RARE_WORKER_H
#define __RARE_WORKER_H

#include "config.h"
#include "iomanager.h"
#include "logger.h"
#include "mutex.h"
#include "singleton.h"
#include "util.h"

namespace rare {
    class WorkerGroup : Noncopyable, public std::enable_shared_from_this<WorkerGroup> {
    public:
        typedef std::shared_ptr<WorkerGroup> ptr;
        static WorkerGroup::ptr Create(uint32_t batch_size, rare::Scheduler* s = rare::Scheduler::GetThis()) {
            return std::make_shared<WorkerGroup>(batch_size, s);
        }
        WorkerGroup(uint32_t batch_size, rare::Scheduler* s = rare::Scheduler::GetThis());

        ~WorkerGroup();

        void schedule(std::function<void()> cb, int thread = -1);
        void waitAll();

    private:
        void doWork(std::function<void()> cb);

    private:
        uint32_t m_batchSize;
        bool m_finish;
        Scheduler* m_scheduler;
        FiberSemaphore m_sem;
    };

    /// @brief 协程调度器管理器
    class WorkerManager {
    public:
        WorkerManager();
        void add(Scheduler::ptr s);
        Scheduler::ptr get(const std::string& name);
        IOManager::ptr getAsIOManager(const std::string& name);

        template<class FiberOrCb>
        void schedule(const std::string& name, FiberOrCb fc, int thread = -1) {
            auto s = get(name);
            if (s) {
                s->schedule(fc, thread);
            } else {
                static rare::Logger::ptr s_logger = RARE_LOG_NAME("system");
                RARE_LOG_ERROR(s_logger) << "schedule name=" << name << " not exist";
            }
        }

        template<class Iter>
        void schedule(const std::string& name, Iter begin, Iter end) {
            auto s = get(name);
            if (s) {
                s->schedule(begin, end);
            } else {
                static rare::Logger::ptr s_logger = RARE_LOG_NAME("system");
                RARE_LOG_ERROR(s_logger) << "schedule name=" << name << " not exist";
            }
        }
        bool init();
        bool init(const std::map<std::string, std::map<std::string, std::string>>& v);
        void stop();
        bool isStopped() const {
            return m_stop;
        }
        std::ostream& dump(std::ostream& os);
        uint32_t getCount();

    private:
        std::map<std::string, std::vector<Scheduler::ptr>> m_datas;
        bool m_stop;
    };

    typedef rare::Singleton<WorkerManager> WorkerMgr;
}// namespace rare

#endif