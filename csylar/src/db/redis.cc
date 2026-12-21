#include "db/redis.h"

#include <hiredis-vip/hiredis.h>
#include <hiredis-vip/read.h>

#include <atomic>
#include <cstdint>
#include <cstring>

#include "config.h"
#include "logger.h"
#include "util.h"
#include "util/hash_util.h"


namespace rare {

    static auto g_logger = RARE_LOG_NAME("system");
    static rare::ConfigVar<std::map<std::string, std::map<std::string, std::string>>>::ptr g_redis =
            rare::Config::Lookup("redis.config", std::map<std::string, std::map<std::string, std::string>>(),
                                 "redis config");

    static std::string get_value(const std::map<std::string, std::string>& m, const std::string& key,
                                 const std::string& def = "") {
        auto it = m.find(key);
        return it == m.end() ? def : it->second;
    }

    redisReply* RedisReplyClone(redisReply* r) {
        if (!r) {
            return nullptr;
        }
        redisReply* c = (redisReply*)calloc(1, sizeof(*c));
        c->type = r->type;
        switch (r->type) {
        case REDIS_REPLY_INTEGER:
            c->integer = r->integer;
            break;
        case REDIS_REPLY_ARRAY:
            if (r->element != NULL && r->elements > 0) {
                c->element = (redisReply**)calloc(r->elements, sizeof(r));
                c->elements = r->elements;
                for (size_t i = 0; i < r->elements; ++i) {
                    c->element[i] = RedisReplyClone(r->element[i]);
                }
            }
            break;
        case REDIS_REPLY_ERROR:
        case REDIS_REPLY_STATUS:
        case REDIS_REPLY_STRING:
            if (r->str == NULL) {
                c->str = NULL;
            } else {
                c->str = (char*)malloc(r->len + 1);
                memcpy(c->str, r->str, r->len);
                c->str[r->len] = '\0';
            }
            c->len = r->len;
            break;
        }
        return c;
    }


    Redis::Redis() {
        m_type = IRedis::REDIS;
    }

    Redis::Redis(const std::map<std::string, std::string>& conf) {
        m_type = IRedis::REDIS;
        auto tmp = get_value(conf, "host");
        auto pos = tmp.find(":");
        if (pos != std::string::npos) {
            m_host = tmp.substr(0, pos);
            m_port = rare::TypeUtil::Atoi(tmp.substr(pos + 1));
        } else {
            m_host = tmp;
            m_port = rare::TypeUtil::Atoi(get_value(conf, "port"));
        }
        m_passwd = get_value(conf, "passwd");
        m_logEnable = rare::TypeUtil::Atoi(get_value(conf, "log_enable", get_value(conf, "logEnable", "1")));

        tmp = get_value(conf, "timeout_com");
        if (tmp.empty()) {
            tmp = get_value(conf, "timeout");
        }
        uint64_t v = rare::TypeUtil::Atoi(tmp);
        m_cmdTimeout.tv_sec = v / 1000;
        m_cmdTimeout.tv_usec = v % 1000 * 1000;
    }

    bool Redis::reconnect() {
        if (!m_context) {
            return false;
        }
        if (redisReconnect(m_context.get()) != REDIS_OK) {
            return false;
        }
        if (m_cmdTimeout.tv_sec || m_cmdTimeout.tv_usec) {
            setTimeout(m_cmdTimeout.tv_sec * 1000 + m_cmdTimeout.tv_usec / 1000);
        }
        if (!m_passwd.empty()) {
            ReplyPtr r((redisReply*)redisCommand(m_context.get(), "auth %s", m_passwd.c_str()), freeReplyObject);
            if (!r || r->type != REDIS_REPLY_STATUS || !r->str || strcmp(r->str, "OK") != 0) {
                RARE_LOG_ERROR(g_logger) << "reconnect auth error:(" << m_host << ":" << m_port << ", " << m_name
                                         << ")";
                return false;
            }
        }
        return true;
    }

    bool Redis::connect() {
        return connect(m_host, m_port, 50);
    }

    bool Redis::connect(const std::string& ip, int port, uint64_t ms) {
        m_host = ip;
        m_port = port;
        m_connectMs = ms;
        if (m_context) {
            return true;
        }
        timeval tv = {(int)ms / 1000, (int)ms % 1000 * 1000};
        redisContext* c =
                (ms > 0) ? redisConnectWithTimeout(m_host.c_str(), m_port, tv) : redisConnect(m_host.c_str(), m_port);
        if (c && c->err == 0) {
            m_context.reset(c, redisFree);
            if (m_cmdTimeout.tv_sec || m_cmdTimeout.tv_usec) {
                setTimeout(m_cmdTimeout.tv_sec * 1000 + m_cmdTimeout.tv_usec / 1000);
            }

            if (!m_passwd.empty()) {
                ReplyPtr r((redisReply*)redisCommand(c, "auth %s", m_passwd.c_str()), freeReplyObject);
                if (!r) {
                    RARE_LOG_ERROR(g_logger) << "auth error:(" << m_host << ":" << m_port << ", " << m_name << ")";
                    m_context.reset();
                    return false;
                }
                if (r->type != REDIS_REPLY_STATUS) {
                    RARE_LOG_ERROR(g_logger) << "auth reply type error:" << r->type << "(" << m_host << ":" << m_port
                                             << ", " << m_name << ")";
                    m_context.reset();
                    return false;
                }
                if (!r->str) {
                    RARE_LOG_ERROR(g_logger)
                            << "auth reply str error: NULL(" << m_host << ":" << m_port << ", " << m_name << ")";
                    m_context.reset();
                    return false;
                }
                if (strcmp(r->str, "OK") == 0) {
                    return true;
                } else {
                    RARE_LOG_ERROR(g_logger)
                            << "auth error: " << r->str << "(" << m_host << ":" << m_port << ", " << m_name << ")";
                    m_context.reset();
                    return false;
                }
            }
            return true;
        }
        if (c) {
            if (m_logEnable) {
                RARE_LOG_ERROR(g_logger) << "redisConnect error:(" << m_host << ":" << m_port << ", " << m_name << ") "
                                         << c->errstr;
            }
            redisFree(c);
        }
        return false;
    }

