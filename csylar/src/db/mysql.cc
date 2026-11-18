#include "db/mysql.h"

namespace rare {
    static rare::Logger::ptr g_logger = RARE_LOG_NAME("system");
    static rare::ConfigVar<std::map<std::string, std::map<std::string, std::string> > >::ptr g_mysql_dbs =
            rare::Config::Lookup("mysql.dbs", std::map<std::string, std::map<std::string, std::string> >(),
                                 "mysql dbs");


    bool mysql_time_to_time_t(const MYSQL_TIME& mt, time_t& ts) {
        struct tm tm;
        ts = 0;
        localtime_r(&ts, &tm);
        tm.tm_year = mt.year - 1900;
        tm.tm_mon = mt.month - 1;
        tm.tm_mday = mt.day;
        tm.tm_hour = mt.hour;
        tm.tm_min = mt.minute;
        tm.tm_sec = mt.second;
        ts = mktime(&tm);
        if (ts < 0) {
            ts = 0;
        }
        return true;
    }

    bool time_t_to_mysql_time(const time_t& ts, MYSQL_TIME& mt) {
        struct tm tm;
        localtime_r(&ts, &tm);
        mt.year = tm.tm_year + 1900;
        mt.month = tm.tm_mon + 1;
        mt.day = tm.tm_mday;
        mt.hour = tm.tm_hour;
        mt.minute = tm.tm_min;
        mt.second = tm.tm_sec;
        return true;
    }

    namespace {
        struct MySQLThreadIniter {
            MySQLThreadIniter() {
                mysql_thread_init();
            }
            ~MySQLThreadIniter() {
                mysql_thread_end();
            }
        };

    }// namespace

    static MYSQL* mysql_init(std::map<std::string, std::string>& params, const int& timeout) {
        static thread_local MySQLThreadIniter s_thread_initer;
        MYSQL* mysql = ::mysql_init(nullptr);
        if (mysql == nullptr) {
            RARE_LOG_ERROR(g_logger) << "mysql_init error";
            return nullptr;
        }
        if (timeout > 0) {
            mysql_options(mysql, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);
        }

        bool close = false;
        mysql_options(mysql, MYSQL_OPT_RECONNECT, &close);
        mysql_options(mysql, MYSQL_SET_CHARSET_NAME, "utf8mb4");

        int port = rare::GetParamValue(params, "port", 0);
        std::string host = rare::GetParamValue<std::string>(params, "host");
        std::string user = rare::GetParamValue<std::string>(params, "user");
        std::string passwd = rare::GetParamValue<std::string>(params, "passwd");
        std::string dbname = rare::GetParamValue<std::string>(params, "dbname");

        if (mysql_real_connect(mysql, host.c_str(), user.c_str(), passwd.c_str(), dbname.c_str(), port, NULL, 0) ==
            nullptr) {
            RARE_LOG_ERROR(g_logger) << "mysql_real_connect(" << host << ", " << port << ", " << dbname
                                     << ") error: " << mysql_error(mysql);
            mysql_close(mysql);
            return nullptr;
        }
        return mysql;
    }
    MySQLRes::MySQLRes(MYSQL_RES* res, int eno, const char* estr)
        : m_errno(eno),
          m_errstr(estr),
          m_cur(nullptr),
          m_curLength(nullptr) {
        if (res) {
            m_data.reset(res, mysql_free_result);
        }
    }
    bool MySQLRes::foreach(data_cb cb) {
        // MYSQL_ROW 代表查询结果的一条数据
        MYSQL_ROW row;
        uint64_t fields = getColumnCount();
        int i = 0;
        // mysql_fetch_row() 用于从结果集中获取一条数据
        while (row = mysql_fetch_row(m_data.get())) {
            if (!cb(row, fields, i++)) {
                break;
            }
        }
        return true;
    }
    int MySQLRes::getDataCount() {
        return mysql_num_rows(m_data.get());
    }
    int MySQLRes::getColumnCount() {
        return mysql_num_fields(m_data.get());
    }
    int MySQLRes::getColumnBytes(int idx) {
        return m_curLength[idx];
    }
    int MySQLRes::getColumnType(int idx) {
        return 0;
    }
    std::string MySQLRes::getColumnName(int idx) {
        return std::string();
    }
    bool MySQLRes::isNull(int idx) {
        if (m_cur[idx] == nullptr) {
            return true;
        }
        return false;
    }
    int8_t MySQLRes::getInt8(int idx) {
        return getInt64(idx);
    }
    uint8_t MySQLRes::getUint8(int idx) {
        return getInt64(idx);
    }

