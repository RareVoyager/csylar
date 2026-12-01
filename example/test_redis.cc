/*************************************************
 * File: test_redis.cc
 * Description: Comprehensive Unit & Integration tests for csylar Redis module
 *              (Redis, RedisCluster, FoxRedis, FoxRedisCluster, RedisManager, RedisUtil)
 * Usage:
 *   1. Self-contained automated test suite (default, CTest):
 *      ./test_redis
 *   2. Real standalone Redis server test:
 *      ./test_redis --real <host:port> [passwd]
 *   3. Real Redis Cluster test:
 *      ./test_redis --real-cluster <host1:port1,host2:port2,...> [passwd]
 *************************************************/
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <future>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "config.h"
#include "db/fox_thread.h"
#include "db/redis.h"
#include "iomanager.h"
#include "logger.h"
#include "macro.h"

static rare::Logger::ptr g_logger = RARE_LOG_ROOT();

namespace {

    // -------------------------------------------------------------------------
    // 标准 Redis CRC16 (XMODEM) 哈希槽计算（支持 {...} Hash Tag），用于校验集群分片路由
    // -------------------------------------------------------------------------
    uint16_t crc16_xmodem(const char* buf, size_t len) {
        uint16_t crc = 0;
        for (size_t i = 0; i < len; ++i) {
            crc ^= static_cast<uint16_t>(static_cast<uint8_t>(buf[i])) << 8;
            for (int bit = 0; bit < 8; ++bit) {
                if (crc & 0x8000) {
                    crc = static_cast<uint16_t>((crc << 1) ^ 0x1021);
                } else {
                    crc = static_cast<uint16_t>(crc << 1);
                }
            }
        }
        return crc;
    }

    uint16_t redis_hash_slot(const std::string& key) {
        size_t s = key.find('{');
        if (s != std::string::npos) {
            size_t e = key.find('}', s + 1);
            if (e != std::string::npos && e != s + 1) {
                return crc16_xmodem(key.data() + s + 1, e - s - 1) & 0x3FFF;
            }
        }
        return crc16_xmodem(key.data(), key.size()) & 0x3FFF;
    }

    std::string to_upper(std::string s) {
        for (char& c: s) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        return s;
    }

    // -------------------------------------------------------------------------
    // 本地环回 Mock RESP Server（运行在原生 std::thread，支持多客户端并发、单机与集群拓扑）
    // -------------------------------------------------------------------------
    class MockRespServer {
    public:
        explicit MockRespServer(std::string require_pass = "") : m_require_pass(std::move(require_pass)) {
        }

        ~MockRespServer() {
            stop();
        }