    bool Redis::setTimeout(uint64_t ms) {
        m_cmdTimeout.tv_sec = ms / 1000;
        m_cmdTimeout.tv_usec = ms % 1000 * 1000;
        if (m_context) {
            return redisSetTimeout(m_context.get(), m_cmdTimeout) == REDIS_OK;
        }
        return true;
    }

    ReplyPtr Redis::cmd(const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        auto res = cmd(fmt, ap);
        va_end(ap);
        return res;
    }

    ReplyPtr Redis::cmd(const char* fmt, va_list ap) {
        if (!m_context) {
            return nullptr;
        }
        auto r = (redisReply*)redisvCommand(m_context.get(), fmt, ap);
        if (!r) {
            if (m_logEnable) {
                RARE_LOG_ERROR(g_logger) << "redisCommand error: (" << fmt << ")(" << m_host << ":" << m_port << ")("
                                         << m_name << ")";
            }
            return nullptr;
        }
        ReplyPtr rt(r, freeReplyObject);
        if (r->type != REDIS_REPLY_ERROR) {
            return rt;
        }
        if (m_logEnable) {
            RARE_LOG_ERROR(g_logger) << "redisCommand error: (" << fmt << ")(" << m_host << ":" << m_port << ")("
                                     << m_name << "): " << (r->str ? r->str : "");
        }
        return nullptr;
    }

    ReplyPtr Redis::cmd(const std::vector<std::string>& argv) {
        if (!m_context || argv.empty()) {
            return nullptr;
        }
        std::vector<const char*> v;
        std::vector<size_t> l;
        v.reserve(argv.size());
        l.reserve(argv.size());
        for (auto& i: argv) {
            v.push_back(i.c_str());
            l.push_back(i.size());
        }

        auto r = (redisReply*)redisCommandArgv(m_context.get(), argv.size(), &v[0], &l[0]);
        if (!r) {
            if (m_logEnable) {
                RARE_LOG_ERROR(g_logger) << "redisCommandArgv error: (" << m_host << ":" << m_port << ")(" << m_name
                                         << ")";
            }
            return nullptr;
        }
        ReplyPtr rt(r, freeReplyObject);
        if (r->type != REDIS_REPLY_ERROR) {
            return rt;
        }
        if (m_logEnable) {
            RARE_LOG_ERROR(g_logger) << "redisCommandArgv error: (" << m_host << ":" << m_port << ")(" << m_name << ")"
                                     << (r->str ? r->str : "");
        }
        return nullptr;
    }

    int Redis::appendCmd(const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        auto res = appendCmd(fmt, ap);
        va_end(ap);
        return res;
    }

    int Redis::appendCmd(const char* fmt, va_list ap) {
        if (!m_context) {
            return REDIS_ERR;
        }
        return redisvAppendCommand(m_context.get(), fmt, ap);
    }

    int Redis::appendCmd(const std::vector<std::string>& argv) {
        if (!m_context || argv.empty()) {
            return REDIS_ERR;
        }
        std::vector<const char*> v;
        std::vector<size_t> l;
        v.reserve(argv.size());
        l.reserve(argv.size());
        for (auto& i: argv) {
            v.push_back(i.c_str());
            l.push_back(i.size());
        }
        return redisAppendCommandArgv(m_context.get(), argv.size(), &v[0], &l[0]);
    }

    ReplyPtr Redis::getReply() {
        if (!m_context) {
            return nullptr;
        }
        redisReply* r = nullptr;
        if (redisGetReply(m_context.get(), (void**)&r) == REDIS_OK) {
            ReplyPtr rt(r, freeReplyObject);
            return rt;
        }
        if (m_logEnable) {
            RARE_LOG_ERROR(g_logger) << "redisGetReply error: (" << m_host << ":" << m_port << ")(" << m_name << ")";
        }
        return nullptr;
    }

    RedisCluster::RedisCluster() {
        m_type = IRedis::REDIS_CLUSTER;
    }

    RedisCluster::RedisCluster(const std::map<std::string, std::string>& conf) {
        m_type = IRedis::REDIS_CLUSTER;
        m_host = get_value(conf, "host");
        m_passwd = get_value(conf, "passwd");
        m_logEnable = rare::TypeUtil::Atoi(get_value(conf, "log_enable", get_value(conf, "logEnable", "1")));
        auto tmp = get_value(conf, "timeout_com");
        if (tmp.empty()) {
            tmp = get_value(conf, "timeout");
        }
        const uint64_t v = rare::TypeUtil::Atoi(tmp);
        m_cmdTimeout.tv_sec = v / 1000;
        m_cmdTimeout.tv_usec = v % 1000 * 1000;
    }

    bool RedisCluster::reconnect() {
        return m_context != nullptr;
    }

    bool RedisCluster::connect(const std::string& ip, int port, uint64_t ms) {
        if (ip.find(':') == std::string::npos && port > 0) {
            m_host = ip + ":" + std::to_string(port);
        } else {
            m_host = ip;
        }
        m_port = port;
        m_connectMs = ms;
        if (m_context) {
            return true;
        }
        timeval tv = {(int)ms / 1000, (int)ms % 1000 * 1000};
        redisClusterContext* c = (ms > 0) ? redisClusterConnectWithTimeout(m_host.c_str(), tv, 0)
                                          : redisClusterConnect(m_host.c_str(), 0);
        if (c && c->err == 0) {
            m_context.reset(c, redisClusterFree);
            if (m_cmdTimeout.tv_sec || m_cmdTimeout.tv_usec) {
                redisClusterSetOptionTimeout(m_context.get(), m_cmdTimeout);
            }
            if (!m_passwd.empty()) {
                ReplyPtr r((redisReply*)redisClusterCommand(c, "auth %s", m_passwd.c_str()), freeReplyObject);
                if (!r) {
                    RARE_LOG_ERROR(g_logger) << "auth error:(" << m_host << ":" << m_port << ", " << m_name << ")";
                    m_context.reset();
                    return false;
                }
                if (r->type != REDIS_REPLY_STATUS) {
                    RARE_LOG_ERROR(g_logger) << "auth reply type error:" << r->type << "(" << m_host << ":" << m_port
                                             << ", " << m_name << ")";
                    m_context.reset();
                    return false;
                }
                if (!r->str) {
                    RARE_LOG_ERROR(g_logger)
                            << "auth reply str error: NULL(" << m_host << ":" << m_port << ", " << m_name << ")";
                    m_context.reset();
                    return false;
                }
                if (strcmp(r->str, "OK") == 0) {
                    return true;
                } else {
                    RARE_LOG_ERROR(g_logger)
                            << "auth error: " << r->str << "(" << m_host << ":" << m_port << ", " << m_name << ")";
                    m_context.reset();
                    return false;
                }
            }
            return true;
        }
        if (c) {
            if (m_logEnable) {
                RARE_LOG_ERROR(g_logger) << "redisClusterConnect error:(" << m_host << ", " << m_name << ") "
                                         << c->errstr;
            }
            redisClusterFree(c);
        }
        return false;
    }

