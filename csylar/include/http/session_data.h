#ifndef __RARE_SESSION_DATA_H
#define __RARE_SESSION_DATA_H


#include <memory>

#include "boost/any.hpp"
#include "mutex.h"
#include "singleton.h"
#include "util.h"

namespace rare {
    namespace http {
        /// @brief 存储单个会话数据
        class SessionData {
        public:
            typedef std::shared_ptr<SessionData> ptr;
            SessionData(bool auto_gen = false);

            template<class T>
            void setData(const std::string& key, const T& v) {
                rare::RWMutex::WriteLock lock(&m_mutex);
                m_datas[key] = v;
            }

            template<class T>
            T getData(const std::string& key, const T& def) {
                rare::RWMutex::ReadLock lock(&m_mutex);
                auto it = m_datas.find(key);
                if (it == m_datas.end()) {
                    return def;
                }
                boost::any v = it->second;
                lock.unlock();
                try {
                    return boost::any_cast<T>(v);
                } catch (...) {
                }
                return def;
            }

            void del(const std::string& key);
            bool has(const std::string& key);

            uint64_t getLastAccessTime() const {
                return m_lastAccessTime;
            }
            void setLastAccessTime(uint64_t v) {
                m_lastAccessTime = v;
            }

            const std::string& getId() const {
                return m_id;
            }

            void setId(const std::string& id) {
                m_id = id;
            }

        private:
            rare::RWMutex m_mutex;
            /// @todo 用C++17 std::any 来替代boost::any
            std::unordered_map<std::string, boost::any> m_datas;
            uint64_t m_lastAccessTime;
            std::string m_id;
        };

        /// @brief 存储一组会话数据
        class SessionDataManager {
        public:
            void add(SessionData::ptr info);
            void del(const std::string& id);
            SessionData::ptr get(const std::string& id);
            /// @brief 超时删除对应的session
            /// @param ts 超时时间，单位秒
            void check(int64_t ts = 3600);

        private:
            rare::RWMutex m_mutex;
            std::unordered_map<std::string, SessionData::ptr> m_datas;
        };

        typedef rare::Singleton<SessionDataManager> SessionDatMgr;
    }// namespace http
}// namespace rare
#endif