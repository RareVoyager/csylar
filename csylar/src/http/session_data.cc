#include "http/session_data.h"

namespace rare {
    namespace http {
        SessionData::SessionData(bool auto_gen) : m_lastAccessTime(time(0)) {
            if (auto_gen) {
                std::stringstream ss;
                ss << rare::GetCurrentMS() << "|" << rand() << "|" << rand() << "|" << rand();
                // m_id = rare::md5(ss.str());
                m_id = ss.str();
            }
        }

        void SessionData::del(const std::string& key) {
            rare::RWMutex::WriteLock lock(&m_mutex);
            m_datas.erase(key);
        }
        bool SessionData::has(const std::string& key) {
            rare::RWMutex::ReadLock lock(&m_mutex);
            auto it = m_datas.find(key);
            return it != m_datas.end();
        }
        void SessionDataManager::add(SessionData::ptr info) {
            rare::RWMutex::WriteLock lock(&m_mutex);
            m_datas[info->getId()] = info;
        }
        void SessionDataManager::del(const std::string& id) {
            rare::RWMutex::WriteLock lock(&m_mutex);
            m_datas.erase(id);
        }
        SessionData::ptr SessionDataManager::get(const std::string& id) {
            rare::RWMutex::WriteLock lock(&m_mutex);
            auto it = m_datas.find(id);
            if (it != m_datas.end()) {
                it->second->setLastAccessTime(time(0));
                return it->second;
            }
            return nullptr;
        }
        void SessionDataManager::check(int64_t ts) {
            uint64_t now = time(0) - ts;
            std::vector<std::string> keys;
            rare::RWMutex::ReadLock lock(&m_mutex);
            for (auto& i: m_datas) {
                if (i.second->getLastAccessTime() < now) {
                    keys.push_back(i.first);
                }
            }
            lock.unlock();

            for (auto& i: keys) {
                del(i);
            }
        }
    }// namespace http
}// namespace rare