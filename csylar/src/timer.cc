#include "timer.h"


namespace rare {
    bool Timer::Comparator::operator()(const Timer::ptr& lhs, const Timer::ptr& rhs) const {
        if (!lhs && !rhs) {
            return false;
        }
        if (!lhs) {
            return true;
        }
        if (!rhs) {
            return false;
        }
        if (lhs->m_next < rhs->m_next) {
            return true;
        }

        if (lhs->m_next > rhs->m_next) {
            return false;
        }
        return lhs.get() < rhs.get();
    }
    Timer::Timer(uint64_t ms, std::function<void()> cb, bool recurring, TimerManager* manager)
        : m_recurring(recurring),
          m_ms(ms),
          m_cb(std::move(cb)),
          m_manager(manager) {
        m_next = rare::GetCurrentMS() + m_ms;
    }

    Timer::Timer(uint64_t next) {
        m_next = next;
    }
    bool Timer::cancel() {
        TimerManager::RWMutexType::WriteLock lock(&m_manager->m_mutex);
        if (m_cb) {
            m_cb = nullptr;
            auto it = m_manager->m_timers.find(shared_from_this());
            m_manager->m_timers.erase(it);
            return true;
        }
        return false;
    }
    bool Timer::refresh() {
        TimerManager::RWMutexType::WriteLock lock(&m_manager->m_mutex);
        if (!m_cb) {
            return false;
        }

        auto it = m_manager->m_timers.find(shared_from_this());
        if (it == m_manager->m_timers.end()) {
            return false;
        }
        m_manager->m_timers.erase(it);
        m_next = rare::GetCurrentMS() + m_ms;
        m_manager->m_timers.insert(shared_from_this());
        return true;
    }
    bool Timer::reset(uint64_t ms, bool from_now) {
        if (m_ms == ms && !from_now) {
            return true;
        }

        TimerManager::RWMutexType::WriteLock lock(&m_manager->m_mutex);
        if (!m_cb) {
            return false;
        }

        auto it = m_manager->m_timers.find(shared_from_this());
        if (it == m_manager->m_timers.end()) {
            return false;
        }
        m_manager->m_timers.erase(it);

        uint64_t start = 0;
        if (from_now) {
            start = rare::GetCurrentMS();
        } else {
            start = m_next - m_ms;
        }
        m_ms = ms;
        m_next = m_ms + start;
        // 重新添加到集合中
        m_manager->addTimer(shared_from_this(), lock);
        return true;
    }
    TimerManager::TimerManager() {
        m_previouseTime = rare::GetCurrentMS();
    }
    Timer::ptr TimerManager::addTimer(uint64_t ms, std::function<void()> cb, bool recurring) {
        Timer::ptr timer(new Timer(ms, cb, recurring, this));
        RWMutexType::WriteLock lock(&m_mutex);
        addTimer(timer, lock);
        return timer;
    }

    void TimerManager::addTimer(Timer::ptr val, RWMutexType::WriteLock& lock) {
        // insert() 返回值是一个std::pair<>
        // first: 对应元素的迭代器
        // second: 是否成功
        auto it = m_timers.insert(val).first;
        // 当前这个Timer按照时间排序是最早的Timer，并且没有重复唤醒
        bool at_front = (it == m_timers.begin() && !m_tickled);
        if (at_front) {
            m_tickled = true;
        }
        lock.unlock();
        // onTimerInsertedAtFront() 在IOManager中就是做了一次 tickle() 的操作
        if (at_front) {
            onTimerInsertedAtFront();
        }
    }

    bool TimerManager::detectClockRollover(uint64_t now_ms) {
        bool rollover = false;

        if (now_ms < m_previouseTime && now_ms < (m_previouseTime - 60 * 60 * 1000)) {
            rollover = true;
        }
        m_previouseTime = now_ms;
        return rollover;
    }

    static void OnTimer(std::weak_ptr<void> weak_cond, std::function<void()> cb) {
        // 它首先使用weak_cond的lock函数获取一个shared_ptr指针tmp
        std::shared_ptr<void> tmp = weak_cond.lock();
        // 如果tmp不为空，则调用回调函数cb。
        if (tmp) {
            cb();
        }
    }

    Timer::ptr TimerManager::addConditionTimer(uint64_t ms, std::function<void()> cb, std::weak_ptr<void> weak_cond,
                                               bool recurring) {
        return this->addTimer(ms, std::bind(&OnTimer, weak_cond, cb), recurring);
    }


    uint64_t TimerManager::getNextTimer() {
        RWMutexType::ReadLock lock(&m_mutex);
        m_tickled = false;
        if (m_timers.empty()) {
            return ~0ull;
        }

        // 定时器本身就是按照时间顺序排序
        const Timer::ptr& next = *m_timers.begin();
        uint64_t now_ms = rare::GetCurrentMS();

        // 已经可以执行了
        if (now_ms >= next->m_next) {
            return 0;
        } else {
            // 剩余多久可以开始执行
            return next->m_next - now_ms;
        }
        return 0;
    }
    void TimerManager::listExpiredCb(std::vector<std::function<void()>>& cbs) {
        uint64_t now_ms = rare::GetCurrentMS();
        std::vector<Timer::ptr> expired;
        {
            RWMutexType::ReadLock lock(&m_mutex);
            if (m_timers.empty()) {
                return;
            }
        }

        RWMutexType::WriteLock lock(&m_mutex);
        if (m_timers.empty()) {
            return;
        }

        // 判断服务器时间是否调后了
        bool rollover = detectClockRollover(now_ms);
        // 服务器时间没有调后但是最早的一个定时器执行时间比现在晚
        if (!rollover && (*m_timers.begin())->m_next > now_ms) {
            return;
        }

        // 定义一个当前时间的定时器
        Timer::ptr now_timer(new Timer(now_ms));
        /**
         * 若系统时间改动则将m_timers的所有Timer视为过期的
         * 否则返回第一个 >= now_ms的迭代器，在此迭代器之前的定时器全都已经超时
         */
        auto it = rollover ? m_timers.end() : m_timers.lower_bound(now_timer);
        // 筛选出当前时间等于next时间执行的Timer
        while (it != m_timers.end() && (*it)->m_next == now_ms) {
            ++it;
        }

        // 小于当前时间的Timer都是已经过了时间的Timer，it是当前时间要执行的Timer
        // 将这些Timer都加入到expired中
        // insert(插入位置, 要插入数据的起始迭代器, 要插入数据的结束迭代器)
        expired.insert(expired.begin(), m_timers.begin(), it);
        // 将已经放入expired的定时器删掉
        m_timers.erase(m_timers.begin(), it);
        cbs.reserve(expired.size());

        // 将expired的timer放入到cbs中
        for (auto& timer: expired) {
            cbs.push_back(timer->m_cb);
            // 如果是循环定时器，则再次放入定时器集合中
            if (timer->m_recurring) {
                timer->m_next = now_ms + timer->m_ms;
                m_timers.insert(timer);
            } else {
                timer->m_cb = nullptr;
            }
        }
    }
    bool TimerManager::hasTimer() {
        RWMutexType::ReadLock lock(&m_mutex);
        return !m_timers.empty();
    }
}// namespace rare