        bool start() {
            m_listen_fd = ::socket(AF_INET, SOCK_STREAM, 0);
            if (m_listen_fd < 0) {
                return false;
            }
            int opt = 1;
            ::setsockopt(m_listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
            addr.sin_port = 0;// 系统分配空闲端口

            if (::bind(m_listen_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
                ::close(m_listen_fd);
                m_listen_fd = -1;
                return false;
            }
            socklen_t len = sizeof(addr);
            if (::getsockname(m_listen_fd, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
                ::close(m_listen_fd);
                m_listen_fd = -1;
                return false;
            }
            m_port = ntohs(addr.sin_port);

            if (::listen(m_listen_fd, 32) != 0) {
                ::close(m_listen_fd);
                m_listen_fd = -1;
                return false;
            }

            m_running = true;
            m_accept_thread = std::thread(&MockRespServer::acceptLoop, this);
            return true;
        }

        void stop() {
            m_running = false;
            if (m_listen_fd >= 0) {
                ::shutdown(m_listen_fd, SHUT_RDWR);
                ::close(m_listen_fd);
                m_listen_fd = -1;
            }
            disconnectAllClients();
            if (m_accept_thread.joinable()) {
                m_accept_thread.join();
            }
            std::vector<std::thread> workers;
            {
                std::lock_guard<std::mutex> lock(m_conn_mutex);
                workers.swap(m_client_threads);
            }
            for (auto& t: workers) {
                if (t.joinable()) {
                    t.join();
                }
            }
        }

        // 主动断开当前所有客户端连接（保留监听端口，用于测试 Redis::reconnect）
        void disconnectAllClients() {
            std::lock_guard<std::mutex> lock(m_conn_mutex);
            for (int fd: m_client_fds) {
                ::shutdown(fd, SHUT_RDWR);
            }
        }

        void setClusterNodesPayload(const std::string& payload) {
            std::lock_guard<std::mutex> lock(m_data_mutex);
            m_cluster_nodes_payload = payload;
        }

        uint16_t port() const {
            return m_port;
        }

        std::string addr() const {
            return "127.0.0.1:" + std::to_string(m_port);
        }

        uint64_t totalCmdCount() const {
            return m_total_cmds.load();
        }

        uint64_t dataCmdCount() const {
            return m_data_cmds.load();
        }

    private:
        static bool waitFd(int fd, short events, int timeout_ms = 200) {
            pollfd pfd{};
            pfd.fd = fd;
            pfd.events = events;
            while (true) {
                int rt = ::poll(&pfd, 1, timeout_ms);
                if (rt < 0 && errno == EINTR) {
                    continue;
                }
                return rt > 0;
            }
        }

        bool recvMore(int fd, std::string& buf) {
            while (m_running) {
                char tmp[4096];
                ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
                if (n > 0) {
                    buf.append(tmp, static_cast<size_t>(n));
                    return true;
                }
                if (n == 0) {
                    return false;
                }
                if (errno == EINTR) {
                    continue;
                }
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    if (!waitFd(fd, POLLIN, 200)) {
                        continue;
                    }
                    continue;
                }
                return false;
            }
            return false;
        }

        bool sendAll(int fd, const std::string& data) {
            size_t sent = 0;
            while (sent < data.size()) {
                ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
                if (n > 0) {
                    sent += static_cast<size_t>(n);
                    continue;
                }
                if (n < 0 && errno == EINTR) {
                    continue;
                }
                if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                    if (!waitFd(fd, POLLOUT, 1000)) {
                        return false;
                    }
                    continue;
                }
                return false;
            }
            return true;
        }

        bool readLine(int fd, std::string& buf, std::string& line) {
            while (true) {
                size_t pos = buf.find("\r\n");
                if (pos != std::string::npos) {
                    line = buf.substr(0, pos);
                    buf.erase(0, pos + 2);
                    return true;
                }
                if (!recvMore(fd, buf)) {
                    return false;
                }
            }
        }

        bool readExact(int fd, std::string& buf, size_t n, std::string& out) {
            while (buf.size() < n) {
                if (!recvMore(fd, buf)) {
                    return false;
                }
            }
            out.assign(buf.data(), n);
            buf.erase(0, n);
            return true;
        }

        // 解析单条 RESP 命令（支持标准 *<argc> 数组及内联命令）
        bool readCommand(int fd, std::string& buf, std::vector<std::string>& argv) {
            argv.clear();
            std::string first_line;
            if (!readLine(fd, buf, first_line)) {
                return false;
            }
            if (first_line.empty()) {
                return true;
            }
            if (first_line[0] == '*') {
                int argc = std::stoi(first_line.substr(1));
                if (argc <= 0) {
                    return true;
                }
                argv.reserve(static_cast<size_t>(argc));
                for (int i = 0; i < argc; ++i) {
                    std::string len_line;
                    if (!readLine(fd, buf, len_line) || len_line.empty() || len_line[0] != '$') {
                        return false;
                    }
                    int bulk_len = std::stoi(len_line.substr(1));
                    if (bulk_len < 0) {
                        argv.emplace_back();
                        continue;
                    }
                    std::string payload;
                    if (!readExact(fd, buf, static_cast<size_t>(bulk_len) + 2, payload)) {
                        return false;
                    }
                    payload.resize(static_cast<size_t>(bulk_len));
                    argv.push_back(std::move(payload));
                }
                return true;
            }
            // 内联命令按空白切分
            std::istringstream iss(first_line);
            std::string token;
            while (iss >> token) {
                argv.push_back(token);
            }
            return true;
        }

        static std::string respStatus(const std::string& s) {
            return "+" + s + "\r\n";
        }
        static std::string respError(const std::string& s) {
            return "-" + s + "\r\n";
        }
        static std::string respInt(long long v) {
            return ":" + std::to_string(v) + "\r\n";
        }
        static std::string respNil() {
            return "$-1\r\n";
        }
        static std::string respBulk(const std::string& s) {
            return "$" + std::to_string(s.size()) + "\r\n" + s + "\r\n";
        }

        std::string executeCommand(const std::vector<std::string>& argv, bool& authed, bool& should_quit) {
            if (argv.empty()) {
                return "";
            }
            ++m_total_cmds;
            std::string cmd = to_upper(argv[0]);

            if (cmd == "QUIT") {
                should_quit = true;
                return respStatus("OK");
            }

            if (cmd == "AUTH") {
                if (argv.size() < 2) {
                    return respError("ERR wrong number of arguments for 'auth' command");
                }
                if (m_require_pass.empty() || argv[1] == m_require_pass) {
                    authed = true;
                    return respStatus("OK");
                }
                authed = false;
                return respError("ERR invalid password");
            }

            if (!m_require_pass.empty() && !authed) {
                return respError("NOAUTH Authentication required.");
            }

            if (cmd == "PING") {
                if (argv.size() >= 2) {
                    return respBulk(argv[1]);
                }
                return respStatus("PONG");
            }

            if (cmd == "ECHO") {
                if (argv.size() < 2) {
                    return respError("ERR wrong number of arguments for 'echo' command");
                }
                return respBulk(argv[1]);
            }

            if (cmd == "CLUSTER") {
                if (argv.size() >= 2 && to_upper(argv[1]) == "NODES") {
                    std::lock_guard<std::mutex> lock(m_data_mutex);
                    return respBulk(m_cluster_nodes_payload);
                }
                return respError("ERR unsupported CLUSTER subcommand");
            }

            if (cmd == "DEBUG_SLEEP") {
                int ms = (argv.size() >= 2) ? std::stoi(argv[1]) : 100;
                std::this_thread::sleep_for(std::chrono::milliseconds(ms));
                return respStatus("OK");
            }

            if (cmd == "DEBUG_ERR") {
                return respError("ERR mock injected error");
            }

            // 以下为数据读写指令
            ++m_data_cmds;
            std::lock_guard<std::mutex> lock(m_data_mutex);

            if (cmd == "SET") {
                if (argv.size() < 3) {
                    return respError("ERR wrong number of arguments for 'set' command");
                }
                m_kv[argv[1]] = argv[2];
                return respStatus("OK");
            }

            if (cmd == "GET") {
                if (argv.size() < 2) {
                    return respError("ERR wrong number of arguments for 'get' command");
                }
                auto it = m_kv.find(argv[1]);
                return (it == m_kv.end()) ? respNil() : respBulk(it->second);
            }

            if (cmd == "DEL") {
                if (argv.size() < 2) {
                    return respError("ERR wrong number of arguments for 'del' command");
                }
                long long removed = 0;
                for (size_t i = 1; i < argv.size(); ++i) {
                    removed += static_cast<long long>(m_kv.erase(argv[i]));
                    removed += static_cast<long long>(m_hash.erase(argv[i]));
                    removed += static_cast<long long>(m_list.erase(argv[i]));
                }
                return respInt(removed);
            }

            if (cmd == "EXISTS") {
                if (argv.size() < 2) {
                    return respError("ERR wrong number of arguments for 'exists' command");
                }
                long long cnt = 0;
                for (size_t i = 1; i < argv.size(); ++i) {
                    if (m_kv.count(argv[i]) || m_hash.count(argv[i]) || m_list.count(argv[i])) {
                        ++cnt;
                    }
                }
                return respInt(cnt);
            }

            if (cmd == "INCR" || cmd == "INCRBY") {
                if (argv.size() < 2 || (cmd == "INCRBY" && argv.size() < 3)) {
                    return respError("ERR wrong number of arguments for incr");
                }
                long long delta = (cmd == "INCRBY") ? std::stoll(argv[2]) : 1;
                long long cur = 0;
                auto it = m_kv.find(argv[1]);
                if (it != m_kv.end()) {
                    try {
                        cur = std::stoll(it->second);
                    } catch (...) {
                        return respError("ERR value is not an integer or out of range");
                    }
                }
                cur += delta;
                m_kv[argv[1]] = std::to_string(cur);
                return respInt(cur);
            }

            if (cmd == "MSET") {
                if (argv.size() < 3 || (argv.size() % 2) == 0) {
                    return respError("ERR wrong number of arguments for 'mset' command");
                }
                for (size_t i = 1; i + 1 < argv.size(); i += 2) {
                    m_kv[argv[i]] = argv[i + 1];
                }
                return respStatus("OK");
            }

            if (cmd == "MGET") {
                if (argv.size() < 2) {
                    return respError("ERR wrong number of arguments for 'mget' command");
                }
                std::string out = "*" + std::to_string(argv.size() - 1) + "\r\n";
                for (size_t i = 1; i < argv.size(); ++i) {
                    auto it = m_kv.find(argv[i]);
                    out += (it == m_kv.end()) ? respNil() : respBulk(it->second);
                }
                return out;
            }

            if (cmd == "HSET") {
                if (argv.size() < 4) {
                    return respError("ERR wrong number of arguments for 'hset' command");
                }
                auto& h = m_hash[argv[1]];
                long long is_new = h.count(argv[2]) ? 0 : 1;
                h[argv[2]] = argv[3];
                return respInt(is_new);
            }

            if (cmd == "HGET") {
                if (argv.size() < 3) {
                    return respError("ERR wrong number of arguments for 'hget' command");
                }
                auto hit = m_hash.find(argv[1]);
                if (hit == m_hash.end()) {
                    return respNil();
                }
                auto fit = hit->second.find(argv[2]);
                return (fit == hit->second.end()) ? respNil() : respBulk(fit->second);
            }

            if (cmd == "LPUSH") {
                if (argv.size() < 3) {
                    return respError("ERR wrong number of arguments for 'lpush' command");
                }
                auto& dq = m_list[argv[1]];
                for (size_t i = 2; i < argv.size(); ++i) {
                    dq.push_front(argv[i]);
                }
                return respInt(static_cast<long long>(dq.size()));
            }

            if (cmd == "LRANGE") {
                if (argv.size() < 4) {
                    return respError("ERR wrong number of arguments for 'lrange' command");
                }
                auto lit = m_list.find(argv[1]);
                if (lit == m_list.end() || lit->second.empty()) {
                    return "*0\r\n";
                }
                const auto& dq = lit->second;
                int n = static_cast<int>(dq.size());
                int start = std::stoi(argv[2]);
                int stop = std::stoi(argv[3]);
                if (start < 0) start += n;
                if (stop < 0) stop += n;
                if (start < 0) start = 0;
                if (stop >= n) stop = n - 1;
                if (start > stop || start >= n) {
                    return "*0\r\n";
                }
                std::string out = "*" + std::to_string(stop - start + 1) + "\r\n";
                for (int i = start; i <= stop; ++i) {
                    out += respBulk(dq[static_cast<size_t>(i)]);
                }
                return out;
            }

            return respError("ERR unknown command '" + argv[0] + "'");
        }

        void handleClient(int cfd) {
            bool authed = m_require_pass.empty();
            std::string buf;
            std::vector<std::string> argv;

            while (m_running) {
                if (!readCommand(cfd, buf, argv)) {
                    break;
                }
                if (argv.empty()) {
                    continue;
                }
                bool should_quit = false;
                std::string resp = executeCommand(argv, authed, should_quit);
                if (!resp.empty() && !sendAll(cfd, resp)) {
                    break;
                }
                if (should_quit) {
                    break;
                }
            }

            {
                std::lock_guard<std::mutex> lock(m_conn_mutex);
                m_client_fds.erase(cfd);
            }
            ::close(cfd);
        }

        void acceptLoop() {
            while (m_running) {
                if (!waitFd(m_listen_fd, POLLIN, 200)) {
                    continue;
                }
                sockaddr_in cli{};
                socklen_t cli_len = sizeof(cli);
                // 使用 accept4 避免在非协程线程触发 hook.cc 中未检查 t_hook_enable 的 accept 包装器污染 FdMgr
                int cfd = ::accept4(m_listen_fd, reinterpret_cast<sockaddr*>(&cli), &cli_len, 0);
                if (cfd < 0) {
                    if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                        continue;
                    }
                    break;
                }
                {
                    std::lock_guard<std::mutex> lock(m_conn_mutex);
                    m_client_fds.insert(cfd);
                    m_client_threads.emplace_back(&MockRespServer::handleClient, this, cfd);
                }
            }
        }

