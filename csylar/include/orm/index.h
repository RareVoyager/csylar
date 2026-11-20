/*************************************************
 * 描述:
 *
 * File: index.h
 * Author: Rare
 * Date: 2026/11/19-14:17
 * Update:
 * ************************************************/
#ifndef __RARE_INDEX_H__
#define __RARE_INDEX_H__

#include <tinyxml2.h>

#include <memory>
#include <string>
#include <vector>

#include "logger.h"


namespace rare {
    namespace orm {
        class Index {
        public:
            enum Type {
                TYPE_NULL = 0,// 无效索引
                TYPE_PK,      // 主键索引
                TYPE_UNIQ,    // 唯一索引
                TYPE_INDEX    // 普通索引
            };
            typedef std::shared_ptr<Index> ptr;

            const std::string& getName() const {
                return m_name;
            }
            const std::string& getType() const {
                return m_type;
            }
            const std::string& getDesc() const {
                return m_desc;
            }
            const std::vector<std::string>& getCols() const {
                return m_cols;
            }
            Type getDType() const {
                return m_dtype;
            }

            bool init(const tinyxml2::XMLElement& node);
            bool isPK() const {
                return m_type == "pk";
            }

            static Type ParseType(const std::string& v);
            static std::string TypeToString(Type v);

        private:
            std::string m_name;
            std::string m_type;
            std::string m_desc;
            std::vector<std::string> m_cols;
            Type m_dtype;
        };
    }// namespace orm
}// namespace rare

#endif