    bool RedisCluster::connect() {
        return connect(m_host, m_port, 50);
    }

    bool RedisCluster::setTimeout(uint64_t ms) {
        m_cmdTimeout.tv_sec = ms / 1000;
        m_cmdTimeout.tv_usec = ms % 1000 * 1000;
        if (m_context) {
            return redisClusterSetOptionTimeout(m_context.get(), m_cmdTimeout) == REDIS_OK;
        }
        return true;
    }

    ReplyPtr RedisCluster::cmd(const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        auto rt = cmd(fmt, ap);
        va_end(ap);
        return rt;
    }

    ReplyPtr RedisCluster::cmd(const char* fmt, va_list ap) {
        if (!m_context) {
            return nullptr;
        }
        auto r = (redisReply*)redisClustervCommand(m_context.get(), fmt, ap);
        if (!r) {
            if (m_logEnable) {
                RARE_LOG_ERROR(g_logger) << "redisCommand error: (" << fmt << ")(" << m_host << ":" << m_port << ")("
                                         << m_name << ")";
            }
            return nullptr;
        }
        ReplyPtr rt(r, freeReplyObject);
        if (r->type != REDIS_REPLY_ERROR) {
            return rt;
        }
        if (m_logEnable) {
            RARE_LOG_ERROR(g_logger) << "redisCommand error: (" << fmt << ")(" << m_host << ":" << m_port << ")("
                                     << m_name << "): " << (r->str ? r->str : "");
        }
        return nullptr;
    }

    ReplyPtr RedisCluster::cmd(const std::vector<std::string>& argv) {
        if (!m_context || argv.empty()) {
            return nullptr;
        }
        std::vector<const char*> v;
        std::vector<size_t> l;
        v.reserve(argv.size());
        l.reserve(argv.size());
        for (auto& it: argv) {
            v.push_back(it.c_str());
            l.push_back(it.size());
        }
        auto r = (redisReply*)redisClusterCommandArgv(m_context.get(), argv.size(), &v[0], &l[0]);
        if (!r) {
            if (m_logEnable) {
                RARE_LOG_ERROR(g_logger) << "redisCommandArgv error: (" << m_host << ":" << m_port << ")(" << m_name
                                         << ")";
            }
            return nullptr;
        }
        ReplyPtr rt(r, freeReplyObject);
        if (r->type != REDIS_REPLY_ERROR) {
            return rt;
        }
        if (m_logEnable) {
            RARE_LOG_ERROR(g_logger) << "redisCommandArgv error: (" << m_host << ":" << m_port << ")(" << m_name << ")"
                                     << (r->str ? r->str : "");
        }
        return nullptr;
    }

    int RedisCluster::appendCmd(const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        int rt = appendCmd(fmt, ap);
        va_end(ap);
        return rt;
    }

    int RedisCluster::appendCmd(const char* fmt, va_list ap) {
        if (!m_context) {
            return REDIS_ERR;
        }
        return redisClustervAppendCommand(m_context.get(), fmt, ap);
    }

    int RedisCluster::appendCmd(const std::vector<std::string>& argv) {
        if (!m_context || argv.empty()) {
            return REDIS_ERR;
        }
        std::vector<const char*> v;
        std::vector<size_t> l;
        v.reserve(argv.size());
        l.reserve(argv.size());
        for (auto& it: argv) {
            v.push_back(it.c_str());
            l.push_back(it.size());
        }
        return redisClusterAppendCommandArgv(m_context.get(), argv.size(), &v[0], &l[0]);
    }

    ReplyPtr RedisCluster::getReply() {
        if (!m_context) {
            return nullptr;
        }
        redisReply* r = nullptr;
        if (redisClusterGetReply(m_context.get(), (void**)&r) == REDIS_OK) {
            ReplyPtr rt(r, freeReplyObject);
            return rt;
        }
        if (m_logEnable) {
            RARE_LOG_ERROR(g_logger) << "redisGetReply error: (" << m_host << ":" << m_port << ")(" << m_name << ")";
        }
        return nullptr;
    }

    FoxRedis::FoxRedis(rare::FoxThread* thr, const std::map<std::string, std::string>& conf)
        : m_thread(thr),
          m_status(UNCONNECTED),
          m_event(nullptr) {
        m_type = IRedis::FOX_REDIS;
        auto tmp = get_value(conf, "host");
        auto pos = tmp.find(":");
        if (pos != std::string::npos) {
            m_host = tmp.substr(0, pos);
            m_port = rare::TypeUtil::Atoi(tmp.substr(pos + 1));
        } else {
            m_host = tmp;
            m_port = rare::TypeUtil::Atoi(get_value(conf, "port"));
        }
        m_passwd = get_value(conf, "passwd");
        m_ctxCount = 0;
        m_logEnable = rare::TypeUtil::Atoi(get_value(conf, "log_enable", get_value(conf, "logEnable", "1")));
        tmp = get_value(conf, "timeout_com");
        if (tmp.empty()) {
            tmp = get_value(conf, "timeout");
        }
        uint64_t v = rare::TypeUtil::Atoi(tmp);
        m_cmdTimeout.tv_sec = v / 1000;
        m_cmdTimeout.tv_usec = (v % 1000) * 1000;
    }