    private:
        std::string m_require_pass;
        int m_listen_fd = -1;
        uint16_t m_port = 0;
        std::atomic<bool> m_running{false};
        std::thread m_accept_thread;

        mutable std::mutex m_conn_mutex;
        std::set<int> m_client_fds;
        std::vector<std::thread> m_client_threads;

        mutable std::mutex m_data_mutex;
        std::string m_cluster_nodes_payload;
        std::unordered_map<std::string, std::string> m_kv;
        std::unordered_map<std::string, std::map<std::string, std::string>> m_hash;
        std::unordered_map<std::string, std::deque<std::string>> m_list;

        std::atomic<uint64_t> m_total_cmds{0};
        std::atomic<uint64_t> m_data_cmds{0};
    };

    // 为两个 MockRespServer 节点注入 16384 槽位完整拓扑（Node1: 0-8191, Node2: 8192-16383）
    void configure_two_node_cluster(MockRespServer& node1, MockRespServer& node2) {
        const std::string p1 = std::to_string(node1.port());
        const std::string p2 = std::to_string(node2.port());

        std::string topo1 = "0000000000000000000000000000000000000001 127.0.0.1:" + p1
                            + " myself,master - 0 0 1 connected 0-8191\n"
                            + "0000000000000000000000000000000000000002 127.0.0.1:" + p2
                            + " master - 0 0 2 connected 8192-16383\n";
        std::string topo2 = "0000000000000000000000000000000000000001 127.0.0.1:" + p1
                            + " master - 0 0 1 connected 0-8191\n"
                            + "0000000000000000000000000000000000000002 127.0.0.1:" + p2
                            + " myself,master - 0 0 2 connected 8192-16383\n";

        node1.setClusterNodesPayload(topo1);
        node2.setClusterNodesPayload(topo2);
    }