    int16_t MySQLRes::getInt16(int idx) {
        return getInt64(idx);
    }
    uint16_t MySQLRes::getUint16(int idx) {
        return getInt64(idx);
    }

    int32_t MySQLRes::getInt32(int idx) {
        return getInt64(idx);
    }
    uint32_t MySQLRes::getUint32(int idx) {
        return getInt64(idx);
    }

    int64_t MySQLRes::getInt64(int idx) {
        return rare::TypeUtil::Atoi(m_cur[idx]);
    }

    uint64_t MySQLRes::getUint64(int idx) {
        return getInt64(idx);
    }

    float MySQLRes::getFloat(int idx) {
        return getDouble(idx);
    }

    double MySQLRes::getDouble(int idx) {
        return rare::TypeUtil::Atof(m_cur[idx]);
    }

    std::string MySQLRes::getString(int idx) {
        return std::string(m_cur[idx], m_curLength[idx]);
    }

    std::string MySQLRes::getBlob(int idx) {
        return std::string(m_cur[idx], m_curLength[idx]);
    }

    time_t MySQLRes::getTime(int idx) {
        if (!m_cur[idx]) {
            return 0;
        }
        return rare::Str2Time(m_cur[idx]);
    }
    bool MySQLRes::next() {
        m_cur = mysql_fetch_row(m_data.get());
        m_curLength = mysql_fetch_lengths(m_data.get());
        return m_cur;
    }

    MySQLStmtRes::ptr MySQLStmtRes::Create(std::shared_ptr<MySQLStmt> stmt) {
        int eno = mysql_stmt_errno(stmt->getRaw());
        const char* errstr = mysql_stmt_error(stmt->getRaw());
        MySQLStmtRes::ptr rt(new MySQLStmtRes(stmt, eno, errstr));
        if (eno) {
            return rt;
        }
        MYSQL_RES* res = mysql_stmt_result_metadata(stmt->getRaw());
        if (!res) {
            return MySQLStmtRes::ptr(new MySQLStmtRes(stmt, eno, errstr));
        }
        int num = mysql_num_fields(res);
        MYSQL_FIELD* fields = mysql_fetch_fields(res);
        rt->m_binds.resize(num);
        memset(&rt->m_binds[0], 0, sizeof(rt->m_binds[0]) * num);
        rt->m_datas.resize(num);

        for (int i = 0; i < num; i++) {
            rt->m_datas[i].type = fields[i].type;
            switch (fields[i].type) {
#define XX(m, t)                         \
    case m:                              \
        rt->m_datas[i].alloc(sizeof(t)); \
        break;
                XX(MYSQL_TYPE_TINY, int8_t);
                XX(MYSQL_TYPE_SHORT, int16_t);
                XX(MYSQL_TYPE_LONG, int32_t);
                XX(MYSQL_TYPE_LONGLONG, int64_t);
                XX(MYSQL_TYPE_FLOAT, float);
                XX(MYSQL_TYPE_DOUBLE, double);
                XX(MYSQL_TYPE_TIMESTAMP, MYSQL_TIME);
                XX(MYSQL_TYPE_DATETIME, MYSQL_TIME);
                XX(MYSQL_TYPE_DATE, MYSQL_TIME);
                XX(MYSQL_TYPE_TIME, MYSQL_TIME);
#undef XX
            default:
                rt->m_datas[i].alloc(fields[i].length);
                break;
            }

            rt->m_binds[i].buffer_type = rt->m_datas[i].type;
            rt->m_binds[i].buffer = rt->m_datas[i].data;
            rt->m_binds[i].buffer_length = rt->m_datas[i].data_length;
            rt->m_binds[i].length = &rt->m_datas[i].length;
            rt->m_binds[i].is_null = &rt->m_datas[i].is_null;
            rt->m_binds[i].error = &rt->m_datas[i].error;
        }

        if (mysql_stmt_bind_result(stmt->getRaw(), &rt->m_binds[0])) {
            return MySQLStmtRes::ptr(new MySQLStmtRes(stmt, stmt->getErrno(), stmt->getErrStr()));
        }

        stmt->execute();
        if (mysql_stmt_store_result(stmt->getRaw())) {
            return MySQLStmtRes::ptr(new MySQLStmtRes(stmt, stmt->getErrno(), stmt->getErrStr()));
        }
        return rt;
    }
    MySQLStmtRes::MySQLStmtRes(std::shared_ptr<MySQLStmt> stmt, int eno, const std::string& estr)
        : m_errno(eno),
          m_errstr(estr),
          m_stmt(stmt) {
    }