    FoxRedis::~FoxRedis() {
        if (m_event) {
            evtimer_del(m_event);
            event_free(m_event);
            m_event = nullptr;
        }
    }

    ReplyPtr FoxRedis::cmd(const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        auto rt = cmd(fmt, ap);
        va_end(ap);
        return rt;
    }

    ReplyPtr FoxRedis::cmd(const char* fmt, va_list ap) {
        char* buf = nullptr;
        int len = redisvFormatCommand(&buf, fmt, ap);
        if (len == -1 || !buf) {
            RARE_LOG_ERROR(g_logger) << "redis fmt error: " << fmt;
            return nullptr;
        }
        FCtx fctx;
        fctx.cmd.append(buf, len);
        free(buf);
        fctx.scheduler = rare::Scheduler::GetThis();
        fctx.fiber = rare::Fiber::GetThis();
        if (!fctx.scheduler || !fctx.fiber) {
            RARE_LOG_ERROR(g_logger) << "FoxRedis::cmd must be invoked inside a Scheduler fiber";
            return nullptr;
        }
        m_thread->dispatch([this, capture0 = &fctx] {
            pcmd(capture0);
        });
        rare::Fiber::YieldToHold();
        return fctx.rpy;
    }

    ReplyPtr FoxRedis::cmd(const std::vector<std::string>& argv) {
        if (argv.empty()) {
            return nullptr;
        }
        FCtx fctx;
        do {
            std::vector<const char*> args;
            std::vector<size_t> args_len;
            args.reserve(argv.size());
            args_len.reserve(argv.size());
            for (auto& it: argv) {
                args.push_back(it.c_str());
                args_len.push_back(it.size());
            }
            char* buf = nullptr;
            int len = redisFormatCommandArgv(&buf, argv.size(), &(args[0]), &(args_len[0]));
            if (len == -1 || !buf) {
                RARE_LOG_ERROR(g_logger) << "redis fmt error";
                return nullptr;
            }
            fctx.cmd.append(buf, len);
            free(buf);
        } while (false);

        fctx.scheduler = rare::Scheduler::GetThis();
        fctx.fiber = rare::Fiber::GetThis();
        if (!fctx.scheduler || !fctx.fiber) {
            RARE_LOG_ERROR(g_logger) << "FoxRedis::cmd must be invoked inside a Scheduler fiber";
            return nullptr;
        }
        m_thread->dispatch(std::bind(&FoxRedis::pcmd, this, &fctx));
        rare::Fiber::YieldToHold();
        return fctx.rpy;
    }

    bool FoxRedis::init() {
        if (m_thread == rare::FoxThread::GetThis()) {
            return pinit();
        }
        m_thread->dispatch(std::bind(&FoxRedis::pinit, this));
        return true;
    }

    void FoxRedis::OnAuthCb(redisAsyncContext* c, void* rp, void* priv) {
        FoxRedis* fr = static_cast<FoxRedis*>(priv);
        redisReply* r = static_cast<redisReply*>(rp);
        if (!r) {
            RARE_LOG_ERROR(g_logger) << "auth error:(" << fr->m_host << ":" << fr->m_port << ", " << fr->m_name << ")";
            return;
        }
        if (r->type != REDIS_REPLY_STATUS) {
            RARE_LOG_ERROR(g_logger) << "auth reply type error:" << r->type << " (" << (r->str ? r->str : "") << ")("
                                     << fr->m_host << ":" << fr->m_port << ", " << fr->m_name << ")";
            return;
        }
        if (!r->str) {
            RARE_LOG_ERROR(g_logger) << "auth reply str error: NULL(" << fr->m_host << ":" << fr->m_port << ", "
                                     << fr->m_name << ")";
            return;
        }
        if (strcmp(r->str, "OK") == 0) {
            RARE_LOG_INFO(g_logger) << "auth ok: " << r->str << "(" << fr->m_host << ":" << fr->m_port << ", "
                                    << fr->m_name << ")";
        } else {
            RARE_LOG_ERROR(g_logger) << "auth error: " << r->str << "(" << fr->m_host << ":" << fr->m_port << ", "
                                     << fr->m_name << ")";
        }
    }

    FoxRedis::Ctx::Ctx(FoxRedis* rds) : ev(nullptr), timeout(false), rds(rds), thread(nullptr) {
        rds->m_ctxCount.fetch_add(1, std::memory_order_relaxed);
    }

    FoxRedis::Ctx::~Ctx() {
        RARE_ASSERT(thread == rare::FoxThread::GetThis());
        rds->m_ctxCount.fetch_sub(1, std::memory_order_relaxed);
        if (ev) {
            evtimer_del(ev);
            event_free(ev);
            ev = nullptr;
        }
    }

    bool FoxRedis::Ctx::init() {
        if (rds->m_cmdTimeout.tv_sec > 0 || rds->m_cmdTimeout.tv_usec > 0) {
            ev = evtimer_new(rds->m_thread->getBase(), EventCb, this);
            evtimer_add(ev, &rds->m_cmdTimeout);
        }
        return true;
    }

    void FoxRedis::Ctx::cancelEvent() {
        if (ev && thread == rare::FoxThread::GetThis()) {
            evtimer_del(ev);
            event_free(ev);
            ev = nullptr;
        }
    }

    void FoxRedis::Ctx::EventCb(int fd, short event, void* d) {
        Ctx* ctx = static_cast<Ctx*>(d);
        if (!ctx || !ctx->ev) {
            return;
        }
        ctx->timeout = true;
        if (ctx->rds->m_logEnable) {
            ctx->cmd = rare::replace(ctx->cmd, "\r\n", "\\r\\n");
            RARE_LOG_INFO(g_logger) << "redis cmd: '" << ctx->cmd << "' reach timeout "
                                    << (ctx->rds->m_cmdTimeout.tv_sec * 1000 + ctx->rds->m_cmdTimeout.tv_usec / 1000)
                                    << "ms";
        }
        if (ctx->fctx && ctx->fctx->fiber) {
            ctx->fctx->scheduler->schedule(&ctx->fctx->fiber);
            ctx->fctx = nullptr;
        }
        ctx->cancelEvent();
    }