    // -------------------------------------------------------------------------
    // [Test 1] rare::Redis 同步单机基础读写与全部响应类型测试
    // -------------------------------------------------------------------------
    void test_redis_sync_basic() {
        MockRespServer server;
        RARE_ASSERT(server.start());

        std::map<std::string, std::string> conf = {
                {"host", server.addr()},
                {"timeout", "1000"},
                {"log_enable", "1"},
        };
        auto rds = std::make_shared<rare::Redis>(conf);
        rds->setName("unit_sync_rds");
        RARE_ASSERT(rds->getName() == "unit_sync_rds");
        RARE_ASSERT(rds->getType() == rare::IRedis::REDIS);
        RARE_ASSERT(rds->connect());

        // 1.1 STATUS 响应 (PING / SET)
        auto pong = rds->cmd("PING");
        RARE_ASSERT(pong != nullptr);
        RARE_ASSERT(pong->type == REDIS_REPLY_STATUS);
        RARE_ASSERT(std::string(pong->str, pong->len) == "PONG");

        auto set_ok = rds->cmd("SET %s %s", "user:1:name", "Alice");
        RARE_ASSERT(set_ok != nullptr && set_ok->type == REDIS_REPLY_STATUS);
        RARE_ASSERT(std::string(set_ok->str, set_ok->len) == "OK");

        // 1.2 STRING 响应 + 二进制安全（内嵌 '\0'）读写校验
        auto get_alice = rds->cmd("GET %s", "user:1:name");
        RARE_ASSERT(get_alice != nullptr && get_alice->type == REDIS_REPLY_STRING);
        RARE_ASSERT(std::string(get_alice->str, get_alice->len) == "Alice");

        std::string bin_val("head\0mid\x01\xfftail", 14);
        auto bin_set = rds->cmd(std::vector<std::string>{"SET", "bin:key", bin_val});
        RARE_ASSERT(bin_set != nullptr && bin_set->type == REDIS_REPLY_STATUS);

        auto bin_get = rds->cmd(std::vector<std::string>{"GET", "bin:key"});
        RARE_ASSERT(bin_get != nullptr && bin_get->type == REDIS_REPLY_STRING);
        RARE_ASSERT(static_cast<size_t>(bin_get->len) == bin_val.size());
        RARE_ASSERT(std::string(bin_get->str, bin_get->len) == bin_val);

        // 1.3 NIL 响应（查询不存在的 Key）
        auto nil_rpy = rds->cmd("GET %s", "non_existent_key");
        RARE_ASSERT(nil_rpy != nullptr && nil_rpy->type == REDIS_REPLY_NIL);

        // 1.4 INTEGER 响应 (INCR / INCRBY / HSET / DEL)
        auto c1 = rds->cmd("INCR counter:1");
        RARE_ASSERT(c1 != nullptr && c1->type == REDIS_REPLY_INTEGER && c1->integer == 1);
        auto c2 = rds->cmd("INCRBY counter:1 %d", 41);
        RARE_ASSERT(c2 != nullptr && c2->type == REDIS_REPLY_INTEGER && c2->integer == 42);

        auto h1 = rds->cmd("HSET profile:1 city Beijing");
        RARE_ASSERT(h1 != nullptr && h1->type == REDIS_REPLY_INTEGER && h1->integer == 1);
        auto hg = rds->cmd("HGET profile:1 city");
        RARE_ASSERT(hg != nullptr && hg->type == REDIS_REPLY_STRING && std::string(hg->str, hg->len) == "Beijing");

        // 1.5 ARRAY 响应 (MGET / LPUSH + LRANGE)
        auto mget = rds->cmd(std::vector<std::string>{"MGET", "user:1:name", "missing_key", "counter:1"});
        RARE_ASSERT(mget != nullptr && mget->type == REDIS_REPLY_ARRAY && mget->elements == 3);
        RARE_ASSERT(mget->element[0]->type == REDIS_REPLY_STRING
                    && std::string(mget->element[0]->str, mget->element[0]->len) == "Alice");
        RARE_ASSERT(mget->element[1]->type == REDIS_REPLY_NIL);
        RARE_ASSERT(mget->element[2]->type == REDIS_REPLY_STRING
                    && std::string(mget->element[2]->str, mget->element[2]->len) == "42");

        auto lp = rds->cmd(std::vector<std::string>{"LPUSH", "jobs", "t1", "t2", "t3"});
        RARE_ASSERT(lp != nullptr && lp->type == REDIS_REPLY_INTEGER && lp->integer == 3);
        auto lr = rds->cmd("LRANGE jobs 0 -1");
        RARE_ASSERT(lr != nullptr && lr->type == REDIS_REPLY_ARRAY && lr->elements == 3);
        RARE_ASSERT(std::string(lr->element[0]->str, lr->element[0]->len) == "t3");
        RARE_ASSERT(std::string(lr->element[2]->str, lr->element[2]->len) == "t1");

        auto del_rpy = rds->cmd("DEL user:1:name counter:1");
        RARE_ASSERT(del_rpy != nullptr && del_rpy->type == REDIS_REPLY_INTEGER && del_rpy->integer == 2);

        // 1.6 ERROR 响应应安全返回 nullptr
        auto err_rpy = rds->cmd("DEBUG_ERR");
        RARE_ASSERT(err_rpy == nullptr);

        server.stop();
        std::cout << "[Test 1] rare::Redis sync basic CRUD, binary-safe argv & all reply types passed!" << std::endl;
    }

