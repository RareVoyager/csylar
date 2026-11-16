#include "db/sqlite3.h"

namespace rare {
    static auto g_logger = RARE_LOG_NAME("system");

    static ConfigVar<std::map<std::string, std::map<std::string, std::string>>>::ptr g_sqlite3_dbs =
            rare::Config::Lookup("sqlite3.dbs", std::map<std::string, std::map<std::string, std::string>>(),
                                 "sqlite3 dbs");


    int SQLite3::close() {
        int rc = SQLITE_OK;
        if (m_db) {
            rc = sqlite3_close(m_db);
            if (rc == SQLITE_OK) {
                m_db = nullptr;
            }
        }
        return rc;
    }

    SQLite3::SQLite3(sqlite3* db) : m_db(db) {
    }
    SQLite3::~SQLite3() {
        close();
    }

    SQLite3::ptr SQLite3::Create(sqlite3* db) {
        SQLite3::ptr rt(new SQLite3(db));
        return rt;
    }
    SQLite3::ptr SQLite3::Create(const std::string& dbname, int flag) {
        sqlite3* db;
        if (sqlite3_open_v2(dbname.c_str(), &db, flag, nullptr) == SQLITE_OK) {
            return SQLite3::ptr(new SQLite3(db));
        }
        return nullptr;
    }

    int SQLite3::getErrno() {
        return sqlite3_errcode(m_db);
    }

    std::string SQLite3::getErrStr() {
        return sqlite3_errmsg(m_db);
    }

    IStmt::ptr SQLite3::prepare(const std::string& stmt) {
        return SQLite3Stmt::Create(shared_from_this(), stmt.c_str());
    }


    int SQLite3::execute(const char* format, ...) {
        va_list ap;
        va_start(ap, format);
        int rt = execute(format, ap);
        va_end(ap);
        return rt;
    }
    int SQLite3::execute(const char* format, va_list ap) {
        // sqlite3_vmprintf() 格式化字符串, 用来拼接查询语句。sqlite3_free 用来释放SQLite分配的内存
        std::shared_ptr<char> sql(sqlite3_vmprintf(format, ap), sqlite3_free);
        return sqlite3_exec(m_db, sql.get(), 0, 0, 0);
    }
    int SQLite3::execute(const std::string& sql) {
        return sqlite3_exec(m_db, sql.c_str(), 0, 0, 0);
    }

    int64_t SQLite3::getLastInsertId() {
        return sqlite3_last_insert_rowid(m_db);
    }

    ISQLData::ptr SQLite3::query(const char* format, ...) {
        va_list ap;
        va_start(ap, format);
        std::shared_ptr<char> sql(sqlite3_vmprintf(format, ap), sqlite3_free);
        va_end(ap);
        auto stmt = SQLite3Stmt::Create(shared_from_this(), sql.get());
        if (!stmt) {
            return nullptr;
        }
        return stmt->query();
    }

    ISQLData::ptr SQLite3::query(const std::string& sql) {
        auto stmt = SQLite3Stmt::Create(shared_from_this(), sql.c_str());
        if (!stmt) {
            return nullptr;
        }
        return stmt->query();
    }

    ITransaction::ptr SQLite3::openTransaction(bool auto_commit) {
        // ITransaction::ptr trans(new SQLite3Transaction(shared_from_this(), auto_commit));
        // if (trans->begin()) {
        //     return trans;
        // }
        // return nullptr;
    }

    SQLite3Stmt::SQLite3Stmt(SQLite3::ptr db) : m_db(db), m_stmt(nullptr) {
    }

    SQLite3Stmt::~SQLite3Stmt() {
        finish();
    }
    SQLite3Stmt::ptr SQLite3Stmt::Create(SQLite3::ptr db, const char* stmt) {
        SQLite3Stmt::ptr rt(new SQLite3Stmt(db));
        if (rt->prepare(stmt) != SQLITE_OK) {
            return nullptr;
        }
        return rt;
    }
    int SQLite3Stmt::prepare(const char* stmt) {
        auto rt = finish();
        if (rt != SQLITE_OK) {
            return rt;
        }
        return sqlite3_prepare_v2(m_db->getDB(), stmt, strlen(stmt), &m_stmt, nullptr);
    }