    void FoxRedis::pcmd(FCtx* fctx) {
        if (m_status == UNCONNECTED || !m_context) {
            RARE_LOG_INFO(g_logger) << "redis (" << m_host << ":" << m_port << ") unconnected " << fctx->cmd;
            init();
            if (fctx->fiber) {
                fctx->scheduler->schedule(&fctx->fiber);
            }
            return;
        }
        Ctx* ctx(new Ctx(this));
        ctx->thread = m_thread;
        ctx->fctx = fctx;
        ctx->cmd = fctx->cmd;
        ctx->init();

        if (ctx->cmd.empty() ||
            redisAsyncFormattedCommand(m_context.get(), CmdCb, ctx, ctx->cmd.c_str(), ctx->cmd.size()) != REDIS_OK) {
            if (fctx->fiber) {
                fctx->scheduler->schedule(&fctx->fiber);
            }
            delete ctx;
        }
    }

    bool FoxRedis::pinit() {
        if (m_status != UNCONNECTED) {
            return true;
        }
        auto ctx = redisAsyncConnect(m_host.c_str(), m_port);
        if (!ctx) {
            RARE_LOG_ERROR(g_logger) << "redisAsyncConnect (" << m_host << ":" << m_port << ") null";
            return false;
        }
        if (ctx->err) {
            RARE_LOG_ERROR(g_logger) << "Error:(" << ctx->err << ")" << ctx->errstr;
            redisAsyncFree(ctx);
            return false;
        }
        ctx->data = this;
        redisLibeventAttach(ctx, m_thread->getBase());
        redisAsyncSetConnectCallback(ctx, ConnectCb);
        redisAsyncSetDisconnectCallback(ctx, DisconnectCb);
        m_status = CONNECTING;
        m_context.reset(ctx, rare::nop<redisAsyncContext>);

        if (!m_passwd.empty()) {
            int rt = redisAsyncCommand(ctx, FoxRedis::OnAuthCb, this, "auth %s", m_passwd.c_str());
            if (rt != REDIS_OK) {
                RARE_LOG_ERROR(g_logger) << "FoxRedis Auth fail: " << rt;
            }
        }

        if (m_event == nullptr) {
            m_event = event_new(m_thread->getBase(), -1, EV_TIMEOUT | EV_PERSIST, TimeCb, this);
            struct timeval tv = {120, 0};
            evtimer_add(m_event, &tv);
        }
        TimeCb(0, 0, this);
        return true;
    }

    struct Res {
        redisAsyncContext* ctx;
        struct event* ev;
    };

    void FoxRedis::delayDelete(redisAsyncContext* c) {
    }

    void FoxRedis::ConnectCb(const redisAsyncContext* c, int status) {
        FoxRedis* ar = static_cast<FoxRedis*>(c->data);
        if (!status) {
            RARE_LOG_INFO(g_logger) << "FoxRedis::ConnectCb " << c->c.tcp.host << ":" << c->c.tcp.port << " success";
            ar->m_status = CONNECTED;
        } else {
            RARE_LOG_ERROR(g_logger) << "FoxRedis::ConnectCb " << c->c.tcp.host << ":" << c->c.tcp.port
                                     << " fail, error:" << c->errstr;
            ar->m_status = UNCONNECTED;
            ar->m_context.reset();
        }
    }

    void FoxRedis::DisconnectCb(const redisAsyncContext* c, int status) {
        RARE_LOG_INFO(g_logger) << "FoxRedis::DisconnectCb " << c->c.tcp.host << ":" << c->c.tcp.port
                                << " status:" << status;
        FoxRedis* ar = static_cast<FoxRedis*>(c->data);
        ar->m_status = UNCONNECTED;
        ar->m_context.reset();
    }

    void FoxRedis::CmdCb(redisAsyncContext* ac, void* r, void* privdata) {
        Ctx* ctx = static_cast<Ctx*>(privdata);
        if (!ctx) {
            return;
        }
        if (ctx->timeout) {
            delete ctx;
            return;
        }

        auto m_logEnable = ctx->rds->m_logEnable;
        redisReply* reply = (redisReply*)(r);
        if (ac->err) {
            if (m_logEnable) {
                ctx->cmd = rare::replace(ctx->cmd, "\r\n", "\\r\\n");
                RARE_LOG_ERROR(g_logger) << "redis cmd: '" << ctx->cmd << "' (" << ac->err << ") " << ac->errstr;
            }
            if (ctx->fctx && ctx->fctx->fiber) {
                ctx->fctx->scheduler->schedule(&ctx->fctx->fiber);
            }
        } else if (!reply) {
            if (m_logEnable) {
                ctx->cmd = rare::replace(ctx->cmd, "\r\n", "\\r\\n");
                RARE_LOG_ERROR(g_logger) << "redis cmd: '" << ctx->cmd << "' reply: NULL";
            }
            if (ctx->fctx && ctx->fctx->fiber) {
                ctx->fctx->scheduler->schedule(&ctx->fctx->fiber);
            }
        } else if (reply->type == REDIS_REPLY_ERROR) {
            if (m_logEnable) {
                ctx->cmd = rare::replace(ctx->cmd, "\r\n", "\\r\\n");
                RARE_LOG_ERROR(g_logger) << "redis cmd: '" << ctx->cmd << "' reply: " << (reply->str ? reply->str : "");
            }
            if (ctx->fctx && ctx->fctx->fiber) {
                ctx->fctx->scheduler->schedule(&ctx->fctx->fiber);
            }
        } else {
            if (ctx->fctx && ctx->fctx->fiber) {
                ctx->fctx->rpy.reset(RedisReplyClone(reply), freeReplyObject);
                ctx->fctx->scheduler->schedule(&ctx->fctx->fiber);
            }
        }
        ctx->cancelEvent();
        delete ctx;
    }

    void FoxRedis::TimeCb(int fd, short event, void* d) {
        FoxRedis* ar = static_cast<FoxRedis*>(d);
        if (ar->m_context && ar->m_status != UNCONNECTED) {
            redisAsyncCommand(ar->m_context.get(), CmdCb, nullptr, "ping");
        }
    }

