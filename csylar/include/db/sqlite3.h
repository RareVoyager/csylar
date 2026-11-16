/*************************************************
 * 描述:
 *
 * File: sqlite3.h
 * Author: Rare
 * Date: 2026/11/04-02:31
 * Update:
 * ************************************************/
#ifndef __RARE_SQLITE3_H__
#define __RARE_SQLITE3_H__
#include <sqlite3.h>

#include <memory>

#include "config.h"
#include "db/db.h"
#include "env.h"
#include "logger.h"

namespace rare {
    class SQLite3 : public IDB, public std::enable_shared_from_this<SQLite3> {
    public:
        enum Flags {
            READONLY = SQLITE_OPEN_READONLY,  /// 只读状态
            READWRITE = SQLITE_OPEN_READWRITE,/// 读写状态
            CREATE = SQLITE_OPEN_CREATE       /// 创建
        };

        typedef std::shared_ptr<SQLite3> ptr;
        static SQLite3::ptr Create(sqlite3* db);
        static SQLite3::ptr Create(const std::string& dbname, int flag = READWRITE | CREATE);
        ~SQLite3();

        IStmt::ptr prepare(const std::string& stmt) override;

        int getErrno() override;
        std::string getErrStr() override;

        int execute(const char* format, ...) override;
        int execute(const char* format, va_list ap);
        int execute(const std::string& sql) override;

        int64_t getLastInsertId() override;
        ISQLData::ptr query(const char* format, ...) override;
        ISQLData::ptr query(const std::string& sql) override;

        /**
         * @brief 开启事务
         */
        ITransaction::ptr openTransaction(bool auto_commit = false) override;

        template<typename... Args>
        int execStmt(const char* stmt, Args&&... args);

        template<class... Args>
        ISQLData::ptr queryStmt(const char* stmt, const Args&... args);
        int close();
        sqlite3* getDB() const {
            return m_db;
        }

    private:
        SQLite3(sqlite3* db);

    private:
        sqlite3* m_db;
        uint64_t m_lastUsedTime = 0;
    };

    class SQLite3Stmt;

    class SQLite3Data : public ISQLData {
    public:
        typedef std::shared_ptr<SQLite3Data> ptr;
        SQLite3Data(std::shared_ptr<SQLite3Stmt> stmt, int err, const char* errstr);
        int getErrno() const override {
            return m_errno;
        }
        const std::string& getErrStr() const override {
            return m_errstr;
        }

        int getDataCount() override;
        int getColumnCount() override;
        int getColumnBytes(int idx);
        int getColumnType(int idx);

        std::string getColumnName(int idx);

        bool isNull(int idx) override;
        int8_t getInt8(int idx) override;
        uint8_t getUint8(int idx) override;
        int16_t getInt16(int idx) override;
        uint16_t getUint16(int idx) override;
        int32_t getInt32(int idx) override;
        uint32_t getUint32(int idx) override;
        int64_t getInt64(int idx) override;
        uint64_t getUint64(int idx) override;
        float getFloat(int idx) override;
        double getDouble(int idx) override;
        std::string getString(int idx) override;
        std::string getBlob(int idx) override;
        time_t getTime(int idx) override;

        bool next() override;

    private:
        int m_errno;
        bool m_first;
        std::string m_errstr;
        std::shared_ptr<SQLite3Stmt> m_stmt;
    };

    class SQLite3Stmt : public IStmt, public std::enable_shared_from_this<SQLite3Stmt> {
        friend class SQLite3Data;

    public:
        typedef std::shared_ptr<SQLite3Stmt> ptr;
        enum Type { COPY = 1, REF = 2 };

        static SQLite3Stmt::ptr Create(SQLite3::ptr db, const char* stmt);

        int prepare(const char* stmt);
        ~SQLite3Stmt();
        int finish();

