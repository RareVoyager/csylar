/*************************************************
 * 描述: csylar 完整实战 HTTP 集成测试服务 — MiniShop 轻量级在线商城与订单系统
 *
 * 覆盖 csylar 核心模块:
 *   - IOManager 多线程协程调度 + Hook 异步网络 I/O + Timer 周期定时任务
 *   - HttpServer (Keep-Alive 长连接) + ServletDispatch (精确路由 / Glob 通配路由 / 自定义 404 / 内置 ConfigServlet)
 *   - HttpRequest / HttpResponse (GET/POST/PUT/DELETE/OPTIONS, Query, Form, JSON, Header, Cookie, 302 Redirect, CORS)
 *   - SessionData & SessionDataManager (Cookie + Bearer Token 双认证)
 *   - SQLite3 + SQLite3Stmt (预编译防注入) + SQLite3Transaction (ACID 事务提交/回滚) + SQLite3Mgr (连接池)
 *   - Config (YAML 配置加载) + JsonUtil + HashUtil (HMAC-SHA256 / SHA1 / random_string) + RWMutex / Mutex + Logger
 *
 * File: test_minishop_server.cc
 ************************************************/

#include <limits.h>
#include <signal.h>
#include <sqlite3.h>
#include <unistd.h>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "address.h"
#include "config.h"
#include "db/sqlite3.h"
#include "fiber.h"
#include "http/http.h"
#include "http/http_server.h"
#include "http/servlet.h"
#include "http/servlet/config_servlet.h"
#include "http/session_data.h"
#include "iomanager.h"
#include "logger.h"
#include "mutex.h"
#include "util.h"
#include "util/hash_util.h"
#include "util/json_util.h"

namespace minishop {

    static rare::Logger::ptr g_logger = RARE_LOG_NAME("minishop");
    static std::atomic<bool> g_should_stop{false};
    static constexpr const char* kDbName = "minishop_db";
    static constexpr const char* kCookieSid = "CSYLAR_SID";
    static constexpr const char* kServerName = "csylar-minishop/1.0.0";

    // ==================== YAML 配置项（同步暴露在 /_sys/config） ====================
    static rare::ConfigVar<std::string>::ptr g_cfg_host =
            rare::Config::Lookup("minishop.host", std::string("0.0.0.0"), "MiniShop HTTP bind host");
    static rare::ConfigVar<uint16_t>::ptr g_cfg_port =
            rare::Config::Lookup("minishop.port", (uint16_t)8088, "MiniShop HTTP bind port");
    static rare::ConfigVar<uint32_t>::ptr g_cfg_threads =
            rare::Config::Lookup("minishop.threads", (uint32_t)4, "MiniShop IOManager worker threads");
    static rare::ConfigVar<bool>::ptr g_cfg_keepalive =
            rare::Config::Lookup("minishop.keepalive", true, "MiniShop HTTP keep-alive enabled");
    static rare::ConfigVar<std::string>::ptr g_cfg_db_path =
            rare::Config::Lookup("minishop.db_path", std::string("/home/gs/Documents/chenanqi/csylar/bin/minishop.db"),
                                 "MiniShop SQLite3 database absolute path");
    static rare::ConfigVar<uint64_t>::ptr g_cfg_cache_ttl_ms =
            rare::Config::Lookup("minishop.cache_ttl_ms", (uint64_t)15000, "Product detail cache TTL in ms");
    static rare::ConfigVar<int64_t>::ptr g_cfg_session_ttl_sec =
            rare::Config::Lookup("minishop.session_ttl_sec", (int64_t)3600, "Session expiration in seconds");
    static rare::ConfigVar<int64_t>::ptr g_cfg_order_timeout_sec = rare::Config::Lookup(
            "minishop.order_timeout_sec", (int64_t)120, "Unpaid order auto-expire timeout in seconds");
    static rare::ConfigVar<uint32_t>::ptr g_cfg_rl_window_sec =
            rare::Config::Lookup("minishop.rate_limit_window_sec", (uint32_t)10, "Rate limit window in seconds");
    static rare::ConfigVar<uint32_t>::ptr g_cfg_rl_max_req =
            rare::Config::Lookup("minishop.rate_limit_max_requests", (uint32_t)5, "Max requests per rate-limit window");
    static rare::ConfigVar<std::string>::ptr g_cfg_salt = rare::Config::Lookup(
            "minishop.password_salt", std::string("csylar-minishop-demo-salt-2026"), "HMAC-SHA256 password salt");

    // ==================== 辅助工具 ====================
    static std::string toAbsPath(const std::string& path) {
        if (path.empty()) {
            return "/tmp/minishop.db";
        }
        if (path[0] == '/') {
            return path;
        }
        char cwd[PATH_MAX] = {0};
        if (getcwd(cwd, sizeof(cwd)) != nullptr) {
            return std::string(cwd) + "/" + path;
        }
        return "/tmp/" + path;
    }

    static std::string hashPassword(const std::string& password) {
        std::string raw = rare::hmac_sha256(password, g_cfg_salt->getValue());
        return rare::hexstring_from_data(raw);
    }

    static std::string formatPriceYuan(int64_t cents) {
        std::ostringstream oss;
        if (cents < 0) {
            oss << "-";
            cents = -cents;
        }
        oss << (cents / 100) << "." << std::setw(2) << std::setfill('0') << (cents % 100);
        return oss.str();
    }

    static std::string generateRequestId() {
        static std::atomic<uint64_t> seq{0};
        std::ostringstream oss;
        oss << "req-" << rare::GetCurrentMS() << "-" << (++seq) << "-" << rare::random_string(6);
        return oss.str();
    }

    static std::string generateOrderNo() {
        static std::atomic<uint64_t> seq{1000};
        std::ostringstream oss;
        oss << "ORD-" << rare::Time2Str(time(nullptr), "%Y%m%d%H%M%S") << "-" << (++seq) << "-"
            << rare::random_string(4, "0123456789ABCDEF");
        return oss.str();
    }

    static bool parsePositiveInt64(const std::string& s, int64_t& out) {
        if (s.empty()) {
            return false;
        }
        for (char c: s) {
            if (c < '0' || c > '9') {
                return false;
            }
        }
        try {
            out = std::stoll(s);
            return out > 0;
        } catch (...) {
            return false;
        }
    }

    static std::string extractClientIp(const rare::http::HttpSession::ptr& session) {
        if (!session) {
            return "unknown";
        }
        std::string remote = session->getRemoteAddressString();
        auto pos = remote.rfind(':');
        if (pos != std::string::npos) {
            return remote.substr(0, pos);
        }
        return remote.empty() ? "unknown" : remote;
    }

    static void applyCorsHeaders(const rare::http::HttpResponse::ptr& res) {
        res->setHeader("Access-Control-Allow-Origin", "*");
        res->setHeader("Access-Control-Allow-Methods", "GET, POST, PUT, PATCH, DELETE, OPTIONS");
        res->setHeader("Access-Control-Allow-Headers",
                       "Content-Type, Authorization, Idempotency-Key, X-Request-Id, Cookie");
        res->setHeader("Access-Control-Expose-Headers",
                       "X-Request-Id, X-Response-Time-Ms, X-Cache, X-RateLimit-Limit, X-RateLimit-Remaining, "
                       "X-RateLimit-Reset, Retry-After");
    }

    static void writeJson(const rare::http::HttpResponse::ptr& res, rare::http::HttpStatus status, int code,
                          const std::string& message, const Json::Value& data, const std::string& req_id) {
        res->setStatus(status);
        res->setHeader("Content-Type", "application/json; charset=utf-8");
        Json::Value root(Json::objectValue);
        root["code"] = code;
        root["message"] = message;
        root["request_id"] = req_id;
        root["timestamp"] = static_cast<Json::Int64>(time(nullptr));
        if (!data.isNull()) {
            root["data"] = data;
        }
        res->setBody(rare::JsonUtil::ToString(root));
    }

    static bool parseJsonBody(const rare::http::HttpRequest::ptr& req, Json::Value& out, std::string& err) {
        if (req->getBody().empty()) {
            err = "request body is empty";
            return false;
        }
        if (!rare::JsonUtil::FromString(out, req->getBody()) || !out.isObject()) {
            err = "request body must be a valid JSON object";
            return false;
        }
        return true;
    }

    // ==================== 运行时指标收集器 ====================
    class MetricsCollector {
    public:
        MetricsCollector() : m_startTime(time(nullptr)) {
        }

        void recordRequest(const std::string& method, int status_code, uint64_t cost_ms) {
            ++m_totalRequests;
            m_totalLatencyMs += cost_ms;
            rare::Mutex::Lock lock(&m_mutex);
            m_methodCounts[method]++;
            m_statusCounts[status_code]++;
        }

        void incTimerTicks() {
            ++m_timerTicks;
        }
        void addExpiredOrders(uint64_t n) {
            m_autoExpiredOrders += n;
        }

        Json::Value toJson() {
            Json::Value v(Json::objectValue);
            time_t now = time(nullptr);
            uint64_t total = m_totalRequests.load();
            v["server"] = kServerName;
            v["started_at"] = rare::Time2Str(m_startTime);
            v["uptime_seconds"] = static_cast<Json::Int64>(now - m_startTime);
            v["total_fibers"] = static_cast<Json::UInt64>(rare::Fiber::TotalFibers());
            v["total_requests"] = static_cast<Json::UInt64>(total);
            v["avg_latency_ms"] = total > 0 ? (static_cast<double>(m_totalLatencyMs.load()) / total) : 0.0;
            v["timer_ticks"] = static_cast<Json::UInt64>(m_timerTicks.load());
            v["auto_expired_orders"] = static_cast<Json::UInt64>(m_autoExpiredOrders.load());

            Json::Value by_method(Json::objectValue);
            Json::Value by_status(Json::objectValue);
            {
                rare::Mutex::Lock lock(&m_mutex);
                for (const auto& kv: m_methodCounts) {
                    by_method[kv.first] = static_cast<Json::UInt64>(kv.second);
                }
                for (const auto& kv: m_statusCounts) {
                    by_status[std::to_string(kv.first)] = static_cast<Json::UInt64>(kv.second);
                }
            }
            v["requests_by_method"] = by_method;
            v["requests_by_status"] = by_status;
            return v;
        }

        time_t getStartTime() const {
            return m_startTime;
        }

    private:
        time_t m_startTime;
        std::atomic<uint64_t> m_totalRequests{0};
        std::atomic<uint64_t> m_totalLatencyMs{0};
        std::atomic<uint64_t> m_timerTicks{0};
        std::atomic<uint64_t> m_autoExpiredOrders{0};
        rare::Mutex m_mutex;
        std::map<std::string, uint64_t> m_methodCounts;
        std::map<int, uint64_t> m_statusCounts;
    };

    static MetricsCollector g_metrics;

    // ==================== 线程安全商品热点 TTL 缓存 ====================
    class ProductCache {
    public:
        struct Entry {
            Json::Value value;
            uint64_t expire_ms = 0;
        };