    FoxRedisCluster::FoxRedisCluster(rare::FoxThread* thr, const std::map<std::string, std::string>& conf)
        : m_thread(thr),
          m_status(UNCONNECTED),
          m_event(nullptr) {
        m_ctxCount.store(0, std::memory_order_relaxed);

        m_type = IRedis::FOX_REDIS_CLUSTER;
        m_host = get_value(conf, "host");
        m_passwd = get_value(conf, "passwd");
        m_logEnable = rare::TypeUtil::Atoi(get_value(conf, "log_enable", get_value(conf, "logEnable", "1")));
        auto tmp = get_value(conf, "timeout_com");
        if (tmp.empty()) {
            tmp = get_value(conf, "timeout");
        }
        uint64_t v = rare::TypeUtil::Atoi(tmp);

        m_cmdTimeout.tv_sec = v / 1000;
        m_cmdTimeout.tv_usec = v % 1000 * 1000;
    }

    void FoxRedisCluster::OnAuthCb(redisClusterAsyncContext* c, void* rp, void* priv) {
        FoxRedisCluster* fr = (FoxRedisCluster*)priv;
        redisReply* r = (redisReply*)rp;
        if (!r) {
            RARE_LOG_ERROR(g_logger) << "auth error:(" << fr->m_host << ", " << fr->m_name << ")";
            return;
        }
        if (r->type != REDIS_REPLY_STATUS) {
            RARE_LOG_ERROR(g_logger) << "auth reply type error:" << r->type << "(" << fr->m_host << ", " << fr->m_name
                                     << ")";
            return;
        }
        if (!r->str) {
            RARE_LOG_ERROR(g_logger) << "auth reply str error: NULL(" << fr->m_host << ", " << fr->m_name << ")";
            return;
        }
        if (strcmp(r->str, "OK") == 0) {
            RARE_LOG_INFO(g_logger) << "auth ok: " << r->str << "(" << fr->m_host << ", " << fr->m_name << ")";
        } else {
            RARE_LOG_ERROR(g_logger) << "auth error: " << r->str << "(" << fr->m_host << ", " << fr->m_name << ")";
        }
    }

    void FoxRedisCluster::ConnectCb(const redisAsyncContext* c, int status) {
        // Note: in hiredis-vip cluster mode, c->data points to cluster_node*, NOT FoxRedisCluster*.
        if (!status) {
            RARE_LOG_INFO(g_logger) << "FoxRedisCluster::ConnectCb " << c->c.tcp.host << ":" << c->c.tcp.port
                                    << " success";
        } else {
            RARE_LOG_ERROR(g_logger) << "FoxRedisCluster::ConnectCb " << c->c.tcp.host << ":" << c->c.tcp.port
                                     << " fail, error:" << c->errstr;
        }
    }

    void FoxRedisCluster::DisconnectCb(const redisAsyncContext* c, int status) {
        RARE_LOG_INFO(g_logger) << "FoxRedisCluster::DisconnectCb " << c->c.tcp.host << ":" << c->c.tcp.port
                                << " status:" << status;
    }

    void FoxRedisCluster::CmdCb(redisClusterAsyncContext* ac, void* r, void* privdata) {
        Ctx* ctx = static_cast<Ctx*>(privdata);
        if (!ctx) {
            return;
        }
        if (ctx->timeout) {
            delete ctx;
            return;
        }
        auto m_logEnable = ctx->rds->m_logEnable;
        redisReply* reply = (redisReply*)r;
        if (ac->err) {
            if (m_logEnable) {
                ctx->cmd = rare::replace(ctx->cmd, "\r\n", "\\r\\n");
                RARE_LOG_ERROR(g_logger) << "redis cmd: '" << ctx->cmd << "' (" << ac->err << ") " << ac->errstr;
            }
            if (ctx->fctx && ctx->fctx->fiber) {
                ctx->fctx->scheduler->schedule(&ctx->fctx->fiber);
            }
        } else if (!reply) {
            if (m_logEnable) {
                ctx->cmd = rare::replace(ctx->cmd, "\r\n", "\\r\\n");
                RARE_LOG_ERROR(g_logger) << "redis cmd: '" << ctx->cmd << "' reply: NULL";
            }
            if (ctx->fctx && ctx->fctx->fiber) {
                ctx->fctx->scheduler->schedule(&ctx->fctx->fiber);
            }
        } else if (reply->type == REDIS_REPLY_ERROR) {
            if (m_logEnable) {
                ctx->cmd = rare::replace(ctx->cmd, "\r\n", "\\r\\n");
                RARE_LOG_ERROR(g_logger) << "redis cmd: '" << ctx->cmd << "' reply: " << (reply->str ? reply->str : "");
            }
            if (ctx->fctx && ctx->fctx->fiber) {
                ctx->fctx->scheduler->schedule(&ctx->fctx->fiber);
            }
        } else {
            if (ctx->fctx && ctx->fctx->fiber) {
                ctx->fctx->rpy.reset(RedisReplyClone(reply), freeReplyObject);
                ctx->fctx->scheduler->schedule(&ctx->fctx->fiber);
            }
        }
        ctx->cancelEvent();
        delete ctx;
    }

    void FoxRedisCluster::TimeCb(int fd, short event, void* d) {
    }

    bool FoxRedisCluster::init() {
        if (m_thread == rare::FoxThread::GetThis()) {
            return pinit();
        } else {
            m_thread->dispatch(std::bind(&FoxRedisCluster::pinit, this));
        }
        return true;
    }

    void FoxRedisCluster::delayDelete(redisAsyncContext* c) {
    }