    // -------------------------------------------------------------------------
    // [Test 2] rare::Redis 同步 Pipeline (appendCmd + getReply) 测试
    // -------------------------------------------------------------------------
    void test_redis_sync_pipeline() {
        MockRespServer server;
        RARE_ASSERT(server.start());

        rare::Redis rds;
        RARE_ASSERT(rds.connect("127.0.0.1", server.port(), 500));

        // 混合格式化 appendCmd(fmt, ...) 与参数数组 appendCmd(argv)
        RARE_ASSERT(rds.appendCmd("SET %s %s", "pipe:k1", "val_one") == REDIS_OK);
        RARE_ASSERT(rds.appendCmd(std::vector<std::string>{"SET", "pipe:k2", "val two with spaces"}) == REDIS_OK);
        RARE_ASSERT(rds.appendCmd("INCRBY %s %d", "pipe:num", 100) == REDIS_OK);
        RARE_ASSERT(rds.appendCmd(std::vector<std::string>{"MGET", "pipe:k1", "pipe:k2", "pipe:num"}) == REDIS_OK);

        auto r1 = rds.getReply();
        RARE_ASSERT(r1 != nullptr && r1->type == REDIS_REPLY_STATUS && std::string(r1->str, r1->len) == "OK");

        auto r2 = rds.getReply();
        RARE_ASSERT(r2 != nullptr && r2->type == REDIS_REPLY_STATUS && std::string(r2->str, r2->len) == "OK");

        auto r3 = rds.getReply();
        RARE_ASSERT(r3 != nullptr && r3->type == REDIS_REPLY_INTEGER && r3->integer == 100);

        auto r4 = rds.getReply();
        RARE_ASSERT(r4 != nullptr && r4->type == REDIS_REPLY_ARRAY && r4->elements == 3);
        RARE_ASSERT(std::string(r4->element[0]->str, r4->element[0]->len) == "val_one");
        RARE_ASSERT(std::string(r4->element[1]->str, r4->element[1]->len) == "val two with spaces");
        RARE_ASSERT(std::string(r4->element[2]->str, r4->element[2]->len) == "100");

        server.stop();
        std::cout << "[Test 2] rare::Redis sync pipeline (appendCmd + getReply) passed!" << std::endl;
    }

    // -------------------------------------------------------------------------
    // [Test 3] rare::Redis 密码认证、超时控制、断线重连与不可达端口处理
    // -------------------------------------------------------------------------
    void test_redis_auth_timeout_reconnect() {
        // 3.1 连接已关闭的本地端口应返回 false
        uint16_t closed_port = 0;
        {
            MockRespServer tmp;
            RARE_ASSERT(tmp.start());
            closed_port = tmp.port();
            tmp.stop();
        }
        {
            rare::Redis bad_rds;
            RARE_ASSERT(!bad_rds.connect("127.0.0.1", closed_port, 100));
            RARE_ASSERT(bad_rds.cmd("PING") == nullptr);
        }

        // 3.2 密码鉴权（未带密码、错误密码、正确密码）
        MockRespServer auth_server("s3cr3t_pass");
        RARE_ASSERT(auth_server.start());

        {
            // 未设密码连接虽 TCP 成功，但执行命令应被 NOAUTH 拒绝
            rare::Redis noauth_rds;
            RARE_ASSERT(noauth_rds.connect("127.0.0.1", auth_server.port(), 200));
            RARE_ASSERT(noauth_rds.cmd("SET k v") == nullptr);
        }
        {
            // 错误密码应在 connect() 阶段鉴权失败返回 false
            std::map<std::string, std::string> wrong_conf = {
                    {"host", auth_server.addr()},
                    {"passwd", "wrong_pass"},
                    {"timeout", "500"},
            };
            rare::Redis wrong_rds(wrong_conf);
            RARE_ASSERT(!wrong_rds.connect());
        }

        // 正确密码连接成功
        std::map<std::string, std::string> ok_conf = {
                {"host", auth_server.addr()},
                {"passwd", "s3cr3t_pass"},
                {"timeout", "500"},
        };
        auto rds = std::make_shared<rare::Redis>(ok_conf);
        RARE_ASSERT(rds->connect());
        auto ok_set = rds->cmd("SET auth:key %s", "verified");
        RARE_ASSERT(ok_set != nullptr && std::string(ok_set->str, ok_set->len) == "OK");

        // 3.3 服务端主动断开连接后，reconnect() 应重新握手并自动重新 AUTH
        auth_server.disconnectAllClients();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        RARE_ASSERT(rds->cmd("PING") == nullptr);
        RARE_ASSERT(rds->reconnect());
        auto after_reconn = rds->cmd("GET auth:key");
        RARE_ASSERT(after_reconn != nullptr && after_reconn->type == REDIS_REPLY_STRING);
        RARE_ASSERT(std::string(after_reconn->str, after_reconn->len) == "verified");

        // 3.4 命令读写超时验证（setTimeout 80ms，服务端延迟 250ms）
        RARE_ASSERT(rds->setTimeout(80));
        auto t0 = std::chrono::steady_clock::now();
        auto slow_rpy = rds->cmd("DEBUG_SLEEP 250");
        auto elapsed_ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        RARE_ASSERT(slow_rpy == nullptr);
        RARE_ASSERT(elapsed_ms < 230);

        auth_server.stop();
        std::cout << "[Test 3] rare::Redis auth, unreachable port, reconnect & timeout passed!" << std::endl;
    }