        bool get(int64_t product_id, Json::Value& out) {
            uint64_t now = rare::GetCurrentMS();
            {
                rare::RWMutex::ReadLock lock(&m_mutex);
                auto it = m_items.find(product_id);
                if (it == m_items.end()) {
                    ++m_misses;
                    return false;
                }
                if (it->second.expire_ms > now) {
                    out = it->second.value;
                    ++m_hits;
                    return true;
                }
            }
            {
                rare::RWMutex::WriteLock lock(&m_mutex);
                auto it = m_items.find(product_id);
                if (it != m_items.end() && it->second.expire_ms <= now) {
                    m_items.erase(it);
                    ++m_evictions;
                }
            }
            ++m_misses;
            return false;
        }

        void put(int64_t product_id, const Json::Value& val, uint64_t ttl_ms) {
            rare::RWMutex::WriteLock lock(&m_mutex);
            m_items[product_id] = Entry{val, rare::GetCurrentMS() + ttl_ms};
        }

        void invalidate(int64_t product_id) {
            rare::RWMutex::WriteLock lock(&m_mutex);
            if (m_items.erase(product_id) > 0) {
                ++m_invalidations;
            }
        }

        size_t cleanupExpired() {
            uint64_t now = rare::GetCurrentMS();
            size_t removed = 0;
            rare::RWMutex::WriteLock lock(&m_mutex);
            for (auto it = m_items.begin(); it != m_items.end();) {
                if (it->second.expire_ms <= now) {
                    it = m_items.erase(it);
                    ++removed;
                    ++m_evictions;
                } else {
                    ++it;
                }
            }
            return removed;
        }

        Json::Value statsJson() {
            Json::Value v(Json::objectValue);
            uint64_t h = m_hits.load();
            uint64_t m = m_misses.load();
            size_t sz = 0;
            {
                rare::RWMutex::ReadLock lock(&m_mutex);
                sz = m_items.size();
            }
            v["entries"] = static_cast<Json::UInt64>(sz);
            v["hits"] = static_cast<Json::UInt64>(h);
            v["misses"] = static_cast<Json::UInt64>(m);
            v["invalidations"] = static_cast<Json::UInt64>(m_invalidations.load());
            v["evictions"] = static_cast<Json::UInt64>(m_evictions.load());
            v["hit_rate"] = (h + m) > 0 ? (static_cast<double>(h) / (h + m)) : 0.0;
            v["ttl_ms"] = static_cast<Json::UInt64>(g_cfg_cache_ttl_ms->getValue());
            return v;
        }

    private:
        rare::RWMutex m_mutex;
        std::unordered_map<int64_t, Entry> m_items;
        std::atomic<uint64_t> m_hits{0};
        std::atomic<uint64_t> m_misses{0};
        std::atomic<uint64_t> m_invalidations{0};
        std::atomic<uint64_t> m_evictions{0};
    };

    static ProductCache g_product_cache;

    // ==================== 滑动窗口 IP 限流器 ====================
    class SlidingWindowRateLimiter {
    public:
        struct Result {
            bool allowed = true;
            uint32_t limit = 0;
            uint32_t remaining = 0;
            uint64_t reset_after_sec = 0;
        };

        Result check(const std::string& key, uint32_t limit, uint32_t window_sec) {
            uint64_t now_ms = rare::GetCurrentMS();
            uint64_t window_ms = static_cast<uint64_t>(window_sec) * 1000;
            rare::Mutex::Lock lock(&m_mutex);
            auto& q = m_windows[key];
            while (!q.empty() && now_ms - q.front() >= window_ms) {
                q.pop_front();
            }
            Result res;
            res.limit = limit;
            if (q.size() >= limit) {
                res.allowed = false;
                res.remaining = 0;
                uint64_t oldest = q.front();
                uint64_t wait_ms = (oldest + window_ms > now_ms) ? (oldest + window_ms - now_ms) : 1000;
                res.reset_after_sec = (wait_ms + 999) / 1000;
                ++m_rejected;
                return res;
            }
            q.push_back(now_ms);
            res.allowed = true;
            res.remaining = limit - static_cast<uint32_t>(q.size());
            uint64_t oldest = q.front();
            uint64_t wait_ms = (oldest + window_ms > now_ms) ? (oldest + window_ms - now_ms) : window_ms;
            res.reset_after_sec = (wait_ms + 999) / 1000;
            ++m_passed;
            return res;
        }

        Json::Value statsJson() {
            Json::Value v(Json::objectValue);
            v["passed"] = static_cast<Json::UInt64>(m_passed.load());
            v["rejected"] = static_cast<Json::UInt64>(m_rejected.load());
            v["window_sec"] = g_cfg_rl_window_sec->getValue();
            v["max_requests"] = g_cfg_rl_max_req->getValue();
            return v;
        }

    private:
        rare::Mutex m_mutex;
        std::unordered_map<std::string, std::deque<uint64_t>> m_windows;
        std::atomic<uint64_t> m_passed{0};
        std::atomic<uint64_t> m_rejected{0};
    };

    static SlidingWindowRateLimiter g_rate_limiter;

    // ==================== 用户会话与认证信息 ====================
    struct AuthUser {
        int64_t user_id = 0;
        std::string username;
        std::string role;
        std::string nickname;
        std::string session_id;
    };

    static std::atomic<int64_t> g_active_sessions{0};

    static bool authenticateRequest(const rare::http::HttpRequest::ptr& req, AuthUser& out) {
        std::string sid;
        std::string auth = req->getHeader("Authorization");
        if (auth.size() > 7 && strncasecmp(auth.c_str(), "Bearer ", 7) == 0) {
            sid = rare::StringUtil::Trim(auth.substr(7));
        }
        if (sid.empty()) {
            sid = rare::StringUtil::Trim(req->getCookie(kCookieSid));
        }
        if (sid.empty()) {
            return false;
        }
        auto sess = rare::http::SessionDatMgr::GetInstance()->get(sid);
        if (!sess) {
            return false;
        }
        int64_t uid = sess->getData<int64_t>("user_id", 0);
        if (uid <= 0) {
            return false;
        }
        out.user_id = uid;
        out.username = sess->getData<std::string>("username", "");
        out.role = sess->getData<std::string>("role", "customer");
        out.nickname = sess->getData<std::string>("nickname", "");
        out.session_id = sid;
        return true;
    }

    // ==================== 数据库访问层（SQLite3Mgr 连接池 + 写互斥序列化） ====================
    static rare::Mutex g_db_write_mutex;

    static rare::SQLite3::ptr getDbConn() {
        return rare::SQLite3Mgr::GetInstance()->get(kDbName);
    }

    static bool initDatabase(const std::string& db_path, bool reset_db) {
        std::string abs_path = toAbsPath(db_path);
        if (reset_db) {
            unlink(abs_path.c_str());
            unlink((abs_path + "-wal").c_str());
            unlink((abs_path + "-shm").c_str());
            RARE_LOG_INFO(g_logger) << "Reset database requested, removed old db: " << abs_path;
        }

        std::map<std::string, std::string> params;
        params["path"] = abs_path;
        params["sql"] =
                "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA busy_timeout=5000; PRAGMA foreign_keys=ON;";
        rare::SQLite3Mgr::GetInstance()->registerSQLite3(kDbName, params);

        auto db = getDbConn();
        if (!db) {
            RARE_LOG_ERROR(g_logger) << "Failed to open SQLite3 database at: " << abs_path;
            return false;
        }

        const char* ddl_sql = R"SQL(
        CREATE TABLE IF NOT EXISTS users (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            username TEXT NOT NULL UNIQUE,
            password_hash TEXT NOT NULL,
            role TEXT NOT NULL DEFAULT 'customer',
            nickname TEXT NOT NULL DEFAULT '',
            email TEXT NOT NULL DEFAULT '',
            created_at INTEGER NOT NULL
        );

        CREATE TABLE IF NOT EXISTS products (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            sku TEXT NOT NULL UNIQUE,
            name TEXT NOT NULL,
            category TEXT NOT NULL,
            description TEXT NOT NULL DEFAULT '',
            price_cents INTEGER NOT NULL,
            stock INTEGER NOT NULL,
            status TEXT NOT NULL DEFAULT 'ACTIVE',
            created_at INTEGER NOT NULL,
            updated_at INTEGER NOT NULL
        );

        CREATE TABLE IF NOT EXISTS orders (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            order_no TEXT NOT NULL UNIQUE,
            user_id INTEGER NOT NULL,
            username TEXT NOT NULL,
            status TEXT NOT NULL,
            total_cents INTEGER NOT NULL,
            idempotency_key TEXT UNIQUE,
            pay_channel TEXT NOT NULL DEFAULT '',
            remark TEXT NOT NULL DEFAULT '',
            created_at INTEGER NOT NULL,
            updated_at INTEGER NOT NULL,
            expires_at INTEGER NOT NULL,
            paid_at INTEGER NOT NULL DEFAULT 0
        );

        CREATE TABLE IF NOT EXISTS order_items (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            order_id INTEGER NOT NULL,
            product_id INTEGER NOT NULL,
            sku TEXT NOT NULL,
            product_name TEXT NOT NULL,
            unit_price_cents INTEGER NOT NULL,
            quantity INTEGER NOT NULL,
            subtotal_cents INTEGER NOT NULL
        );

        CREATE INDEX IF NOT EXISTS idx_products_category ON products(category);
        CREATE INDEX IF NOT EXISTS idx_orders_user_id ON orders(user_id);
        CREATE INDEX IF NOT EXISTS idx_orders_status_expires ON orders(status, expires_at);
        CREATE INDEX IF NOT EXISTS idx_order_items_order_id ON order_items(order_id);
    )SQL";

        if (db->execute(ddl_sql) != SQLITE_OK) {
            RARE_LOG_ERROR(g_logger) << "Init schema failed: " << db->getErrStr();
            return false;
        }

        // 灌入默认用户（仅当 users 表为空）
        {
            auto rs = db->query("SELECT COUNT(*) FROM users;");
            int64_t cnt = (rs && rs->next()) ? rs->getInt64(0) : 0;
            if (cnt == 0) {
                int64_t now = time(nullptr);
                db->execStmt(
                        "INSERT INTO users (username, password_hash, role, nickname, email, created_at) "
                        "VALUES (?, ?, ?, ?, ?, ?);",
                        std::string("admin"), hashPassword("Admin@123"), std::string("admin"),
                        std::string("商城管理员"), std::string("admin@csylar.local"), now);
                db->execStmt(
                        "INSERT INTO users (username, password_hash, role, nickname, email, created_at) "
                        "VALUES (?, ?, ?, ?, ?, ?);",
                        std::string("alice"), hashPassword("Alice@123"), std::string("customer"),
                        std::string("测试买家 Alice"), std::string("alice@csylar.local"), now);
                RARE_LOG_INFO(g_logger) << "Seeded default users: admin/Admin@123, alice/Alice@123";
            }
        }