    bool FoxRedisCluster::pinit() {
        if (m_status != UNCONNECTED) {
            return true;
        }
        RARE_LOG_INFO(g_logger) << "FoxRedisCluster pinit:" << m_host;
        auto ctx = redisClusterAsyncConnect(m_host.c_str(), 0);
        if (!ctx) {
            RARE_LOG_ERROR(g_logger) << "redisClusterAsyncConnect (" << m_host << ") null";
            return false;
        }
        if (ctx->err) {
            RARE_LOG_ERROR(g_logger) << "Error:(" << ctx->err << ")" << ctx->errstr << " passwd=" << m_passwd;
            redisClusterAsyncFree(ctx);
            return false;
        }
        ctx->data = this;
        redisClusterLibeventAttach(ctx, m_thread->getBase());
        redisClusterAsyncSetConnectCallback(ctx, ConnectCb);
        redisClusterAsyncSetDisconnectCallback(ctx, DisconnectCb);
        m_status = CONNECTED;
        m_context.reset(ctx, rare::nop<redisClusterAsyncContext>);
        if (m_event == nullptr) {
            m_event = event_new(m_thread->getBase(), -1, EV_TIMEOUT | EV_PERSIST, TimeCb, this);
            struct timeval tv = {120, 0};
            evtimer_add(m_event, &tv);
            TimeCb(0, 0, this);
        }
        return true;
    }

    ReplyPtr FoxRedisCluster::cmd(const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        auto r = cmd(fmt, ap);
        va_end(ap);
        return r;
    }

    ReplyPtr FoxRedisCluster::cmd(const char* fmt, va_list ap) {
        char* buf = nullptr;
        int len = redisvFormatCommand(&buf, fmt, ap);
        if (len == -1 || !buf) {
            RARE_LOG_ERROR(g_logger) << "redis fmt error: " << fmt;
            return nullptr;
        }
        FCtx fctx;
        fctx.cmd.append(buf, len);
        free(buf);
        fctx.scheduler = rare::Scheduler::GetThis();
        fctx.fiber = rare::Fiber::GetThis();
        if (!fctx.scheduler || !fctx.fiber) {
            RARE_LOG_ERROR(g_logger) << "FoxRedisCluster::cmd must be invoked inside a Scheduler fiber";
            return nullptr;
        }

        m_thread->dispatch(std::bind(&FoxRedisCluster::pcmd, this, &fctx));
        rare::Fiber::YieldToHold();
        return fctx.rpy;
    }

    ReplyPtr FoxRedisCluster::cmd(const std::vector<std::string>& argv) {
        if (argv.empty()) {
            return nullptr;
        }
        FCtx fctx;
        do {
            std::vector<const char*> args;
            std::vector<size_t> args_len;
            args.reserve(argv.size());
            args_len.reserve(argv.size());
            for (auto& i: argv) {
                args.push_back(i.c_str());
                args_len.push_back(i.size());
            }
            char* buf = nullptr;
            int len = redisFormatCommandArgv(&buf, argv.size(), &(args[0]), &(args_len[0]));
            if (len == -1 || !buf) {
                RARE_LOG_ERROR(g_logger) << "redis fmt error";
                return nullptr;
            }
            fctx.cmd.append(buf, len);
            free(buf);
        } while (0);

        fctx.scheduler = rare::Scheduler::GetThis();
        fctx.fiber = rare::Fiber::GetThis();
        if (!fctx.scheduler || !fctx.fiber) {
            RARE_LOG_ERROR(g_logger) << "FoxRedisCluster::cmd must be invoked inside a Scheduler fiber";
            return nullptr;
        }

        m_thread->dispatch(std::bind(&FoxRedisCluster::pcmd, this, &fctx));
        rare::Fiber::YieldToHold();
        return fctx.rpy;
    }

    void FoxRedisCluster::pcmd(FCtx* fctx) {
        if (m_status != CONNECTED || !m_context) {
            RARE_LOG_INFO(g_logger) << "redis (" << m_host << ") unconnected " << fctx->cmd;
            init();
            if (fctx->fiber) {
                fctx->scheduler->schedule(&fctx->fiber);
            }
            return;
        }
        Ctx* ctx(new Ctx(this));
        ctx->thread = m_thread;
        ctx->fctx = fctx;
        ctx->cmd = fctx->cmd;
        ctx->init();
        if (ctx->cmd.empty() ||
            redisClusterAsyncFormattedCommand(m_context.get(), CmdCb, ctx, &ctx->cmd[0], ctx->cmd.size()) != REDIS_OK) {
            if (fctx->fiber) {
                fctx->scheduler->schedule(&fctx->fiber);
            }
            delete ctx;
        }
    }

    FoxRedisCluster::~FoxRedisCluster() {
        if (m_event) {
            evtimer_del(m_event);
            event_free(m_event);
            m_event = nullptr;
        }
    }

    FoxRedisCluster::Ctx::Ctx(FoxRedisCluster* r)
        : ev(nullptr),
          timeout(false),
          rds(r),
          fctx(nullptr),
          thread(nullptr) {
        rds->m_ctxCount.fetch_add(1, std::memory_order_relaxed);
    }

    FoxRedisCluster::Ctx::~Ctx() {
        RARE_ASSERT(thread == rare::FoxThread::GetThis());
        rds->m_ctxCount.fetch_sub(1, std::memory_order_relaxed);

        if (ev) {
            evtimer_del(ev);
            event_free(ev);
            ev = nullptr;
        }
    }

    void FoxRedisCluster::Ctx::cancelEvent() {
        if (ev && thread == rare::FoxThread::GetThis()) {
            evtimer_del(ev);
            event_free(ev);
            ev = nullptr;
        }
    }

    bool FoxRedisCluster::Ctx::init() {
        RARE_ASSERT(thread == rare::FoxThread::GetThis());
        if (rds->m_cmdTimeout.tv_sec > 0 || rds->m_cmdTimeout.tv_usec > 0) {
            ev = evtimer_new(rds->m_thread->getBase(), EventCb, this);
            evtimer_add(ev, &rds->m_cmdTimeout);
        }
        return true;
    }

    void FoxRedisCluster::Ctx::EventCb(int fd, short event, void* d) {
        Ctx* ctx = static_cast<Ctx*>(d);
        if (!ctx || !ctx->ev) {
            return;
        }
        ctx->timeout = true;
        if (ctx->rds->m_logEnable) {
            ctx->cmd = rare::replace(ctx->cmd, "\r\n", "\\r\\n");
            RARE_LOG_INFO(g_logger) << "redis cmd: '" << ctx->cmd << "' reach timeout "
                                    << (ctx->rds->m_cmdTimeout.tv_sec * 1000 + ctx->rds->m_cmdTimeout.tv_usec / 1000)
                                    << "ms";
        }
        ctx->cancelEvent();
        if (ctx->fctx && ctx->fctx->fiber) {
            ctx->fctx->scheduler->schedule(&ctx->fctx->fiber);
            ctx->fctx = nullptr;
        }
    }