    // -------------------------------------------------------------------------
    // [Test 4] rare::RedisCluster 同步集群槽位路由与集群 Pipeline 测试
    // -------------------------------------------------------------------------
    void test_redis_cluster_sync() {
        MockRespServer node1;
        MockRespServer node2;
        RARE_ASSERT(node1.start());
        RARE_ASSERT(node2.start());
        configure_two_node_cluster(node1, node2);

        // 动态挑选分别映射到 [0, 8191] 与 [8192, 16383] 的两组 Hash Tag Key
        std::string key_node1;
        std::string key_node2;
        for (int i = 0; i < 100; ++i) {
            std::string candidate = "{tag_" + std::to_string(i) + "}:val";
            uint16_t slot = redis_hash_slot(candidate);
            if (slot < 8192 && key_node1.empty()) {
                key_node1 = candidate;
            } else if (slot >= 8192 && key_node2.empty()) {
                key_node2 = candidate;
            }
            if (!key_node1.empty() && !key_node2.empty()) {
                break;
            }
        }
        RARE_ASSERT(!key_node1.empty() && !key_node2.empty());

        std::map<std::string, std::string> conf = {
                {"host", node1.addr() + "," + node2.addr()},
                {"timeout", "1000"},
        };
        rare::RedisCluster::ptr cluster = std::make_shared<rare::RedisCluster>(conf);
        RARE_ASSERT(cluster->getType() == rare::IRedis::REDIS_CLUSTER);
        RARE_ASSERT(cluster->connect());

        // 4.1 跨槽位单键读写并核验两个物理节点均实际收到命令
        auto s1 = cluster->cmd("SET %s %s", key_node1.c_str(), "from_slot_low");
        RARE_ASSERT(s1 != nullptr && std::string(s1->str, s1->len) == "OK");

        auto s2 = cluster->cmd(std::vector<std::string>{"SET", key_node2, "from_slot_high"});
        RARE_ASSERT(s2 != nullptr && std::string(s2->str, s2->len) == "OK");

        RARE_ASSERT(node1.dataCmdCount() >= 1);
        RARE_ASSERT(node2.dataCmdCount() >= 1);

        auto g1 = cluster->cmd("GET %s", key_node1.c_str());
        RARE_ASSERT(g1 != nullptr && std::string(g1->str, g1->len) == "from_slot_low");
        auto g2 = cluster->cmd(std::vector<std::string>{"GET", key_node2});
        RARE_ASSERT(g2 != nullptr && std::string(g2->str, g2->len) == "from_slot_high");

        // 4.2 集群 Pipeline (appendCmd + getReply)
        RARE_ASSERT(cluster->appendCmd("INCR %s:cnt", "{tag_0}") == REDIS_OK);
        RARE_ASSERT(cluster->appendCmd(std::vector<std::string>{"GET", key_node2}) == REDIS_OK);

        auto pr1 = cluster->getReply();
        RARE_ASSERT(pr1 != nullptr && pr1->type == REDIS_REPLY_INTEGER && pr1->integer == 1);
        auto pr2 = cluster->getReply();
        RARE_ASSERT(pr2 != nullptr && pr2->type == REDIS_REPLY_STRING
                    && std::string(pr2->str, pr2->len) == "from_slot_high");

        node1.stop();
        node2.stop();
        std::cout << "[Test 4] rare::RedisCluster slot routing (Node1 + Node2) & pipeline passed!" << std::endl;
    }