        int bind(int idx, int32_t value);
        int bind(int idx, uint32_t value);
        int bind(int idx, double value);
        int bind(int idx, int64_t value);
        int bind(int idx, uint64_t value);
        int bind(int idx, const char* value, Type type = COPY);
        int bind(int idx, const void* value, int len, Type type = COPY);
        int bind(int idx, const std::string& value, Type type = COPY);

        // for null type
        int bind(int idx);

        int bindInt8(int idx, const int8_t& value) override;
        int bindUint8(int idx, const uint8_t& value) override;
        int bindInt16(int idx, const int16_t& value) override;
        int bindUint16(int idx, const uint16_t& value) override;
        int bindInt32(int idx, const int32_t& value) override;
        int bindUint32(int idx, const uint32_t& value) override;
        int bindInt64(int idx, const int64_t& value) override;
        int bindUint64(int idx, const uint64_t& value) override;
        int bindFloat(int idx, const float& value) override;
        int bindDouble(int idx, const double& value) override;
        int bindString(int idx, const char* value) override;
        int bindString(int idx, const std::string& value) override;
        int bindBlob(int idx, const void* value, int64_t size) override;
        int bindBlob(int idx, const std::string& value) override;
        int bindTime(int idx, const time_t& value) override;
        int bindNull(int idx) override;

        int bind(const char* name, int32_t value);
        int bind(const char* name, uint32_t value);
        int bind(const char* name, double value);
        int bind(const char* name, int64_t value);
        int bind(const char* name, uint64_t value);
        int bind(const char* name, const char* value, Type type = COPY);
        int bind(const char* name, const void* value, int len, Type type = COPY);
        int bind(const char* name, const std::string& value, Type type = COPY);

        // for null type
        int bind(const char* name);

        int step();
        int reset();

        ISQLData::ptr query() override;
        int execute() override;
        int64_t getLastInsertId() override;

        int getErrno() override;
        std::string getErrStr() override;

    protected:
        SQLite3Stmt(SQLite3::ptr db);

    protected:
        SQLite3::ptr m_db;
        sqlite3_stmt* m_stmt;
    };

    class SQLite3Transaction : public ITransaction {
    public:
        enum Type { DEFERRED = 0, IMMEDIATE = 1, EXCLUSIVE = 2 };
        SQLite3Transaction(SQLite3::ptr db, bool auto_commit = false, Type type = DEFERRED);

        ~SQLite3Transaction();
        bool begin();
        bool commit();
        bool rollback();
        int execute(const char* format, ...) override;
        int execute(const std::string& sql) override;
        int64_t getLastInsertId() override;

    private:
        SQLite3::ptr m_db;
        Type m_type;
        int8_t m_status;
        bool m_autoCommit;
    };

    class SQLite3Manager {
    public:
        typedef rare::Mutex MutexType;
        SQLite3Manager();
        ~SQLite3Manager();

        SQLite3::ptr get(const std::string& name);
        void registerSQLite3(const std::string& name, const std::map<std::string, std::string>& params);

        void checkConnection(int sec = 30);

        uint32_t getMaxConn() const {
            return m_maxConn;
        }
        void setMaxConn(uint32_t v) {
            m_maxConn = v;
        }

        int execute(const std::string& name, const char* format, ...);
        int execute(const std::string& name, const char* format, va_list ap);
        int execute(const std::string& name, const std::string& sql);

        ISQLData::ptr query(const std::string& name, const char* format, ...);
        ISQLData::ptr query(const std::string& name, const char* format, va_list ap);
        ISQLData::ptr query(const std::string& name, const std::string& sql);

        SQLite3Transaction::ptr openTransaction(const std::string& name, bool auto_commit);

    private:
        void freeSQLite3(const std::string& name, SQLite3* m);

    private:
        uint32_t m_maxConn;
        MutexType m_mutex;
        std::map<std::string, std::list<SQLite3*>> m_conns;
        std::map<std::string, std::map<std::string, std::string>> m_dbDefines;
    };

}// namespace rare

#endif