    int SQLite3Stmt::finish() {
        auto rc = SQLITE_OK;
        if (m_stmt) {
            rc = sqlite3_finalize(m_stmt);
            m_stmt = nullptr;
        }
        return rc;
    }

    int SQLite3Stmt::step() {
        return sqlite3_step(m_stmt);
    }

    int SQLite3Stmt::reset() {
        return sqlite3_reset(m_stmt);
    }

    ISQLData::ptr SQLite3Stmt::query() {
        // return SQLite3Data::ptr(new SQLite3Data(shared_from_this(), 0, ""));
        return nullptr;
    }

    int SQLite3Stmt::execute() {
        int rt = step();
        if (rt == SQLITE_DONE) {
            rt = SQLITE_OK;
        }
        return rt;
    }

    int64_t SQLite3Stmt::getLastInsertId() {
        return m_db->getLastInsertId();
    }

    int SQLite3Stmt::getErrno() {
        return m_db->getErrno();
    }

    std::string SQLite3Stmt::getErrStr() {
        return m_db->getErrStr();
    }


    int SQLite3Stmt::bindInt8(int idx, const int8_t& value) {
        return bind(idx, (int32_t)value);
    }

    int SQLite3Stmt::bindUint8(int idx, const uint8_t& value) {
        return bind(idx, (int32_t)value);
    }

    int SQLite3Stmt::bindInt16(int idx, const int16_t& value) {
        return bind(idx, (int32_t)value);
    }

    int SQLite3Stmt::bindUint16(int idx, const uint16_t& value) {
        return bind(idx, (int32_t)value);
    }

    int SQLite3Stmt::bindInt32(int idx, const int32_t& value) {
        return bind(idx, (int32_t)value);
    }

    int SQLite3Stmt::bindUint32(int idx, const uint32_t& value) {
        return bind(idx, (int32_t)value);
    }

    int SQLite3Stmt::bindInt64(int idx, const int64_t& value) {
        return bind(idx, (int64_t)value);
    }

    int SQLite3Stmt::bindUint64(int idx, const uint64_t& value) {
        return bind(idx, (int64_t)value);
    }

    int SQLite3Stmt::bindFloat(int idx, const float& value) {
        return bind(idx, (double)value);
    }

    int SQLite3Stmt::bindDouble(int idx, const double& value) {
        return bind(idx, (double)value);
    }

    int SQLite3Stmt::bindString(int idx, const char* value) {
        return bind(idx, value);
    }

    int SQLite3Stmt::bindString(int idx, const std::string& value) {
        return bind(idx, value);
    }

    int SQLite3Stmt::bindBlob(int idx, const void* value, int64_t size) {
        return bind(idx, value, size);
    }

    int SQLite3Stmt::bindBlob(int idx, const std::string& value) {
        return bind(idx, (void*)&value[0], value.size());
    }

    int SQLite3Stmt::bindTime(int idx, const time_t& value) {
        return bind(idx, rare::Time2Str(value));
    }

    int SQLite3Stmt::bindNull(int idx) {
        return bind(idx);
    }

    int SQLite3Stmt::bind(int idx, int32_t value) {
        return sqlite3_bind_int(m_stmt, idx, value);
    }

    int SQLite3Stmt::bind(int idx, uint32_t value) {
        return sqlite3_bind_int(m_stmt, idx, value);
    }

    int SQLite3Stmt::bind(int idx, double value) {
        return sqlite3_bind_double(m_stmt, idx, value);
    }

    int SQLite3Stmt::bind(int idx, int64_t value) {
        return sqlite3_bind_int64(m_stmt, idx, value);
    }

    int SQLite3Stmt::bind(int idx, uint64_t value) {
        return sqlite3_bind_int64(m_stmt, idx, value);
    }

    int SQLite3Stmt::bind(int idx, const char* value, Type type) {
        return sqlite3_bind_text(m_stmt, idx, value, strlen(value), type == COPY ? SQLITE_TRANSIENT : SQLITE_STATIC);
    }

    int SQLite3Stmt::bind(int idx, const void* value, int len, Type type) {
        return sqlite3_bind_blob(m_stmt, idx, value, len, type == COPY ? SQLITE_TRANSIENT : SQLITE_STATIC);
    }