        // 灌入预置商品（仅当 products 表为空）
        {
            auto rs = db->query("SELECT COUNT(*) FROM products;");
            int64_t cnt = (rs && rs->next()) ? rs->getInt64(0) : 0;
            if (cnt == 0) {
                int64_t now = time(nullptr);
                struct SeedProduct {
                    const char* sku;
                    const char* name;
                    const char* category;
                    const char* desc;
                    int64_t price_cents;
                    int64_t stock;
                };
                const SeedProduct seeds[] = {
                        {"KB-001", "Keychron Q1 客制化机械键盘", "peripherals",
                         "CNC 铝合金机身，热插拔轴座，支持 QMK/VIA 开源改键", 89900, 25},
                        {"HD-002", "Sony WH-1000XM5 无线降噪耳机", "audio",
                         "双芯驱动主动降噪，30小时长续航，LDAC 高解析音频", 219900, 15},
                        {"MN-003", "Dell U2723QE 27寸 4K IPS 显示器", "display",
                         "IPS Black 面板，98% DCI-P3 色域，90W Type-C 一线连", 369900, 10},
                        {"CH-004", "Herman 人体工学网布办公椅", "furniture",
                         "自适应腰托与透气高弹网布，适合长时间编码研发", 429900, 8},
                        {"DEV-005", "Jetson Orin Nano 边缘 AI 开发套件", "hardware",
                         "40 TOPS 端侧算力，适合机器人与嵌入式视觉部署", 189900, 12},
                        {"SECKILL-006", "【限量秒杀】极客定制 PBT 键帽礼盒", "seckill",
                         "限量 3 套秒杀款，专用于测试并发抢购防超卖与库存不足回滚", 9900, 3},
                };
                for (const auto& p: seeds) {
                    db->execStmt(
                            "INSERT INTO products (sku, name, category, description, price_cents, stock, status, "
                            "created_at, updated_at) VALUES (?, ?, ?, ?, ?, ?, 'ACTIVE', ?, ?);",
                            std::string(p.sku), std::string(p.name), std::string(p.category), std::string(p.desc),
                            p.price_cents, p.stock, now, now);
                }
                RARE_LOG_INFO(g_logger) << "Seeded 6 demo products into SQLite3: " << abs_path;
            }
        }