    IRedis::ptr RedisManager::get(const std::string& name) {
        rare::RWMutex::WriteLock lock(&m_mutex);
        auto it = m_datas.find(name);
        if (it == m_datas.end()) {
            return nullptr;
        }
        if (it->second.empty()) {
            return nullptr;
        }
        auto r = it->second.front();
        it->second.pop_front();
        if (r->getType() == IRedis::FOX_REDIS || r->getType() == IRedis::FOX_REDIS_CLUSTER) {
            it->second.push_back(r);
            return std::shared_ptr<IRedis>(r, rare::nop<IRedis>);
        }
        lock.unlock();
        auto rr = dynamic_cast<ISyncRedis*>(r);
        if ((time(0) - rr->getLastActiveTime()) > 30) {
            if (!rr->cmd("ping")) {
                if (!rr->reconnect()) {
                    rare::RWMutex::WriteLock lock(&m_mutex);
                    m_datas[name].push_back(r);
                    return nullptr;
                }
            }
        }
        rr->setLastActiveTime(time(0));
        return std::shared_ptr<IRedis>(r, std::bind(&RedisManager::freeRedis, this, std::placeholders::_1));
    }

    void RedisManager::freeRedis(IRedis* r) {
        rare::RWMutex::WriteLock lock(&m_mutex);
        m_datas[r->getName()].push_back(r);
    }

    RedisManager::RedisManager() {
        init();
    }

    void RedisManager::init() {
        m_config = g_redis->getValue();
        // 跨线程同步信号
        std::atomic<size_t> done{0};
        size_t total = 0;
        for (auto& i: m_config) {
            auto type = get_value(i.second, "type");
            auto pool = rare::TypeUtil::Atoi(get_value(i.second, "pool"));
            auto passwd = get_value(i.second, "passwd");
            total += pool;
            for (int n = 0; n < pool; ++n) {
                if (type == "redis") {
                    rare::Redis* rds(new rare::Redis(i.second));
                    rds->connect();
                    rds->setLastActiveTime(time(0));
                    rds->setName(i.first);
                    rare::RWMutex::WriteLock lock(&m_mutex);
                    m_datas[i.first].push_back(rds);
                    done.fetch_add(1, std::memory_order_release);
                } else if (type == "redis_cluster") {
                    rare::RedisCluster* rds(new rare::RedisCluster(i.second));
                    rds->connect();
                    rds->setLastActiveTime(time(0));
                    rds->setName(i.first);
                    rare::RWMutex::WriteLock lock(&m_mutex);
                    m_datas[i.first].push_back(rds);
                    done.fetch_add(1, std::memory_order_release);
                } else if (type == "fox_redis") {
                    auto conf = i.second;
                    auto name = i.first;
                    rare::FoxThreadMgr::GetInstance()->dispatch("redis", [this, conf, name, &done]() {
                        rare::FoxRedis* rds(new rare::FoxRedis(rare::FoxThread::GetThis(), conf));
                        rds->init();
                        rds->setName(name);

                        rare::RWMutex::WriteLock lock(&m_mutex);
                        m_datas[name].push_back(rds);
                        done.fetch_add(1, std::memory_order_release);
                    });
                } else if (type == "fox_redis_cluster") {
                    auto conf = i.second;
                    auto name = i.first;
                    rare::FoxThreadMgr::GetInstance()->dispatch("redis", [this, conf, name, &done]() {
                        rare::FoxRedisCluster* rds(new rare::FoxRedisCluster(rare::FoxThread::GetThis(), conf));
                        rds->init();
                        rds->setName(name);

                        rare::RWMutex::WriteLock lock(&m_mutex);
                        m_datas[name].push_back(rds);
                        done.fetch_add(1, std::memory_order_release);
                    });
                } else {
                    done.fetch_add(1, std::memory_order_release);
                }
            }
        }

        while (done.load(std::memory_order_acquire) != total) {
            usleep(5000);
        }
    }

    std::ostream& RedisManager::dump(std::ostream& os) {
        os << "[RedisManager total=" << m_config.size() << "]" << std::endl;
        for (auto& i: m_config) {
            os << "    " << i.first << " :[";
            for (auto& n: i.second) {
                os << "{" << n.first << ":" << n.second << "}";
            }
            os << "]" << std::endl;
        }
        return os;
    }

    ReplyPtr RedisUtil::Cmd(const std::string& name, const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        ReplyPtr rt = Cmd(name, fmt, ap);
        va_end(ap);
        return rt;
    }

    ReplyPtr RedisUtil::Cmd(const std::string& name, const char* fmt, va_list ap) {
        auto rds = RedisMgr::GetInstance()->get(name);
        if (!rds) {
            return nullptr;
        }
        return rds->cmd(fmt, ap);
    }

    ReplyPtr RedisUtil::Cmd(const std::string& name, const std::vector<std::string>& args) {
        auto rds = RedisMgr::GetInstance()->get(name);
        if (!rds) {
            return nullptr;
        }
        return rds->cmd(args);
    }


    ReplyPtr RedisUtil::TryCmd(const std::string& name, uint32_t count, const char* fmt, ...) {
        for (uint32_t i = 0; i < count; ++i) {
            va_list ap;
            va_start(ap, fmt);
            ReplyPtr rt = Cmd(name, fmt, ap);
            va_end(ap);

            if (rt) {
                return rt;
            }
        }
        return nullptr;
    }

    ReplyPtr RedisUtil::TryCmd(const std::string& name, uint32_t count, const std::vector<std::string>& args) {
        for (uint32_t i = 0; i < count; ++i) {
            ReplyPtr rt = Cmd(name, args);
            if (rt) {
                return rt;
            }
        }
        return nullptr;
    }

}// namespace rare