    MySQLStmtRes::~MySQLStmtRes() {
        if (!m_errno) {
            mysql_stmt_free_result(m_stmt->getRaw());
        }
    }

    int MySQLStmtRes::getDataCount() {
        return mysql_stmt_num_rows(m_stmt->getRaw());
    }
    int MySQLStmtRes::getColumnCount() {
        return mysql_stmt_field_count(m_stmt->getRaw());
    }
    int MySQLStmtRes::getColumnBytes(int idx) {
        return m_datas[idx].length;
    }
    int MySQLStmtRes::getColumnType(int idx) {
        return m_datas[idx].type;
    }
    std::string MySQLStmtRes::getColumnName(int idx) {
        return "";
    }


    bool MySQLStmtRes::isNull(int idx) {
        return m_datas[idx].is_null;
    }
    int8_t MySQLStmtRes::getInt8(int idx) {
        return *(int8_t*)m_datas[idx].data;
    }
    uint8_t MySQLStmtRes::getUint8(int idx) {
        return *(uint8_t*)m_datas[idx].data;
    }
    int16_t MySQLStmtRes::getInt16(int idx) {
        return *(int16_t*)m_datas[idx].data;
    }
    uint16_t MySQLStmtRes::getUint16(int idx) {
        return *(uint16_t*)m_datas[idx].data;
    }
    int32_t MySQLStmtRes::getInt32(int idx) {
        return *(int32_t*)m_datas[idx].data;
    }
    uint32_t MySQLStmtRes::getUint32(int idx) {
        return *(uint32_t*)m_datas[idx].data;
    }
    int64_t MySQLStmtRes::getInt64(int idx) {
        return *(int64_t*)m_datas[idx].data;
    }
    uint64_t MySQLStmtRes::getUint64(int idx) {
        return *(uint64_t*)m_datas[idx].data;
    }
    float MySQLStmtRes::getFloat(int idx) {
        return *(float*)m_datas[idx].data;
    }
    double MySQLStmtRes::getDouble(int idx) {
        return *(double*)m_datas[idx].data;
    }
    std::string MySQLStmtRes::getString(int idx) {
        return std::string(m_datas[idx].data, m_datas[idx].length);
    }
    std::string MySQLStmtRes::getBlob(int idx) {
        return std::string(m_datas[idx].data, m_datas[idx].length);
    }
    time_t MySQLStmtRes::getTime(int idx) {
        MYSQL_TIME* v = (MYSQL_TIME*)m_datas[idx].data;
        time_t ts = 0;
        mysql_time_to_time_t(*v, ts);
        return ts;
    }
    bool MySQLStmtRes::next() {
        return !mysql_stmt_fetch(m_stmt->getRaw());
    }

}// namespace rare