    // -------------------------------------------------------------------------
    // [Test 5] rare::FoxRedis 异步协程并发、密码认证与慢命令超时测试
    // -------------------------------------------------------------------------
    void test_fox_redis_async() {
        MockRespServer server("fox_pass_123");
        RARE_ASSERT(server.start());

        rare::FoxThread fox_thr("fox_rds_thr");
        fox_thr.start();

        std::map<std::string, std::string> conf = {
                {"host", server.addr()},
                {"passwd", "fox_pass_123"},
                {"timeout", "100"},
                {"log_enable", "1"},
        };
        auto fox_rds = std::make_shared<rare::FoxRedis>(&fox_thr, conf);
        fox_rds->setName("unit_fox_rds");
        RARE_ASSERT(fox_rds->getType() == rare::IRedis::FOX_REDIS);
        RARE_ASSERT(fox_rds->init());

        // 5.1 启动 20 个并发协程同时通过同一 FoxRedis 实例读写 + 深拷贝校验
        constexpr int kFiberCount = 20;
        {
            rare::IOManager iom(2, false, "iom_fox_rds");
            std::atomic<int> finished{0};
            std::promise<void> all_done;
            auto fut = all_done.get_future();

            for (int i = 0; i < kFiberCount; ++i) {
                iom.schedule([fox_rds, i, &finished, &all_done]() {
                    std::string k = "fox:key:" + std::to_string(i);
                    std::string v = "fox_val_" + std::to_string(i * 10);

                    auto r_set = fox_rds->cmd("SET %s %s", k.c_str(), v.c_str());
                    RARE_ASSERT(r_set != nullptr && r_set->type == REDIS_REPLY_STATUS);

                    auto r_incr = fox_rds->cmd("INCR fox:shared_counter");
                    RARE_ASSERT(r_incr != nullptr && r_incr->type == REDIS_REPLY_INTEGER);

                    auto r_mget = fox_rds->cmd(std::vector<std::string>{"MGET", k, "fox:not_exist"});
                    RARE_ASSERT(r_mget != nullptr && r_mget->type == REDIS_REPLY_ARRAY && r_mget->elements == 2);
                    RARE_ASSERT(r_mget->element[0]->type == REDIS_REPLY_STRING
                                && std::string(r_mget->element[0]->str, r_mget->element[0]->len) == v);
                    RARE_ASSERT(r_mget->element[1]->type == REDIS_REPLY_NIL);

                    if (finished.fetch_add(1) + 1 == kFiberCount) {
                        all_done.set_value();
                    }
                });
            }
            RARE_ASSERT(fut.wait_for(std::chrono::seconds(5)) == std::future_status::ready);

            // 校验 20 个协程原子累加结果与超时处理
            std::promise<void> timeout_done;
            auto timeout_fut = timeout_done.get_future();
            iom.schedule([fox_rds, &timeout_done]() {
                auto cnt = fox_rds->cmd("GET fox:shared_counter");
                RARE_ASSERT(cnt != nullptr && std::string(cnt->str, cnt->len) == std::to_string(kFiberCount));

                // 5.2 触发异步命令超时（timeout=100ms，DEBUG_SLEEP=260ms）
                auto slow = fox_rds->cmd("DEBUG_SLEEP 260");
                RARE_ASSERT(slow == nullptr);
                timeout_done.set_value();
            });
            RARE_ASSERT(timeout_fut.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
        }

        // 等待服务端慢响应返回并由 CmdCb 安全释放超时 Ctx，确认无 Ctx 泄漏
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        RARE_ASSERT(fox_rds->getCtxCount() == 0);

        // 在 FoxThread 上安全清理定时器后再停止线程
        std::promise<void> cleanup_done;
        fox_thr.dispatch([&fox_rds, &cleanup_done]() {
            fox_rds.reset();
            cleanup_done.set_value();
        });
        cleanup_done.get_future().wait();
        fox_thr.stop();
        fox_thr.join();
        server.stop();

        std::cout << "[Test 5] rare::FoxRedis async 20-fiber concurrency, auth, ReplyClone & timeout passed!"
                  << std::endl;
    }

    // -------------------------------------------------------------------------
    // [Test 6] rare::FoxRedisCluster 异步协程集群并发与异常命令保护测试
    // -------------------------------------------------------------------------
    void test_fox_redis_cluster_async() {
        MockRespServer node1;
        MockRespServer node2;
        RARE_ASSERT(node1.start());
        RARE_ASSERT(node2.start());
        configure_two_node_cluster(node1, node2);

        rare::FoxThread fox_thr("fox_cls_thr");
        fox_thr.start();

        std::map<std::string, std::string> conf = {
                {"host", node1.addr() + "," + node2.addr()},
                {"timeout", "500"},
                {"log_enable", "1"},
        };
        auto fox_cluster = std::make_shared<rare::FoxRedisCluster>(&fox_thr, conf);
        RARE_ASSERT(fox_cluster->getType() == rare::IRedis::FOX_REDIS_CLUSTER);

        // 在 FoxThread 上同步完成 pinit
        std::promise<bool> init_prom;
        fox_thr.dispatch([&fox_cluster, &init_prom]() {
            init_prom.set_value(fox_cluster->init());
        });
        RARE_ASSERT(init_prom.get_future().get());

        constexpr int kFiberCount = 16;
        {
            rare::IOManager iom(2, false, "iom_fox_cluster");
            std::atomic<int> finished{0};
            std::promise<void> all_done;
            auto fut = all_done.get_future();

            for (int i = 0; i < kFiberCount; ++i) {
                iom.schedule([fox_cluster, i, &finished, &all_done]() {
                    std::string k = "{ctag_" + std::to_string(i) + "}:item";
                    std::string v = "cluster_async_" + std::to_string(i);

                    auto s = fox_cluster->cmd(std::vector<std::string>{"SET", k, v});
                    RARE_ASSERT(s != nullptr && s->type == REDIS_REPLY_STATUS);

                    auto g = fox_cluster->cmd("GET %s", k.c_str());
                    RARE_ASSERT(g != nullptr && g->type == REDIS_REPLY_STRING && std::string(g->str, g->len) == v);

                    if (finished.fetch_add(1) + 1 == kFiberCount) {
                        all_done.set_value();
                    }
                });
            }
            RARE_ASSERT(fut.wait_for(std::chrono::seconds(5)) == std::future_status::ready);

            // 验证集群异步模式下无 Key 命令（PING）不会挂起协程，而是立即返回 nullptr
            std::promise<void> nokey_done;
            auto nokey_fut = nokey_done.get_future();
            iom.schedule([fox_cluster, &nokey_done]() {
                auto bad = fox_cluster->cmd("PING");
                RARE_ASSERT(bad == nullptr);
                nokey_done.set_value();
            });
            RARE_ASSERT(nokey_fut.wait_for(std::chrono::seconds(3)) == std::future_status::ready);
        }

        RARE_ASSERT(node1.dataCmdCount() > 0);
        RARE_ASSERT(node2.dataCmdCount() > 0);
        RARE_ASSERT(fox_cluster->getCtxCount() == 0);

        std::promise<void> cleanup_done;
        fox_thr.dispatch([&fox_cluster, &cleanup_done]() {
            fox_cluster.reset();
            cleanup_done.set_value();
        });
        cleanup_done.get_future().wait();
        fox_thr.stop();
        fox_thr.join();
        node1.stop();
        node2.stop();

        std::cout << "[Test 6] rare::FoxRedisCluster async multi-fiber cluster routing & error guard passed!"
                  << std::endl;
    }

    // -------------------------------------------------------------------------
    // [Test 7] RedisManager 四类连接池复用 & RedisUtil (Cmd / TryCmd) 集成测试
    // -------------------------------------------------------------------------
    void test_redis_manager_and_util() {
        MockRespServer single_srv;
        MockRespServer cls_node1;
        MockRespServer cls_node2;
        RARE_ASSERT(single_srv.start());
        RARE_ASSERT(cls_node1.start());
        RARE_ASSERT(cls_node2.start());
        configure_two_node_cluster(cls_node1, cls_node2);

        // 1. 配置并启动名为 "redis" 的 FoxThread 线程池（供 RedisManager 初始化 fox_redis* 使用）
        auto thr_cfg = rare::Config::Lookup("fox_thread", std::map<std::string, std::map<std::string, std::string>>(),
                                            "confg for thread");
        thr_cfg->setValue({
                {"redis", {{"num", "2"}, {"advance", "0"}}},
        });
        rare::FoxThreadMgr::GetInstance()->init();
        rare::FoxThreadMgr::GetInstance()->start();

        // 2. 配置 redis.config（覆盖全部 4 种后端类型，每组 pool=2）
        auto rds_cfg = rare::Config::Lookup("redis.config", std::map<std::string, std::map<std::string, std::string>>(),
                                            "redis config");
        const std::string cluster_addrs = cls_node1.addr() + "," + cls_node2.addr();
        rds_cfg->setValue({
                {"sync_pool", {{"type", "redis"}, {"host", single_srv.addr()}, {"pool", "2"}, {"timeout", "1000"}}},
                {"cluster_pool",
                 {{"type", "redis_cluster"}, {"host", cluster_addrs}, {"pool", "2"}, {"timeout", "1000"}}},
                {"fox_pool", {{"type", "fox_redis"}, {"host", single_srv.addr()}, {"pool", "2"}, {"timeout", "1000"}}},
                {"fox_cluster_pool",
                 {{"type", "fox_redis_cluster"}, {"host", cluster_addrs}, {"pool", "2"}, {"timeout", "1000"}}},
        });

        // 3. 触发 RedisMgr 单例初始化并校验 dump()
        std::ostringstream oss;
        rare::RedisMgr::GetInstance()->dump(oss);
        std::string dump_str = oss.str();
        RARE_ASSERT(dump_str.find("sync_pool") != std::string::npos);
        RARE_ASSERT(dump_str.find("cluster_pool") != std::string::npos);
        RARE_ASSERT(dump_str.find("fox_pool") != std::string::npos);
        RARE_ASSERT(dump_str.find("fox_cluster_pool") != std::string::npos);

        // 4. 循环 10 次（远大于 pool=2）执行同步连接池调用，验证连接归还不丢失
        for (int i = 0; i < 10; ++i) {
            auto r1 = rare::RedisUtil::Cmd("sync_pool", "SET mgr:sync:%d %d", i, i * 2);
            RARE_ASSERT(r1 != nullptr && r1->type == REDIS_REPLY_STATUS);
            auto g1 = rare::RedisUtil::TryCmd("sync_pool", 3, "GET mgr:sync:%d", i);
            RARE_ASSERT(g1 != nullptr && std::string(g1->str, g1->len) == std::to_string(i * 2));

            std::string ck = "{mgr_" + std::to_string(i) + "}:k";
            auto r2 = rare::RedisUtil::Cmd("cluster_pool", std::vector<std::string>{"SET", ck, std::to_string(i)});
            RARE_ASSERT(r2 != nullptr && r2->type == REDIS_REPLY_STATUS);
            auto g2 = rare::RedisUtil::TryCmd("cluster_pool", 2, std::vector<std::string>{"GET", ck});
            RARE_ASSERT(g2 != nullptr && std::string(g2->str, g2->len) == std::to_string(i));
        }

        // 5. 在 IOManager 协程中循环 10 次调用 fox_pool 与 fox_cluster_pool
        {
            rare::IOManager iom(2, false, "iom_mgr_test");
            std::promise<void> done;
            auto fut = done.get_future();
            iom.schedule([&done]() {
                for (int i = 0; i < 10; ++i) {
                    auto fr = rare::RedisUtil::Cmd("fox_pool", "INCR mgr:fox:cnt");
                    RARE_ASSERT(fr != nullptr && fr->type == REDIS_REPLY_INTEGER && fr->integer == i + 1);

                    std::string fck = "{fmgr_" + std::to_string(i) + "}:v";
                    auto fcr = rare::RedisUtil::TryCmd("fox_cluster_pool", 2, "SET %s %d", fck.c_str(), i + 100);
                    RARE_ASSERT(fcr != nullptr && fcr->type == REDIS_REPLY_STATUS);
                    auto fcg = rare::RedisUtil::Cmd("fox_cluster_pool", std::vector<std::string>{"GET", fck});
                    RARE_ASSERT(fcg != nullptr && std::string(fcg->str, fcg->len) == std::to_string(i + 100));
                }
                done.set_value();
            });
            RARE_ASSERT(fut.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
        }

        // 6. 不存在的连接池名称应安全返回 nullptr
        RARE_ASSERT(rare::RedisMgr::GetInstance()->get("unknown_pool") == nullptr);
        RARE_ASSERT(rare::RedisUtil::TryCmd("unknown_pool", 3, "PING") == nullptr);

        rare::FoxThreadMgr::GetInstance()->stop();
        single_srv.stop();
        cls_node1.stop();
        cls_node2.stop();

        std::cout << "[Test 7] rare::RedisManager (4 pool types reuse) & RedisUtil (Cmd / TryCmd) passed!" << std::endl;
    }

    // -------------------------------------------------------------------------
    // 可选 CLI 模式：对接真实 Redis 单机或集群
    // -------------------------------------------------------------------------
    int run_real_redis_test(bool is_cluster, int argc, char** argv) {
        if (argc < 3) {
            std::cerr << "Usage:\n"
                      << "  " << argv[0] << " --real <host:port> [passwd]\n"
                      << "  " << argv[0] << " --real-cluster <host1:port1,host2:port2,...> [passwd]" << std::endl;
            return 1;
        }
        std::map<std::string, std::string> conf = {
                {"host", argv[2]},
                {"passwd", (argc >= 4) ? argv[3] : ""},
                {"timeout", "2000"},
        };

        rare::ISyncRedis::ptr client;
        if (is_cluster) {
            client = std::make_shared<rare::RedisCluster>(conf);
        } else {
            client = std::make_shared<rare::Redis>(conf);
        }

        if (!client->connect()) {
            RARE_LOG_ERROR(g_logger) << "Failed to connect real Redis (" << argv[2] << ")";
            return 1;
        }
        auto r1 = client->cmd("SET csylar:real_test hello_redis");
        if (!r1) {
            RARE_LOG_ERROR(g_logger) << "SET failed on real Redis";
            return 1;
        }
        auto r2 = client->cmd("GET csylar:real_test");
        if (!r2 || r2->type != REDIS_REPLY_STRING || std::string(r2->str, r2->len) != "hello_redis") {
            RARE_LOG_ERROR(g_logger) << "GET verification failed on real Redis";
            return 1;
        }
        client->cmd("DEL csylar:real_test");
        std::cout << "Real Redis (" << (is_cluster ? "cluster" : "standalone") << ") test PASSED!" << std::endl;
        return 0;
    }

}// namespace

int main(int argc, char** argv) {
    if (argc >= 2) {
        std::string mode = argv[1];
        if (mode == "--real") {
            return run_real_redis_test(false, argc, argv);
        }
        if (mode == "--real-cluster") {
            return run_real_redis_test(true, argc, argv);
        }
    }

    test_redis_sync_basic();
    test_redis_sync_pipeline();
    test_redis_auth_timeout_reconnect();
    test_redis_cluster_sync();
    test_fox_redis_async();
    test_fox_redis_cluster_async();
    test_redis_manager_and_util();

    std::cout << "=== All csylar Redis module tests passed! ===" << std::endl;
    return 0;
}