        return true;
    }

    static Json::Value productRowToJson(const rare::ISQLData::ptr& rs) {
        Json::Value p(Json::objectValue);
        int64_t price_cents = rs->getInt64(5);
        p["id"] = static_cast<Json::Int64>(rs->getInt64(0));
        p["sku"] = rs->getString(1);
        p["name"] = rs->getString(2);
        p["category"] = rs->getString(3);
        p["description"] = rs->getString(4);
        p["price_cents"] = static_cast<Json::Int64>(price_cents);
        p["price"] = formatPriceYuan(price_cents);
        p["stock"] = static_cast<Json::Int64>(rs->getInt64(6));
        p["status"] = rs->getString(7);
        p["created_at"] = static_cast<Json::Int64>(rs->getInt64(8));
        p["updated_at"] = static_cast<Json::Int64>(rs->getInt64(9));
        return p;
    }

    static bool loadOrderDetailJson(const rare::SQLite3::ptr& db, const std::string& order_no, Json::Value& out_order,
                                    int64_t* out_owner_id = nullptr) {
        auto rs = db->queryStmt(
                "SELECT id, order_no, user_id, username, status, total_cents, COALESCE(idempotency_key, ''), "
                "pay_channel, remark, created_at, updated_at, expires_at, paid_at "
                "FROM orders WHERE order_no = ?;",
                order_no);
        if (!rs || !rs->next()) {
            return false;
        }
        int64_t order_id = rs->getInt64(0);
        int64_t owner_id = rs->getInt64(2);
        int64_t total_cents = rs->getInt64(5);
        if (out_owner_id) {
            *out_owner_id = owner_id;
        }

        out_order = Json::Value(Json::objectValue);
        out_order["id"] = static_cast<Json::Int64>(order_id);
        out_order["order_no"] = rs->getString(1);
        out_order["user_id"] = static_cast<Json::Int64>(owner_id);
        out_order["username"] = rs->getString(3);
        out_order["status"] = rs->getString(4);
        out_order["total_cents"] = static_cast<Json::Int64>(total_cents);
        out_order["total_amount"] = formatPriceYuan(total_cents);
        out_order["idempotency_key"] = rs->getString(6);
        out_order["pay_channel"] = rs->getString(7);
        out_order["remark"] = rs->getString(8);
        out_order["created_at"] = static_cast<Json::Int64>(rs->getInt64(9));
        out_order["updated_at"] = static_cast<Json::Int64>(rs->getInt64(10));
        out_order["expires_at"] = static_cast<Json::Int64>(rs->getInt64(11));
        out_order["paid_at"] = static_cast<Json::Int64>(rs->getInt64(12));

        Json::Value items(Json::arrayValue);
        auto irs = db->queryStmt(
                "SELECT product_id, sku, product_name, unit_price_cents, quantity, subtotal_cents "
                "FROM order_items WHERE order_id = ? ORDER BY id ASC;",
                order_id);
        while (irs && irs->next()) {
            Json::Value it(Json::objectValue);
            int64_t unit_cents = irs->getInt64(3);
            int64_t sub_cents = irs->getInt64(5);
            it["product_id"] = static_cast<Json::Int64>(irs->getInt64(0));
            it["sku"] = irs->getString(1);
            it["product_name"] = irs->getString(2);
            it["unit_price_cents"] = static_cast<Json::Int64>(unit_cents);
            it["unit_price"] = formatPriceYuan(unit_cents);
            it["quantity"] = static_cast<Json::Int64>(irs->getInt64(4));
            it["subtotal_cents"] = static_cast<Json::Int64>(sub_cents);
            it["subtotal"] = formatPriceYuan(sub_cents);
            items.append(it);
        }
        out_order["items"] = items;
        return true;
    }

    // ==================== 后台定时器：扫描并自动取消超时未支付订单 ====================
    static uint64_t expireOverdueOrders() {
        rare::Mutex::Lock wlock(&g_db_write_mutex);
        auto db = getDbConn();
        if (!db) {
            return 0;
        }

        int64_t now = time(nullptr);
        std::vector<int64_t> overdue_ids;
        {
            auto rs = db->queryStmt("SELECT id FROM orders WHERE status = 'PENDING' AND expires_at <= ?;", now);
            while (rs && rs->next()) {
                overdue_ids.push_back(rs->getInt64(0));
            }
        }
        if (overdue_ids.empty()) {
            return 0;
        }

        auto trans = db->openTransaction(false);
        if (!trans) {
            return 0;
        }

        std::vector<int64_t> affected_products;
        uint64_t expired_count = 0;
        for (int64_t oid: overdue_ids) {
            int rt = db->execStmt(
                    "UPDATE orders SET status = 'EXPIRED', updated_at = ? WHERE id = ? AND status = 'PENDING';", now,
                    oid);
            if (rt != SQLITE_OK) {
                trans->rollback();
                return 0;
            }
            if (sqlite3_changes(db->getDB()) == 0) {
                continue;
            }
            auto irs = db->queryStmt("SELECT product_id, quantity FROM order_items WHERE order_id = ?;", oid);
            std::vector<std::pair<int64_t, int64_t>> restores;
            while (irs && irs->next()) {
                restores.emplace_back(irs->getInt64(0), irs->getInt64(1));
            }
            for (const auto& r: restores) {
                if (db->execStmt("UPDATE products SET stock = stock + ?, updated_at = ? WHERE id = ?;", r.second, now,
                                 r.first) != SQLITE_OK) {
                    trans->rollback();
                    return 0;
                }
                affected_products.push_back(r.first);
            }
            ++expired_count;
        }

        if (!trans->commit()) {
            trans->rollback();
            return 0;
        }

        for (int64_t pid: affected_products) {
            g_product_cache.invalidate(pid);
        }
        if (expired_count > 0) {
            g_metrics.addExpiredOrders(expired_count);
            RARE_LOG_INFO(g_logger) << "[Timer] Auto-expired " << expired_count
                                    << " unpaid order(s) and restored inventory.";
        }
        return expired_count;
    }

    // ==================== 中间件包装器（CORS + RequestID + 访问日志 + 指标） ====================
    using RouteHandler = std::function<void(rare::http::HttpRequest::ptr, rare::http::HttpResponse::ptr,
                                            rare::http::HttpSession::ptr, const std::string&)>;

    static rare::http::FunctionServlet::callback wrapApi(RouteHandler handler) {
        return [handler = std::move(handler)](rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                                              rare::http::HttpSession::ptr session) -> int32_t {
            uint64_t start_ms = rare::GetCurrentMS();
            std::string req_id = req->getHeader("X-Request-Id");
            if (req_id.empty()) {
                req_id = generateRequestId();
            }
            res->setHeader("X-Request-Id", req_id);
            applyCorsHeaders(res);

            if (req->getMethod() == rare::http::HttpMethod::OPTIONS) {
                res->setStatus(rare::http::HttpStatus::NO_CONTENT);
            } else {
                try {
                    handler(req, res, session, req_id);
                } catch (const std::exception& e) {
                    RARE_LOG_ERROR(g_logger) << "Unhandled exception req_id=" << req_id << " what=" << e.what();
                    writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001,
                              std::string("internal error: ") + e.what(), Json::nullValue, req_id);
                }
            }

            uint64_t cost_ms = rare::GetCurrentMS() - start_ms;
            res->setHeader("X-Response-Time-Ms", std::to_string(cost_ms));
            std::string method = rare::http::HttpMethodToString(req->getMethod());
            int status_code = static_cast<int>(res->getStatus());
            g_metrics.recordRequest(method, status_code, cost_ms);

            RARE_LOG_INFO(g_logger) << "[" << req_id << "] " << extractClientIp(session) << " \"" << method << " "
                                    << req->getPath() << (req->getQuery().empty() ? "" : "?" + req->getQuery()) << "\" "
                                    << status_code << " " << cost_ms << "ms";
            return 0;
        };
    }

    class JsonNotFoundServlet : public rare::http::Servlet {
    public:
        JsonNotFoundServlet() : Servlet("JsonNotFoundServlet") {
        }

        int32_t handle(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                       rare::http::HttpSession::ptr session) override {
            auto cb = wrapApi([](rare::http::HttpRequest::ptr r, rare::http::HttpResponse::ptr rsp,
                                 rare::http::HttpSession::ptr, const std::string& req_id) {
                Json::Value detail(Json::objectValue);
                detail["path"] = r->getPath();
                detail["method"] = rare::http::HttpMethodToString(r->getMethod());
                writeJson(rsp, rare::http::HttpStatus::NOT_FOUND, 40401, "route not found", detail, req_id);
            });
            return cb(req, res, session);
        }
    };

    // ==================== 1. 系统与运维接口 ====================
    static void handleHealth(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                             rare::http::HttpSession::ptr, const std::string& req_id) {
        if (req->getMethod() != rare::http::HttpMethod::GET) {
            writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "use GET", Json::nullValue, req_id);
            return;
        }
        bool db_ok = false;
        auto db = getDbConn();
        if (db) {
            auto rs = db->query("SELECT 1;");
            if (rs && rs->next() && rs->getInt32(0) == 1) {
                db_ok = true;
            }
        }
        Json::Value data(Json::objectValue);
        data["status"] = db_ok ? "UP" : "DEGRADED";
        data["service"] = "csylar-minishop";
        data["version"] = "1.0.0";
        data["db_connected"] = db_ok;
        data["fibers"] = static_cast<Json::UInt64>(rare::Fiber::TotalFibers());
        data["uptime_seconds"] = static_cast<Json::Int64>(time(nullptr) - g_metrics.getStartTime());
        writeJson(res, db_ok ? rare::http::HttpStatus::OK : rare::http::HttpStatus::SERVICE_UNAVAILABLE,
                  db_ok ? 0 : 50001, db_ok ? "ok" : "database unavailable", data, req_id);
    }

    static void handleMetrics(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                              rare::http::HttpSession::ptr, const std::string& req_id) {
        if (req->getMethod() != rare::http::HttpMethod::GET) {
            writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "use GET", Json::nullValue, req_id);
            return;
        }
        Json::Value data = g_metrics.toJson();
        data["product_cache"] = g_product_cache.statsJson();
        data["rate_limiter"] = g_rate_limiter.statsJson();
        data["active_sessions_estimate"] = static_cast<Json::Int64>(std::max<int64_t>(0, g_active_sessions.load()));

        auto db = getDbConn();
        if (db) {
            Json::Value db_stats(Json::objectValue);
            auto r1 = db->query("SELECT COUNT(*) FROM users;");
            db_stats["users"] = static_cast<Json::Int64>((r1 && r1->next()) ? r1->getInt64(0) : 0);
            auto r2 = db->query("SELECT COUNT(*), COALESCE(SUM(stock), 0) FROM products WHERE status = 'ACTIVE';");
            if (r2 && r2->next()) {
                db_stats["active_products"] = static_cast<Json::Int64>(r2->getInt64(0));
                db_stats["total_stock"] = static_cast<Json::Int64>(r2->getInt64(1));
            }
            auto r3 = db->query("SELECT status, COUNT(*) FROM orders GROUP BY status;");
            Json::Value ord_by_status(Json::objectValue);
            while (r3 && r3->next()) {
                ord_by_status[r3->getString(0)] = static_cast<Json::Int64>(r3->getInt64(1));
            }
            db_stats["orders_by_status"] = ord_by_status;
            data["database"] = db_stats;
        }

        writeJson(res, rare::http::HttpStatus::OK, 0, "ok", data, req_id);
    }

    // ==================== 2. 认证与会话接口 ====================
    static void handleRegister(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                               rare::http::HttpSession::ptr, const std::string& req_id) {
        if (req->getMethod() != rare::http::HttpMethod::POST) {
            writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "use POST", Json::nullValue, req_id);
            return;
        }
        Json::Value body;
        std::string err;
        if (!parseJsonBody(req, body, err)) {
            writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001, err, Json::nullValue, req_id);
            return;
        }
        std::string username = rare::StringUtil::Trim(rare::JsonUtil::GetString(body, "username"));
        std::string password = rare::JsonUtil::GetString(body, "password");
        std::string nickname = rare::StringUtil::Trim(rare::JsonUtil::GetString(body, "nickname", username));
        std::string email = rare::StringUtil::Trim(rare::JsonUtil::GetString(body, "email"));

        if (username.size() < 3 || username.size() > 32) {
            writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001, "username length must be between 3 and 32",
                      Json::nullValue, req_id);
            return;
        }
        if (password.size() < 6 || password.size() > 64) {
            writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001, "password length must be between 6 and 64",
                      Json::nullValue, req_id);
            return;
        }

        rare::Mutex::Lock wlock(&g_db_write_mutex);
        auto db = getDbConn();
        if (!db) {
            writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001, "db unavailable", Json::nullValue,
                      req_id);
            return;
        }
        int64_t now = time(nullptr);
        int rt = db->execStmt(
                "INSERT INTO users (username, password_hash, role, nickname, email, created_at) "
                "VALUES (?, ?, 'customer', ?, ?, ?);",
                username, hashPassword(password), nickname, email, now);
        if (rt != SQLITE_OK) {
            if (db->getErrno() == SQLITE_CONSTRAINT || db->getErrStr().find("UNIQUE") != std::string::npos) {
                writeJson(res, rare::http::HttpStatus::CONFLICT, 40901, "username already exists", Json::nullValue,
                          req_id);
                return;
            }
            writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001,
                      "failed to create user: " + db->getErrStr(), Json::nullValue, req_id);
            return;
        }

        Json::Value data(Json::objectValue);
        data["id"] = static_cast<Json::Int64>(db->getLastInsertId());
        data["username"] = username;
        data["role"] = "customer";
        data["nickname"] = nickname;
        data["email"] = email;
        data["created_at"] = static_cast<Json::Int64>(now);
        writeJson(res, rare::http::HttpStatus::CREATED, 0, "registered", data, req_id);
    }

    static void handleLogin(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                            rare::http::HttpSession::ptr, const std::string& req_id) {
        if (req->getMethod() != rare::http::HttpMethod::POST) {
            writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "use POST", Json::nullValue, req_id);
            return;
        }
        Json::Value body;
        std::string err;
        if (!parseJsonBody(req, body, err)) {
            writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001, err, Json::nullValue, req_id);
            return;
        }
        std::string username = rare::StringUtil::Trim(rare::JsonUtil::GetString(body, "username"));
        std::string password = rare::JsonUtil::GetString(body, "password");
        if (username.empty() || password.empty()) {
            writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001, "username and password are required",
                      Json::nullValue, req_id);
            return;
        }

        auto db = getDbConn();
        if (!db) {
            writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001, "db unavailable", Json::nullValue,
                      req_id);
            return;
        }
        auto rs = db->queryStmt(
                "SELECT id, username, password_hash, role, nickname, email FROM users WHERE username = ?;", username);
        if (!rs || !rs->next() || rs->getString(2) != hashPassword(password)) {
            writeJson(res, rare::http::HttpStatus::UNAUTHORIZED, 40101, "invalid username or password", Json::nullValue,
                      req_id);
            return;
        }

        int64_t user_id = rs->getInt64(0);
        std::string role = rs->getString(3);
        std::string nickname = rs->getString(4);
        std::string email = rs->getString(5);

        std::string seed = std::to_string(user_id) + "|" + username + "|" + std::to_string(rare::GetCurrentMS()) + "|" +
                           rare::random_string(24);
        std::string token = rare::sha1(seed);

        rare::http::SessionData::ptr sess(new rare::http::SessionData(false));
        sess->setId(token);
        sess->setLastAccessTime(time(nullptr));
        sess->setData<int64_t>("user_id", user_id);
        sess->setData<std::string>("username", username);
        sess->setData<std::string>("role", role);
        sess->setData<std::string>("nickname", nickname);
        rare::http::SessionDatMgr::GetInstance()->add(sess);
        ++g_active_sessions;

        time_t expire_at = time(nullptr) + g_cfg_session_ttl_sec->getValue();
        res->setCookie(kCookieSid, token, expire_at, "/");

        Json::Value user(Json::objectValue);
        user["id"] = static_cast<Json::Int64>(user_id);
        user["username"] = username;
        user["role"] = role;
        user["nickname"] = nickname;
        user["email"] = email;

        Json::Value data(Json::objectValue);
        data["token"] = token;
        data["token_type"] = "Bearer";
        data["cookie_name"] = kCookieSid;
        data["expires_in"] = static_cast<Json::Int64>(g_cfg_session_ttl_sec->getValue());
        data["user"] = user;
        writeJson(res, rare::http::HttpStatus::OK, 0, "login success", data, req_id);
    }

    static void handleMe(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                         rare::http::HttpSession::ptr, const std::string& req_id) {
        if (req->getMethod() != rare::http::HttpMethod::GET) {
            writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "use GET", Json::nullValue, req_id);
            return;
        }
        AuthUser user;
        if (!authenticateRequest(req, user)) {
            writeJson(res, rare::http::HttpStatus::UNAUTHORIZED, 40101,
                      "unauthorized: provide Authorization: Bearer <token> or Cookie CSYLAR_SID", Json::nullValue,
                      req_id);
            return;
        }
        Json::Value data(Json::objectValue);
        data["id"] = static_cast<Json::Int64>(user.user_id);
        data["username"] = user.username;
        data["role"] = user.role;
        data["nickname"] = user.nickname;
        data["session_id"] = user.session_id;
        writeJson(res, rare::http::HttpStatus::OK, 0, "ok", data, req_id);
    }

    static void handleLogout(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                             rare::http::HttpSession::ptr, const std::string& req_id) {
        if (req->getMethod() != rare::http::HttpMethod::POST) {
            writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "use POST", Json::nullValue, req_id);
            return;
        }
        AuthUser user;
        if (!authenticateRequest(req, user)) {
            writeJson(res, rare::http::HttpStatus::UNAUTHORIZED, 40101, "not logged in", Json::nullValue, req_id);
            return;
        }
        rare::http::SessionDatMgr::GetInstance()->del(user.session_id);
        --g_active_sessions;
        res->setCookie(kCookieSid, "", 1, "/");
        Json::Value data(Json::objectValue);
        data["logged_out"] = true;
        writeJson(res, rare::http::HttpStatus::OK, 0, "logout success", data, req_id);
    }

    // ==================== 3. 商品目录与缓存接口 ====================
    static void handleProductsCollection(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                                         rare::http::HttpSession::ptr, const std::string& req_id) {
        if (req->getMethod() == rare::http::HttpMethod::GET) {
            std::string category = rare::StringUtil::Trim(req->getParam("category"));
            std::string keyword = rare::StringUtil::Trim(req->getParam("keyword"));
            std::string status = rare::StringUtil::Trim(req->getParam("status", "ACTIVE"));
            std::string sort = rare::StringUtil::Trim(req->getParam("sort", "id_asc"));
            int64_t min_price = req->getParamAs<int64_t>("min_price", -1);
            int64_t max_price = req->getParamAs<int64_t>("max_price", -1);
            int64_t page = std::max<int64_t>(1, req->getParamAs<int64_t>("page", 1));
            int64_t page_size = std::min<int64_t>(50, std::max<int64_t>(1, req->getParamAs<int64_t>("page_size", 10)));

            std::string where = " WHERE 1=1";
            std::vector<std::pair<int, std::string>> str_binds;
            std::vector<std::pair<int, int64_t>> int_binds;
            int bind_idx = 0;

            if (!status.empty() && status != "ALL") {
                where += " AND status = ?";
                str_binds.emplace_back(++bind_idx, status);
            }
            if (!category.empty()) {
                where += " AND category = ?";
                str_binds.emplace_back(++bind_idx, category);
            }
            if (!keyword.empty()) {
                where += " AND (name LIKE ? OR description LIKE ? OR sku LIKE ?)";
                std::string pattern = "%" + keyword + "%";
                str_binds.emplace_back(++bind_idx, pattern);
                str_binds.emplace_back(++bind_idx, pattern);
                str_binds.emplace_back(++bind_idx, pattern);
            }
            if (min_price >= 0) {
                where += " AND price_cents >= ?";
                int_binds.emplace_back(++bind_idx, min_price);
            }
            if (max_price >= 0) {
                where += " AND price_cents <= ?";
                int_binds.emplace_back(++bind_idx, max_price);
            }

            std::string order_by = " ORDER BY id ASC";
            if (sort == "price_asc") {
                order_by = " ORDER BY price_cents ASC, id ASC";
            } else if (sort == "price_desc") {
                order_by = " ORDER BY price_cents DESC, id ASC";
            } else if (sort == "newest") {
                order_by = " ORDER BY created_at DESC, id DESC";
            } else if (sort == "stock_desc") {
                order_by = " ORDER BY stock DESC, id ASC";
            }

            auto db = getDbConn();
            if (!db) {
                writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001, "db unavailable", Json::nullValue,
                          req_id);
                return;
            }

            int64_t total = 0;
            {
                std::string count_sql = "SELECT COUNT(*) FROM products" + where + ";";
                auto stmt = rare::SQLite3Stmt::Create(db, count_sql.c_str());
                for (const auto& b: str_binds) {
                    stmt->bind(b.first, b.second);
                }
                for (const auto& b: int_binds) {
                    stmt->bind(b.first, b.second);
                }
                auto rs = stmt->query();
                if (rs && rs->next()) {
                    total = rs->getInt64(0);
                }
            }

            Json::Value items(Json::arrayValue);
            {
                std::string list_sql =
                        "SELECT id, sku, name, category, description, price_cents, stock, status, created_at, "
                        "updated_at "
                        "FROM products" +
                        where + order_by + " LIMIT ? OFFSET ?;";
                auto stmt = rare::SQLite3Stmt::Create(db, list_sql.c_str());
                for (const auto& b: str_binds) {
                    stmt->bind(b.first, b.second);
                }
                for (const auto& b: int_binds) {
                    stmt->bind(b.first, b.second);
                }
                stmt->bind(bind_idx + 1, page_size);
                stmt->bind(bind_idx + 2, (page - 1) * page_size);
                auto rs = stmt->query();
                while (rs && rs->next()) {
                    items.append(productRowToJson(rs));
                }
            }

            Json::Value data(Json::objectValue);
            data["page"] = static_cast<Json::Int64>(page);
            data["page_size"] = static_cast<Json::Int64>(page_size);
            data["total"] = static_cast<Json::Int64>(total);
            data["items"] = items;
            writeJson(res, rare::http::HttpStatus::OK, 0, "ok", data, req_id);
            return;
        }

        if (req->getMethod() == rare::http::HttpMethod::POST) {
            AuthUser user;
            if (!authenticateRequest(req, user)) {
                writeJson(res, rare::http::HttpStatus::UNAUTHORIZED, 40101, "login required", Json::nullValue, req_id);
                return;
            }
            if (user.role != "admin") {
                writeJson(res, rare::http::HttpStatus::FORBIDDEN, 40301, "admin role required to create products",
                          Json::nullValue, req_id);
                return;
            }
            Json::Value body;
            std::string err;
            if (!parseJsonBody(req, body, err)) {
                writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001, err, Json::nullValue, req_id);
                return;
            }

            std::string sku = rare::StringUtil::Trim(rare::JsonUtil::GetString(body, "sku"));
            std::string name = rare::StringUtil::Trim(rare::JsonUtil::GetString(body, "name"));
            std::string category = rare::StringUtil::Trim(rare::JsonUtil::GetString(body, "category", "general"));
            std::string description = rare::JsonUtil::GetString(body, "description");
            int64_t price_cents = rare::JsonUtil::GetInt64(body, "price_cents", -1);
            int64_t stock = rare::JsonUtil::GetInt64(body, "stock", -1);

            if (sku.empty() || name.empty() || price_cents <= 0 || stock < 0) {
                writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001,
                          "sku, name, positive price_cents and non-negative stock are required", Json::nullValue,
                          req_id);
                return;
            }

            rare::Mutex::Lock wlock(&g_db_write_mutex);
            auto db = getDbConn();
            int64_t now = time(nullptr);
            int rt = db->execStmt(
                    "INSERT INTO products (sku, name, category, description, price_cents, stock, status, "
                    "created_at, updated_at) VALUES (?, ?, ?, ?, ?, ?, 'ACTIVE', ?, ?);",
                    sku, name, category, description, price_cents, stock, now, now);
            if (rt != SQLITE_OK) {
                if (db->getErrno() == SQLITE_CONSTRAINT || db->getErrStr().find("UNIQUE") != std::string::npos) {
                    writeJson(res, rare::http::HttpStatus::CONFLICT, 40901, "sku already exists", Json::nullValue,
                              req_id);
                    return;
                }
                writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001,
                          "insert product failed: " + db->getErrStr(), Json::nullValue, req_id);
                return;
            }

            int64_t pid = db->getLastInsertId();
            auto rs = db->queryStmt(
                    "SELECT id, sku, name, category, description, price_cents, stock, status, created_at, updated_at "
                    "FROM products WHERE id = ?;",
                    pid);
            Json::Value prod = (rs && rs->next()) ? productRowToJson(rs) : Json::Value(Json::objectValue);
            writeJson(res, rare::http::HttpStatus::CREATED, 0, "product created", prod, req_id);
            return;
        }

        writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "allowed: GET, POST", Json::nullValue,
                  req_id);
    }

    static void handleProductById(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                                  rare::http::HttpSession::ptr, const std::string& req_id) {
        static const std::string kPrefix = "/api/v1/products/";
        std::string path = req->getPath();
        if (path.size() <= kPrefix.size() || path.compare(0, kPrefix.size(), kPrefix) != 0) {
            writeJson(res, rare::http::HttpStatus::NOT_FOUND, 40401, "invalid product path", Json::nullValue, req_id);
            return;
        }
        std::string id_str = path.substr(kPrefix.size());
        int64_t pid = 0;
        if (!parsePositiveInt64(id_str, pid)) {
            writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001, "product id must be a positive integer",
                      Json::nullValue, req_id);
            return;
        }

        if (req->getMethod() == rare::http::HttpMethod::GET) {
            Json::Value cached;
            if (g_product_cache.get(pid, cached)) {
                res->setHeader("X-Cache", "HIT");
                writeJson(res, rare::http::HttpStatus::OK, 0, "ok", cached, req_id);
                return;
            }
            res->setHeader("X-Cache", "MISS");
            auto db = getDbConn();
            auto rs = db->queryStmt(
                    "SELECT id, sku, name, category, description, price_cents, stock, status, created_at, updated_at "
                    "FROM products WHERE id = ?;",
                    pid);
            if (!rs || !rs->next()) {
                writeJson(res, rare::http::HttpStatus::NOT_FOUND, 40401, "product not found", Json::nullValue, req_id);
                return;
            }
            Json::Value prod = productRowToJson(rs);
            g_product_cache.put(pid, prod, g_cfg_cache_ttl_ms->getValue());
            writeJson(res, rare::http::HttpStatus::OK, 0, "ok", prod, req_id);
            return;
        }

        if (req->getMethod() == rare::http::HttpMethod::PUT) {
            AuthUser user;
            if (!authenticateRequest(req, user)) {
                writeJson(res, rare::http::HttpStatus::UNAUTHORIZED, 40101, "login required", Json::nullValue, req_id);
                return;
            }
            if (user.role != "admin") {
                writeJson(res, rare::http::HttpStatus::FORBIDDEN, 40301, "admin role required", Json::nullValue,
                          req_id);
                return;
            }
            Json::Value body;
            std::string err;
            if (!parseJsonBody(req, body, err)) {
                writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001, err, Json::nullValue, req_id);
                return;
            }

            rare::Mutex::Lock wlock(&g_db_write_mutex);
            auto db = getDbConn();
            auto rs = db->queryStmt(
                    "SELECT name, category, description, price_cents, stock, status FROM products WHERE id = ?;", pid);
            if (!rs || !rs->next()) {
                writeJson(res, rare::http::HttpStatus::NOT_FOUND, 40401, "product not found", Json::nullValue, req_id);
                return;
            }
            std::string name = body.isMember("name") ? rare::JsonUtil::GetString(body, "name") : rs->getString(0);
            std::string category =
                    body.isMember("category") ? rare::JsonUtil::GetString(body, "category") : rs->getString(1);
            std::string desc =
                    body.isMember("description") ? rare::JsonUtil::GetString(body, "description") : rs->getString(2);
            int64_t price_cents =
                    body.isMember("price_cents") ? rare::JsonUtil::GetInt64(body, "price_cents", -1) : rs->getInt64(3);
            int64_t stock = body.isMember("stock") ? rare::JsonUtil::GetInt64(body, "stock", -1) : rs->getInt64(4);
            std::string status = body.isMember("status") ? rare::JsonUtil::GetString(body, "status") : rs->getString(5);

            if (name.empty() || price_cents <= 0 || stock < 0 || (status != "ACTIVE" && status != "INACTIVE")) {
                writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001, "invalid product update fields",
                          Json::nullValue, req_id);
                return;
            }

            int64_t now = time(nullptr);
            int rt = db->execStmt(
                    "UPDATE products SET name=?, category=?, description=?, price_cents=?, stock=?, status=?, "
                    "updated_at=? WHERE id=?;",
                    name, category, desc, price_cents, stock, status, now, pid);
            if (rt != SQLITE_OK) {
                writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001, "update failed", Json::nullValue,
                          req_id);
                return;
            }

            g_product_cache.invalidate(pid);
            auto rs2 = db->queryStmt(
                    "SELECT id, sku, name, category, description, price_cents, stock, status, created_at, updated_at "
                    "FROM products WHERE id = ?;",
                    pid);
            Json::Value prod = (rs2 && rs2->next()) ? productRowToJson(rs2) : Json::Value(Json::objectValue);
            writeJson(res, rare::http::HttpStatus::OK, 0, "product updated", prod, req_id);
            return;
        }

        if (req->getMethod() == rare::http::HttpMethod::DELETE) {
            AuthUser user;
            if (!authenticateRequest(req, user)) {
                writeJson(res, rare::http::HttpStatus::UNAUTHORIZED, 40101, "login required", Json::nullValue, req_id);
                return;
            }
            if (user.role != "admin") {
                writeJson(res, rare::http::HttpStatus::FORBIDDEN, 40301, "admin role required", Json::nullValue,
                          req_id);
                return;
            }

            rare::Mutex::Lock wlock(&g_db_write_mutex);
            auto db = getDbConn();
            int rt = db->execStmt("DELETE FROM products WHERE id = ?;", pid);
            if (rt != SQLITE_OK) {
                writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001, "delete failed", Json::nullValue,
                          req_id);
                return;
            }
            if (sqlite3_changes(db->getDB()) == 0) {
                writeJson(res, rare::http::HttpStatus::NOT_FOUND, 40401, "product not found", Json::nullValue, req_id);
                return;
            }
            g_product_cache.invalidate(pid);
            Json::Value data(Json::objectValue);
            data["deleted_id"] = static_cast<Json::Int64>(pid);
            writeJson(res, rare::http::HttpStatus::OK, 0, "product deleted", data, req_id);
            return;
        }

        writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "allowed: GET, PUT, DELETE", Json::nullValue,
                  req_id);
    }

    // ==================== 4. 订单与库存事务接口 ====================
    static void handleOrdersCollection(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                                       rare::http::HttpSession::ptr, const std::string& req_id) {
        AuthUser user;
        if (!authenticateRequest(req, user)) {
            writeJson(res, rare::http::HttpStatus::UNAUTHORIZED, 40101, "login required", Json::nullValue, req_id);
            return;
        }

        if (req->getMethod() == rare::http::HttpMethod::GET) {
            std::string status = rare::StringUtil::Trim(req->getParam("status"));
            int64_t page = std::max<int64_t>(1, req->getParamAs<int64_t>("page", 1));
            int64_t page_size = std::min<int64_t>(50, std::max<int64_t>(1, req->getParamAs<int64_t>("page_size", 10)));

            std::string where = " WHERE 1=1";
            std::vector<std::pair<int, int64_t>> int_binds;
            std::vector<std::pair<int, std::string>> str_binds;
            int idx = 0;
            if (user.role != "admin") {
                where += " AND user_id = ?";
                int_binds.emplace_back(++idx, user.user_id);
            }
            if (!status.empty()) {
                where += " AND status = ?";
                str_binds.emplace_back(++idx, status);
            }

            auto db = getDbConn();
            int64_t total = 0;
            {
                std::string csql = "SELECT COUNT(*) FROM orders" + where + ";";
                auto stmt = rare::SQLite3Stmt::Create(db, csql.c_str());
                for (const auto& b: int_binds)
                    stmt->bind(b.first, b.second);
                for (const auto& b: str_binds)
                    stmt->bind(b.first, b.second);
                auto rs = stmt->query();
                if (rs && rs->next())
                    total = rs->getInt64(0);
            }

            Json::Value items(Json::arrayValue);
            {
                std::string lsql = "SELECT order_no FROM orders" + where + " ORDER BY id DESC LIMIT ? OFFSET ?;";
                auto stmt = rare::SQLite3Stmt::Create(db, lsql.c_str());
                for (const auto& b: int_binds)
                    stmt->bind(b.first, b.second);
                for (const auto& b: str_binds)
                    stmt->bind(b.first, b.second);
                stmt->bind(idx + 1, page_size);
                stmt->bind(idx + 2, (page - 1) * page_size);
                auto rs = stmt->query();
                std::vector<std::string> nos;
                while (rs && rs->next()) {
                    nos.push_back(rs->getString(0));
                }
                for (const auto& no: nos) {
                    Json::Value detail;
                    if (loadOrderDetailJson(db, no, detail)) {
                        items.append(detail);
                    }
                }
            }

            Json::Value data(Json::objectValue);
            data["page"] = static_cast<Json::Int64>(page);
            data["page_size"] = static_cast<Json::Int64>(page_size);
            data["total"] = static_cast<Json::Int64>(total);
            data["items"] = items;
            writeJson(res, rare::http::HttpStatus::OK, 0, "ok", data, req_id);
            return;
        }

        if (req->getMethod() == rare::http::HttpMethod::POST) {
            Json::Value body;
            std::string err;
            if (!parseJsonBody(req, body, err)) {
                writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001, err, Json::nullValue, req_id);
                return;
            }
            if (!body.isMember("items") || !body["items"].isArray() || body["items"].empty()) {
                writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001,
                          "items must be a non-empty array of {product_id, quantity}", Json::nullValue, req_id);
                return;
            }

            std::map<int64_t, int64_t> req_qty;
            for (Json::ArrayIndex i = 0; i < body["items"].size(); ++i) {
                const auto& item = body["items"][i];
                if (!item.isObject()) {
                    writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001, "each item must be an object",
                              Json::nullValue, req_id);
                    return;
                }
                int64_t pid = rare::JsonUtil::GetInt64(item, "product_id", 0);
                int64_t qty = rare::JsonUtil::GetInt64(item, "quantity", 0);
                if (pid <= 0 || qty <= 0 || qty > 1000) {
                    writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001,
                              "product_id must be >0 and quantity must be between 1 and 1000", Json::nullValue, req_id);
                    return;
                }
                req_qty[pid] += qty;
            }

            std::string remark = rare::JsonUtil::GetString(body, "remark");
            int64_t timeout_sec = rare::JsonUtil::GetInt64(body, "timeout_sec", g_cfg_order_timeout_sec->getValue());
            timeout_sec = std::min<int64_t>(3600, std::max<int64_t>(5, timeout_sec));
            std::string idem_key = rare::StringUtil::Trim(req->getHeader("Idempotency-Key"));

            rare::Mutex::Lock wlock(&g_db_write_mutex);
            auto db = getDbConn();
            if (!db) {
                writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001, "db unavailable", Json::nullValue,
                          req_id);
                return;
            }

            if (!idem_key.empty()) {
                auto rs = db->queryStmt("SELECT order_no, user_id FROM orders WHERE idempotency_key = ?;", idem_key);
                if (rs && rs->next()) {
                    std::string existing_no = rs->getString(0);
                    int64_t existing_uid = rs->getInt64(1);
                    if (existing_uid != user.user_id && user.role != "admin") {
                        writeJson(res, rare::http::HttpStatus::CONFLICT, 40901,
                                  "idempotency key already used by another user", Json::nullValue, req_id);
                        return;
                    }
                    Json::Value existing;
                    loadOrderDetailJson(db, existing_no, existing);
                    res->setHeader("X-Idempotent-Replay", "true");
                    writeJson(res, rare::http::HttpStatus::OK, 0, "idempotent replay", existing, req_id);
                    return;
                }
            }

            auto trans = db->openTransaction(false);
            if (!trans) {
                writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001, "failed to begin transaction",
                          Json::nullValue, req_id);
                return;
            }

            int64_t now = time(nullptr);
            int64_t total_cents = 0;

            struct LockedItem {
                int64_t product_id;
                std::string sku;
                std::string name;
                int64_t unit_price_cents;
                int64_t quantity;
                int64_t subtotal_cents;
            };
            std::vector<LockedItem> locked_items;

            for (const auto& kv: req_qty) {
                int64_t pid = kv.first;
                int64_t qty = kv.second;
                auto prs =
                        db->queryStmt("SELECT sku, name, price_cents, stock, status FROM products WHERE id = ?;", pid);
                if (!prs || !prs->next()) {
                    trans->rollback();
                    Json::Value err_data(Json::objectValue);
                    err_data["product_id"] = static_cast<Json::Int64>(pid);
                    writeJson(res, rare::http::HttpStatus::NOT_FOUND, 40401,
                              "product not found (transaction rolled back)", err_data, req_id);
                    return;
                }
                std::string sku = prs->getString(0);
                std::string pname = prs->getString(1);
                int64_t unit_price = prs->getInt64(2);
                int64_t cur_stock = prs->getInt64(3);
                std::string pstatus = prs->getString(4);

                if (pstatus != "ACTIVE") {
                    trans->rollback();
                    writeJson(res, rare::http::HttpStatus::CONFLICT, 40901,
                              "product is not active (transaction rolled back)", Json::nullValue, req_id);
                    return;
                }

                int urt = db->execStmt(
                        "UPDATE products SET stock = stock - ?, updated_at = ? "
                        "WHERE id = ? AND status = 'ACTIVE' AND stock >= ?;",
                        qty, now, pid, qty);
                if (urt != SQLITE_OK || sqlite3_changes(db->getDB()) == 0) {
                    trans->rollback();
                    Json::Value err_data(Json::objectValue);
                    err_data["product_id"] = static_cast<Json::Int64>(pid);
                    err_data["product_name"] = pname;
                    err_data["requested"] = static_cast<Json::Int64>(qty);
                    err_data["available_stock"] = static_cast<Json::Int64>(cur_stock);
                    writeJson(res, rare::http::HttpStatus::CONFLICT, 40901,
                              "insufficient stock (transaction rolled back)", err_data, req_id);
                    return;
                }

                int64_t subtotal = unit_price * qty;
                total_cents += subtotal;
                locked_items.push_back(LockedItem{pid, sku, pname, unit_price, qty, subtotal});
            }

            std::string order_no = generateOrderNo();
            int64_t expires_at = now + timeout_sec;

            int ort = SQLITE_OK;
            if (idem_key.empty()) {
                ort = db->execStmt(
                        "INSERT INTO orders (order_no, user_id, username, status, total_cents, idempotency_key, "
                        "pay_channel, remark, created_at, updated_at, expires_at, paid_at) "
                        "VALUES (?, ?, ?, 'PENDING', ?, NULL, '', ?, ?, ?, ?, 0);",
                        order_no, user.user_id, user.username, total_cents, remark, now, now, expires_at);
            } else {
                ort = db->execStmt(
                        "INSERT INTO orders (order_no, user_id, username, status, total_cents, idempotency_key, "
                        "pay_channel, remark, created_at, updated_at, expires_at, paid_at) "
                        "VALUES (?, ?, ?, 'PENDING', ?, ?, '', ?, ?, ?, ?, 0);",
                        order_no, user.user_id, user.username, total_cents, idem_key, remark, now, now, expires_at);
            }
            if (ort != SQLITE_OK) {
                trans->rollback();
                writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001,
                          "insert order failed: " + db->getErrStr(), Json::nullValue, req_id);
                return;
            }
            int64_t order_id = db->getLastInsertId();

            for (const auto& li: locked_items) {
                int irt = db->execStmt(
                        "INSERT INTO order_items (order_id, product_id, sku, product_name, unit_price_cents, "
                        "quantity, subtotal_cents) VALUES (?, ?, ?, ?, ?, ?, ?);",
                        order_id, li.product_id, li.sku, li.name, li.unit_price_cents, li.quantity, li.subtotal_cents);
                if (irt != SQLITE_OK) {
                    trans->rollback();
                    writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001, "insert order item failed",
                              Json::nullValue, req_id);
                    return;
                }
            }

            if (!trans->commit()) {
                trans->rollback();
                writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001, "commit transaction failed",
                          Json::nullValue, req_id);
                return;
            }

            for (const auto& li: locked_items) {
                g_product_cache.invalidate(li.product_id);
            }

            Json::Value detail;
            loadOrderDetailJson(db, order_no, detail);
            writeJson(res, rare::http::HttpStatus::CREATED, 0, "order created", detail, req_id);
            return;
        }

        writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "allowed: GET, POST", Json::nullValue,
                  req_id);
    }

    static void handleOrderSubRoutes(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                                     rare::http::HttpSession::ptr, const std::string& req_id) {
        AuthUser user;
        if (!authenticateRequest(req, user)) {
            writeJson(res, rare::http::HttpStatus::UNAUTHORIZED, 40101, "login required", Json::nullValue, req_id);
            return;
        }

        static const std::string kPrefix = "/api/v1/orders/";
        std::string path = req->getPath();
        std::string rest = path.substr(kPrefix.size());
        std::string order_no;
        std::string action;
        auto slash = rest.find('/');
        if (slash == std::string::npos) {
            order_no = rest;
        } else {
            order_no = rest.substr(0, slash);
            action = rest.substr(slash + 1);
        }

        if (order_no.empty()) {
            writeJson(res, rare::http::HttpStatus::NOT_FOUND, 40401, "order_no is required", Json::nullValue, req_id);
            return;
        }

        if (action.empty()) {
            if (req->getMethod() != rare::http::HttpMethod::GET) {
                writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "use GET", Json::nullValue, req_id);
                return;
            }
            auto db = getDbConn();
            Json::Value detail;
            int64_t owner_id = 0;
            if (!loadOrderDetailJson(db, order_no, detail, &owner_id)) {
                writeJson(res, rare::http::HttpStatus::NOT_FOUND, 40401, "order not found", Json::nullValue, req_id);
                return;
            }
            if (owner_id != user.user_id && user.role != "admin") {
                writeJson(res, rare::http::HttpStatus::FORBIDDEN, 40301, "forbidden: cannot access other user's order",
                          Json::nullValue, req_id);
                return;
            }
            writeJson(res, rare::http::HttpStatus::OK, 0, "ok", detail, req_id);
            return;
        }

        if (action == "pay") {
            if (req->getMethod() != rare::http::HttpMethod::POST) {
                writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "use POST", Json::nullValue, req_id);
                return;
            }
            std::string pay_channel = rare::StringUtil::Trim(req->getParam("pay_channel"));
            if (pay_channel.empty() && !req->getBody().empty()) {
                Json::Value body;
                if (rare::JsonUtil::FromString(body, req->getBody()) && body.isObject()) {
                    pay_channel = rare::StringUtil::Trim(rare::JsonUtil::GetString(body, "pay_channel"));
                }
            }
            if (pay_channel.empty()) {
                pay_channel = "alipay";
            }
            if (pay_channel != "alipay" && pay_channel != "wechat" && pay_channel != "card") {
                writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001,
                          "pay_channel must be one of: alipay, wechat, card", Json::nullValue, req_id);
                return;
            }

            rare::Mutex::Lock wlock(&g_db_write_mutex);
            auto db = getDbConn();
            auto rs = db->queryStmt("SELECT id, user_id, status, expires_at FROM orders WHERE order_no = ?;", order_no);
            if (!rs || !rs->next()) {
                writeJson(res, rare::http::HttpStatus::NOT_FOUND, 40401, "order not found", Json::nullValue, req_id);
                return;
            }
            int64_t owner_id = rs->getInt64(1);
            std::string status = rs->getString(2);
            int64_t expires_at = rs->getInt64(3);

            if (owner_id != user.user_id && user.role != "admin") {
                writeJson(res, rare::http::HttpStatus::FORBIDDEN, 40301, "forbidden: cannot pay other user's order",
                          Json::nullValue, req_id);
                return;
            }
            if (status != "PENDING") {
                writeJson(res, rare::http::HttpStatus::CONFLICT, 40901,
                          "order cannot be paid in current status: " + status, Json::nullValue, req_id);
                return;
            }
            int64_t now = time(nullptr);
            if (expires_at <= now) {
                writeJson(res, rare::http::HttpStatus::CONFLICT, 40901, "order has already expired", Json::nullValue,
                          req_id);
                return;
            }

            int rt = db->execStmt(
                    "UPDATE orders SET status = 'PAID', pay_channel = ?, paid_at = ?, updated_at = ? "
                    "WHERE order_no = ? AND status = 'PENDING';",
                    pay_channel, now, now, order_no);
            if (rt != SQLITE_OK || sqlite3_changes(db->getDB()) == 0) {
                writeJson(res, rare::http::HttpStatus::CONFLICT, 40901, "pay order failed", Json::nullValue, req_id);
                return;
            }

            Json::Value detail;
            loadOrderDetailJson(db, order_no, detail);
            writeJson(res, rare::http::HttpStatus::OK, 0, "order paid", detail, req_id);
            return;
        }

        if (action == "cancel") {
            if (req->getMethod() != rare::http::HttpMethod::POST) {
                writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "use POST", Json::nullValue, req_id);
                return;
            }

            rare::Mutex::Lock wlock(&g_db_write_mutex);
            auto db = getDbConn();
            auto rs = db->queryStmt("SELECT id, user_id, status FROM orders WHERE order_no = ?;", order_no);
            if (!rs || !rs->next()) {
                writeJson(res, rare::http::HttpStatus::NOT_FOUND, 40401, "order not found", Json::nullValue, req_id);
                return;
            }
            int64_t order_id = rs->getInt64(0);
            int64_t owner_id = rs->getInt64(1);
            std::string status = rs->getString(2);

            if (owner_id != user.user_id && user.role != "admin") {
                writeJson(res, rare::http::HttpStatus::FORBIDDEN, 40301, "forbidden: cannot cancel other user's order",
                          Json::nullValue, req_id);
                return;
            }
            if (status != "PENDING") {
                writeJson(res, rare::http::HttpStatus::CONFLICT, 40901,
                          "only PENDING order can be cancelled, current status: " + status, Json::nullValue, req_id);
                return;
            }

            auto trans = db->openTransaction(false);
            if (!trans) {
                writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001, "begin transaction failed",
                          Json::nullValue, req_id);
                return;
            }

            int64_t now = time(nullptr);
            int rt = db->execStmt(
                    "UPDATE orders SET status = 'CANCELLED', updated_at = ? WHERE id = ? AND status = 'PENDING';", now,
                    order_id);
            if (rt != SQLITE_OK || sqlite3_changes(db->getDB()) == 0) {
                trans->rollback();
                writeJson(res, rare::http::HttpStatus::CONFLICT, 40901, "cancel order conflict", Json::nullValue,
                          req_id);
                return;
            }

            auto irs = db->queryStmt("SELECT product_id, quantity FROM order_items WHERE order_id = ?;", order_id);
            std::vector<std::pair<int64_t, int64_t>> restores;
            while (irs && irs->next()) {
                restores.emplace_back(irs->getInt64(0), irs->getInt64(1));
            }
            for (const auto& r: restores) {
                if (db->execStmt("UPDATE products SET stock = stock + ?, updated_at = ? WHERE id = ?;", r.second, now,
                                 r.first) != SQLITE_OK) {
                    trans->rollback();
                    writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001, "restore stock failed",
                              Json::nullValue, req_id);
                    return;
                }
            }

            if (!trans->commit()) {
                trans->rollback();
                writeJson(res, rare::http::HttpStatus::INTERNAL_SERVER_ERROR, 50001, "commit failed", Json::nullValue,
                          req_id);
                return;
            }

            for (const auto& r: restores) {
                g_product_cache.invalidate(r.first);
            }

            Json::Value detail;
            loadOrderDetailJson(db, order_no, detail);
            writeJson(res, rare::http::HttpStatus::OK, 0, "order cancelled and stock restored", detail, req_id);
            return;
        }

        writeJson(res, rare::http::HttpStatus::NOT_FOUND, 40401, "unknown order action: " + action, Json::nullValue,
                  req_id);
    }

    // ==================== 5. 协议特性测试接口（重定向 / 大包回显 / 限流） ====================
    static void handleSkuRedirect(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                                  rare::http::HttpSession::ptr, const std::string& req_id) {
        if (req->getMethod() != rare::http::HttpMethod::GET) {
            writeJson(res, rare::http::HttpStatus::METHOD_NOT_ALLOWED, 40501, "use GET", Json::nullValue, req_id);
            return;
        }
        static const std::string kPrefix = "/go/";
        std::string sku = rare::StringUtil::UrlDecode(req->getPath().substr(kPrefix.size()));
        if (sku.empty()) {
            writeJson(res, rare::http::HttpStatus::BAD_REQUEST, 40001, "sku is required", Json::nullValue, req_id);
            return;
        }

        auto db = getDbConn();
        auto rs = db->queryStmt("SELECT id FROM products WHERE sku = ?;", sku);
        if (!rs || !rs->next()) {
            writeJson(res, rare::http::HttpStatus::NOT_FOUND, 40401, "sku not found: " + sku, Json::nullValue, req_id);
            return;
        }
        int64_t pid = rs->getInt64(0);
        res->setRedirect("/api/v1/products/" + std::to_string(pid));
    }

    static void handleDebugEcho(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                                rare::http::HttpSession::ptr session, const std::string& req_id) {
        Json::Value data(Json::objectValue);
        data["method"] = rare::http::HttpMethodToString(req->getMethod());
        data["path"] = req->getPath();
        data["query"] = req->getQuery();
        data["client"] = session ? session->getRemoteAddressString() : "unknown";
        data["keepalive"] = !req->isClose();

        Json::Value headers(Json::objectValue);
        for (const auto& kv: req->getHeaders()) {
            headers[kv.first] = kv.second;
        }
        data["headers"] = headers;

        req->initParam();
        Json::Value params(Json::objectValue);
        for (const auto& kv: req->getParams()) {
            params[kv.first] = kv.second;
        }
        data["params"] = params;

        Json::Value cookies(Json::objectValue);
        for (const auto& kv: req->getCookies()) {
            cookies[kv.first] = kv.second;
        }
        data["cookies"] = cookies;

        const std::string& body = req->getBody();
        data["body_bytes"] = static_cast<Json::UInt64>(body.size());
        data["body_sha1"] = rare::sha1(body);
        data["body_preview"] =
                body.size() <= 512 ? body : (body.substr(0, 256) + "...[truncated]..." + body.substr(body.size() - 64));
        writeJson(res, rare::http::HttpStatus::OK, 0, "echo", data, req_id);
    }

    static void handleDebugRateLimit(rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                                     rare::http::HttpSession::ptr session, const std::string& req_id) {
        std::string key = rare::StringUtil::Trim(req->getParam("key"));
        if (key.empty()) {
            key = extractClientIp(session);
        }
        uint32_t limit = g_cfg_rl_max_req->getValue();
        uint32_t window = g_cfg_rl_window_sec->getValue();
        auto rl = g_rate_limiter.check(key, limit, window);

        res->setHeader("X-RateLimit-Limit", std::to_string(rl.limit));
        res->setHeader("X-RateLimit-Remaining", std::to_string(rl.remaining));
        res->setHeader("X-RateLimit-Reset", std::to_string(rl.reset_after_sec));

        Json::Value data(Json::objectValue);
        data["key"] = key;
        data["limit"] = rl.limit;
        data["remaining"] = rl.remaining;
        data["window_sec"] = window;
        data["reset_after_sec"] = static_cast<Json::UInt64>(rl.reset_after_sec);

        if (!rl.allowed) {
            res->setHeader("Retry-After", std::to_string(rl.reset_after_sec));
            writeJson(res, rare::http::HttpStatus::TOO_MANY_REQUESTS, 42901, "rate limit exceeded, please retry later",
                      data, req_id);
            return;
        }
        writeJson(res, rare::http::HttpStatus::OK, 0, "allowed", data, req_id);
    }

    static void handleRootIndex(rare::http::HttpRequest::ptr, rare::http::HttpResponse::ptr res,
                                rare::http::HttpSession::ptr, const std::string& req_id) {
        Json::Value data(Json::objectValue);
        data["service"] = "csylar MiniShop API (End-to-End Integration Test Server)";
        data["version"] = "1.0.0";
        data["demo_accounts"]["admin"] = "admin / Admin@123";
        data["demo_accounts"]["customer"] = "alice / Alice@123";

        Json::Value endpoints(Json::arrayValue);
        endpoints.append("GET  /health");
        endpoints.append("GET  /_sys/metrics");
        endpoints.append("GET  /_sys/config?type=json");
        endpoints.append("POST /api/v1/auth/register");
        endpoints.append("POST /api/v1/auth/login");
        endpoints.append("GET  /api/v1/auth/me");
        endpoints.append("POST /api/v1/auth/logout");
        endpoints.append("GET  /api/v1/products?category=&keyword=&min_price=&max_price=&sort=&page=&page_size=");
        endpoints.append("GET  /api/v1/products/{id}");
        endpoints.append("POST /api/v1/products (admin)");
        endpoints.append("PUT  /api/v1/products/{id} (admin)");
        endpoints.append("DELETE /api/v1/products/{id} (admin)");
        endpoints.append("POST /api/v1/orders (auth + Idempotency-Key)");
        endpoints.append("GET  /api/v1/orders (auth)");
        endpoints.append("GET  /api/v1/orders/{order_no} (auth)");
        endpoints.append("POST /api/v1/orders/{order_no}/pay (auth, JSON or x-www-form-urlencoded)");
        endpoints.append("POST /api/v1/orders/{order_no}/cancel (auth)");
        endpoints.append("GET  /go/{sku} (302 redirect)");
        endpoints.append("POST /api/v1/debug/echo (large body / headers / cookies echo)");
        endpoints.append("GET  /api/v1/debug/ratelimit (sliding window 429 demo)");
        data["endpoints"] = endpoints;

        writeJson(res, rare::http::HttpStatus::OK, 0, "welcome to csylar MiniShop", data, req_id);
    }

}// namespace minishop