    int SQLite3Stmt::bind(int idx, const std::string& value, Type type) {
        return sqlite3_bind_text(m_stmt, idx, value.c_str(), value.size(),
                                 type == COPY ? SQLITE_TRANSIENT : SQLITE_STATIC);
    }

    int SQLite3Stmt::bind(int idx) {
        return sqlite3_bind_null(m_stmt, idx);
    }

    int SQLite3Stmt::bind(const char* name, int32_t value) {
        auto idx = sqlite3_bind_parameter_index(m_stmt, name);
        return bind(idx, value);
    }

    int SQLite3Stmt::bind(const char* name, uint32_t value) {
        auto idx = sqlite3_bind_parameter_index(m_stmt, name);
        return bind(idx, value);
    }

    int SQLite3Stmt::bind(const char* name, double value) {
        auto idx = sqlite3_bind_parameter_index(m_stmt, name);
        return bind(idx, value);
    }

    int SQLite3Stmt::bind(const char* name, int64_t value) {
        auto idx = sqlite3_bind_parameter_index(m_stmt, name);
        return bind(idx, value);
    }

    int SQLite3Stmt::bind(const char* name, uint64_t value) {
        auto idx = sqlite3_bind_parameter_index(m_stmt, name);
        return bind(idx, value);
    }

    int SQLite3Stmt::bind(const char* name, const char* value, Type type) {
        auto idx = sqlite3_bind_parameter_index(m_stmt, name);
        return bind(idx, value, type);
    }

    int SQLite3Stmt::bind(const char* name, const void* value, int len, Type type) {
        auto idx = sqlite3_bind_parameter_index(m_stmt, name);
        return bind(idx, value, len, type);
    }

    int SQLite3Stmt::bind(const char* name, const std::string& value, Type type) {
        auto idx = sqlite3_bind_parameter_index(m_stmt, name);
        return bind(idx, value, type);
    }

    int SQLite3Stmt::bind(const char* name) {
        auto idx = sqlite3_bind_parameter_index(m_stmt, name);
        return bind(idx);
    }

    SQLite3Transaction::SQLite3Transaction(SQLite3::ptr db, bool auto_commit, Type type)
        : m_db(db),
          m_type(type),
          m_status(0),
          m_autoCommit(auto_commit) {
    }

    SQLite3Transaction::~SQLite3Transaction() {
        if (m_status == 1) {
            if (m_autoCommit) {
                commit();
            } else {
                rollback();
            }
            if (m_status == 1) {
                RARE_LOG_ERROR(g_logger) << m_db << "auto_commit" << m_autoCommit;
            }
        }
    }

    bool SQLite3Transaction::begin() {
        if (m_status == 0) {
            const char* sql = "BEGIN";
            if (m_type == IMMEDIATE) {
                sql = "BEGIN IMMEDIATE";
            } else if (m_type == EXCLUSIVE) {
                sql = "BEGIN EXCLUSIVE";
            }

            int rt = m_db->execute(sql);
            if (rt == SQLITE_OK) {
                m_status = 1;
            }
            return rt == SQLITE_OK;
        }
        return false;
    }

    bool SQLite3Transaction::commit() {
        if (m_status == 1) {
            int rt = m_db->execute("COMMIT");
            if (rt == SQLITE_OK) {
                m_status = 2;
            }
            return rt == SQLITE_OK;
        }
        return false;
    }

    bool SQLite3Transaction::rollback() {
        if (m_status == 1) {
            int rt = m_db->execute("ROLLBACK");
            if (rt == SQLITE_OK) {
                m_status = 3;
            }
            return rt == SQLITE_OK;
        }
        return false;
    }

    int SQLite3Transaction::execute(const char* format, ...) {
        va_list ap;
        va_start(ap, format);
        int rt = m_db->execute(format, ap);
        va_end(ap);
        return rt;
    }

    int SQLite3Transaction::execute(const std::string& sql) {
        return m_db->execute(sql);
    }

    int64_t SQLite3Transaction::getLastInsertId() {
        return m_db->getLastInsertId();
    }


}// namespace rare