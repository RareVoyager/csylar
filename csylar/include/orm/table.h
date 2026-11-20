/*************************************************
 * 描述: 表结构封装
 *
 * File: tabel.h
 * Author: Rare
 * Date: 2026/11/19-14:38
 * Update:
 * ************************************************/
#ifndef __RARE_TABEL_H__
#define __RARE_TABEL_H__

#include <fstream>

#include "logger.h"
#include "orm/column.h"
#include "orm/index.h"


namespace rare {
    namespace orm {
        class Table {
        public:
            typedef std::shared_ptr<Table> ptr;
            const std::string& getName() const {
                return m_name;
            }
            const std::string& getNamespace() const {
                return m_namespace;
            }
            const std::string& getDesc() const {
                return m_desc;
            }

            const std::vector<Column::ptr>& getCols() const {
                return m_cols;
            }
            const std::vector<Index::ptr>& getIdxs() const {
                return m_idxs;
            }
            bool init(const tinyxml2::XMLElement& node);

            void gen(const std::string& path);

            std::string getFilename() const;

        private:
            enum DBType { TYPE_SQLITE3 = 1, TYPE_MYSQL = 2 };

            /// @brief 生成头文件
            void gen_inc(const std::string& path);
            /// @brief 生成源文件
            void gen_src(const std::string& path);
            /// @brief 生成toString() 函数定义
            std::string genToStringInc();
            /// @brief 生成toString() 函数实现
            std::string genToStringSrc(const std::string& class_name);
            std::string genToInsertSQL(const std::string& class_name);
            std::string genToUpdateSQL(const std::string& class_name);
            std::string genToDeleteSQL(const std::string& class_name);
            std::vector<Column::ptr> getPKs() const;
            Column::ptr getCol(const std::string& name) const;

            std::string genWhere() const;

            void gen_dao_inc(std::ofstream& ofs);
            void gen_dao_src(std::ofstream& ofs);

        private:
            std::string m_name;
            std::string m_namespace;
            std::string m_desc;
            std::string m_subfix = "_info";
            DBType m_type = TYPE_SQLITE3;
            std::string m_dbclass = "rare::IDB";
            std::string m_queryclass = "rare::IDB";
            std::string m_updateclass = "rare::IDB";
            std::vector<Column::ptr> m_cols;
            std::vector<Index::ptr> m_idxs;
        };
    }// namespace orm
}// namespace rare

#endif