static void onSignal(int) {
    minishop::g_should_stop.store(true);
}

static void printUsage(const char* prog) {
    std::cout << "Usage: " << prog << " [options]\n"
              << "Options:\n"
              << "  -c <file>     Load YAML config file (default: bin/conf/minishop.yml if found)\n"
              << "  -h <host>     Bind host (default from config: 0.0.0.0)\n"
              << "  -p <port>     Bind port (default from config: 8088)\n"
              << "  -t <threads>  IOManager worker threads (default from config: 4)\n"
              << "  -d <db_path>  SQLite3 database path\n"
              << "  --reset-db    Delete existing SQLite3 db and re-seed demo data on startup\n"
              << "  --help        Show this help\n";
}

int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, onSignal);
    signal(SIGTERM, onSignal);
    srand(static_cast<unsigned int>(time(nullptr)));

    std::string conf_file;
    std::string cli_host;
    int cli_port = -1;
    int cli_threads = -1;
    std::string cli_db_path;
    bool reset_db = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help") {
            printUsage(argv[0]);
            return 0;
        } else if (arg == "--reset-db") {
            reset_db = true;
        } else if (arg == "-c" && i + 1 < argc) {
            conf_file = argv[++i];
        } else if (arg == "-h" && i + 1 < argc) {
            cli_host = argv[++i];
        } else if (arg == "-p" && i + 1 < argc) {
            cli_port = std::atoi(argv[++i]);
        } else if (arg == "-t" && i + 1 < argc) {
            cli_threads = std::atoi(argv[++i]);
        } else if (arg == "-d" && i + 1 < argc) {
            cli_db_path = argv[++i];
        } else {
            std::cerr << "Unknown argument: " << arg << std::endl;
            printUsage(argv[0]);
            return 1;
        }
    }

    if (conf_file.empty()) {
        const char* candidates[] = {
                "./bin/conf/minishop.yml",
                "/home/gs/Documents/chenanqi/csylar/bin/conf/minishop.yml",
        };
        for (const char* c: candidates) {
            if (access(c, R_OK) == 0) {
                conf_file = c;
                break;
            }
        }
    }
    if (!conf_file.empty()) {
        try {
            YAML::Node root = YAML::LoadFile(conf_file);
            rare::Config::LoadFromYaml(root);
            RARE_LOG_INFO(minishop::g_logger) << "Loaded config file: " << conf_file;
        } catch (const std::exception& e) {
            RARE_LOG_WARN(minishop::g_logger) << "Failed to load config file " << conf_file << ": " << e.what();
        }
    }

    if (!cli_host.empty())
        minishop::g_cfg_host->setValue(cli_host);
    if (cli_port > 0)
        minishop::g_cfg_port->setValue(static_cast<uint16_t>(cli_port));
    if (cli_threads > 0)
        minishop::g_cfg_threads->setValue(static_cast<uint32_t>(cli_threads));
    if (!cli_db_path.empty())
        minishop::g_cfg_db_path->setValue(minishop::toAbsPath(cli_db_path));

    if (!minishop::initDatabase(minishop::g_cfg_db_path->getValue(), reset_db)) {
        return 1;
    }

    std::string bind_spec = minishop::g_cfg_host->getValue() + ":" + std::to_string(minishop::g_cfg_port->getValue());
    uint32_t threads = std::max<uint32_t>(1, minishop::g_cfg_threads->getValue());

    rare::IOManager iom(threads, true, "minishop_io");
    rare::http::HttpServer::ptr server;

    iom.schedule([&]() {
        server.reset(new rare::http::HttpServer(minishop::g_cfg_keepalive->getValue(), &iom, &iom, &iom));
        server->setName(minishop::kServerName);
        server->setRecvTimeout(30 * 1000);

        auto addr = rare::Address::LookupAnyIPAddress(bind_spec);
        if (!addr) {
            RARE_LOG_ERROR(minishop::g_logger) << "Failed to resolve bind address: " << bind_spec;
            minishop::g_should_stop.store(true);
            return;
        }
        if (!server->bind(addr)) {
            RARE_LOG_ERROR(minishop::g_logger) << "Failed to bind address: " << *addr;
            minishop::g_should_stop.store(true);
            return;
        }

        auto sd = server->getServletDispatch();
        sd->setDefault(std::make_shared<minishop::JsonNotFoundServlet>());

        sd->addServlet("/", minishop::wrapApi(minishop::handleRootIndex));
        sd->addServlet("/health", minishop::wrapApi(minishop::handleHealth));
        sd->addServlet("/_sys/metrics", minishop::wrapApi(minishop::handleMetrics));
        sd->addServlet("/_sys/config", std::make_shared<rare::http::ConfigServlet>());

        sd->addServlet("/api/v1/auth/register", minishop::wrapApi(minishop::handleRegister));
        sd->addServlet("/api/v1/auth/login", minishop::wrapApi(minishop::handleLogin));
        sd->addServlet("/api/v1/auth/me", minishop::wrapApi(minishop::handleMe));
        sd->addServlet("/api/v1/auth/logout", minishop::wrapApi(minishop::handleLogout));

        sd->addServlet("/api/v1/products", minishop::wrapApi(minishop::handleProductsCollection));
        sd->addGlobServlet("/api/v1/products/*", minishop::wrapApi(minishop::handleProductById));

        sd->addServlet("/api/v1/orders", minishop::wrapApi(minishop::handleOrdersCollection));
        sd->addGlobServlet("/api/v1/orders/*", minishop::wrapApi(minishop::handleOrderSubRoutes));

        sd->addGlobServlet("/go/*", minishop::wrapApi(minishop::handleSkuRedirect));
        sd->addServlet("/api/v1/debug/echo", minishop::wrapApi(minishop::handleDebugEcho));
        sd->addServlet("/api/v1/debug/ratelimit", minishop::wrapApi(minishop::handleDebugRateLimit));

        iom.addTimer(
                5000,
                []() {
                    if (minishop::g_should_stop.load()) {
                        return;
                    }
                    minishop::g_metrics.incTimerTicks();
                    minishop::g_product_cache.cleanupExpired();
                    rare::http::SessionDatMgr::GetInstance()->check(minishop::g_cfg_session_ttl_sec->getValue());
                    minishop::expireOverdueOrders();
                },
                true);

        rare::Timer::ptr stop_timer;
        stop_timer = iom.addTimer(
                500,
                [&server, &stop_timer]() {
                    if (minishop::g_should_stop.load()) {
                        RARE_LOG_INFO(minishop::g_logger) << "Shutdown signal received, stopping MiniShop server...";
                        if (server) {
                            server->stop();
                        }
                        if (stop_timer) {
                            stop_timer->cancel();
                        }
                        _exit(0);
                    }
                },
                true);

        server->start();
        RARE_LOG_INFO(minishop::g_logger) << "=========================================================";
        RARE_LOG_INFO(minishop::g_logger) << "csylar MiniShop HTTP Server started!";
        RARE_LOG_INFO(minishop::g_logger) << "  Listen   : http://" << bind_spec;
        RARE_LOG_INFO(minishop::g_logger) << "  Threads  : " << threads
                                          << "  KeepAlive: " << (minishop::g_cfg_keepalive->getValue() ? "on" : "off");
        RARE_LOG_INFO(minishop::g_logger) << "  Database : " << minishop::g_cfg_db_path->getValue();
        RARE_LOG_INFO(minishop::g_logger) << "  Demo User: admin / Admin@123 | alice / Alice@123";
        RARE_LOG_INFO(minishop::g_logger) << "=========================================================";
    });

    return 0;
}
