/*************************************************
 * File: test_email.cc
 * Description: Unit & Integration tests for email.h / email.cc / smtp.h / smtp.cc
 * Usage:
 *   1. Offline automated test suite (default):
 *      ./test_email
 *   2. Real SMTP server test:
 *      ./test_email --real <host> <port> <ssl:0|1> <from> <passwd> <to> [attach_file]
 *************************************************/
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "email/email.h"
#include "email/smtp.h"
#include "iomanager.h"
#include "logger.h"
#include "macro.h"
#include "util/hash_util.h"

static rare::Logger::ptr g_logger = RARE_LOG_ROOT();

namespace {

    // -------------------------------------------------------------------------
    // 本地环回 Mock SMTP Server（运行在独立 std::thread 中，不触发协程 hook）
    // -------------------------------------------------------------------------
    class MockSmtpServer {
    public:
        explicit MockSmtpServer(bool fail_auth = false) : m_fail_auth(fail_auth) {
        }

        ~MockSmtpServer() {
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
            addr.sin_port = 0;// 由操作系统自动分配空闲端口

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

            if (::listen(m_listen_fd, 4) != 0) {
                ::close(m_listen_fd);
                m_listen_fd = -1;
                return false;
            }

            m_running = true;
            m_thread = std::thread(&MockSmtpServer::serveLoop, this);
            return true;
        }

        void stop() {
            m_running = false;
            if (m_listen_fd >= 0) {
                ::shutdown(m_listen_fd, SHUT_RDWR);
                ::close(m_listen_fd);
                m_listen_fd = -1;
            }
            if (m_thread.joinable()) {
                m_thread.join();
            }
        }

        uint16_t port() const {
            return m_port;
        }

        std::vector<std::string> commands() const {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_commands;
        }

        std::vector<std::string> messages() const {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_messages;
        }

    private:
        static bool waitFd(int fd, short events, int timeout_ms = 5000) {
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

        static bool sendAll(int fd, const std::string& data) {
            size_t sent = 0;
            while (sent < data.size()) {
                ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, 0);
                if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
                    if (!waitFd(fd, POLLOUT)) {
                        return false;
                    }
                    continue;
                }
                if (n <= 0) {
                    return false;
                }
                sent += static_cast<size_t>(n);
            }
            return true;
        }

        static bool readUntil(int fd, std::string& buffer, const std::string& delim, std::string& out) {
            while (true) {
                auto pos = buffer.find(delim);
                if (pos != std::string::npos) {
                    out = buffer.substr(0, pos + delim.size());
                    buffer.erase(0, pos + delim.size());
                    return true;
                }
                char tmp[1024];
                ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
                if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
                    if (!waitFd(fd, POLLIN)) {
                        return false;
                    }
                    continue;
                }
                if (n <= 0) {
                    return false;
                }
                buffer.append(tmp, static_cast<size_t>(n));
            }
        }

        void handleClient(int cfd) {
            timeval tv{};
            tv.tv_sec = 5;
            tv.tv_usec = 0;
            ::setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            ::setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

            if (!sendAll(cfd, "220 mock.smtp.local ESMTP ready\r\n")) {
                return;
            }

            std::string buffer;
            enum class State { CMD, AUTH_USER, AUTH_PASS, DATA };
            State state = State::CMD;

            while (m_running) {
                if (state == State::DATA) {
                    std::string body;
                    if (!readUntil(cfd, buffer, "\r\n.\r\n", body)) {
                        break;
                    }
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        m_messages.push_back(body);
                    }
                    if (!sendAll(cfd, "250 OK queued\r\n")) {
                        break;
                    }
                    state = State::CMD;
                    continue;
                }

                std::string line;
                if (!readUntil(cfd, buffer, "\r\n", line)) {
                    break;
                }
                std::string trimmed = line.substr(0, line.size() - 2);
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_commands.push_back(trimmed);
                }

                if (state == State::AUTH_USER) {
                    if (!sendAll(cfd, "334 UGFzc3dvcmQ6\r\n")) {
                        break;
                    }
                    state = State::AUTH_PASS;
                } else if (state == State::AUTH_PASS) {
                    if (m_fail_auth) {
                        sendAll(cfd, "535 Error: authentication failed\r\n");
                        state = State::CMD;
                    } else {
                        if (!sendAll(cfd, "235 Authentication successful\r\n")) {
                            break;
                        }
                        state = State::CMD;
                    }
                } else if (trimmed.rfind("HELO ", 0) == 0 || trimmed.rfind("EHLO ", 0) == 0) {
                    if (!sendAll(cfd, "250 mock.smtp.local\r\n")) {
                        break;
                    }
                } else if (trimmed == "AUTH LOGIN") {
                    if (!sendAll(cfd, "334 VXNlcm5hbWU6\r\n")) {
                        break;
                    }
                    state = State::AUTH_USER;
                } else if (trimmed.rfind("MAIL FROM:", 0) == 0 || trimmed.rfind("RCPT TO:", 0) == 0) {
                    if (!sendAll(cfd, "250 OK\r\n")) {
                        break;
                    }
                } else if (trimmed == "DATA") {
                    if (!sendAll(cfd, "354 End data with <CR><LF>.<CR><LF>\r\n")) {
                        break;
                    }
                    state = State::DATA;
                } else if (trimmed == "QUIT") {
                    sendAll(cfd, "221 Bye\r\n");
                    break;
                } else {
                    if (!sendAll(cfd, "500 Unknown command\r\n")) {
                        break;
                    }
                }
            }
        }

        void serveLoop() {
            while (m_running) {
                if (!waitFd(m_listen_fd, POLLIN, 200)) {
                    continue;
                }
                sockaddr_in cli{};
                socklen_t cli_len = sizeof(cli);
                int cfd = ::accept(m_listen_fd, reinterpret_cast<sockaddr*>(&cli), &cli_len);
                if (cfd < 0) {
                    if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                        continue;
                    }
                    break;
                }
                handleClient(cfd);
                ::close(cfd);
            }
        }

    private:
        bool m_fail_auth = false;
        int m_listen_fd = -1;
        uint16_t m_port = 0;
        std::atomic<bool> m_running{false};
        std::thread m_thread;
        mutable std::mutex m_mutex;
        std::vector<std::string> m_commands;
        std::vector<std::string> m_messages;
    };

    // -------------------------------------------------------------------------
    // Test 1: EMailEntity Header 增查改与 MIME toString() 测试
    // -------------------------------------------------------------------------
    void test_email_entity_basic() {
        auto entity = std::make_shared<rare::EMailEntity>();
        RARE_ASSERT(entity->getHeader("X-Not-Exist").empty());
        RARE_ASSERT(entity->getHeader("X-Not-Exist", "fallback") == "fallback");

        entity->addHeader("Content-Type", "text/plain; charset=utf-8");
        entity->addHeader("Content-Transfer-Encoding", "7bit");
        RARE_ASSERT(entity->getHeader("Content-Type") == "text/plain; charset=utf-8");

        // 覆盖已有 Header
        entity->addHeader("Content-Transfer-Encoding", "base64");
        RARE_ASSERT(entity->getHeader("Content-Transfer-Encoding") == "base64");

        entity->setContent("SGVsbG8=");
        RARE_ASSERT(entity->getContent() == "SGVsbG8=");

        std::string serialized = entity->toString();
        RARE_ASSERT(serialized.find("Content-Transfer-Encoding: base64\r\n") != std::string::npos);
        RARE_ASSERT(serialized.find("Content-Type: text/plain; charset=utf-8\r\n") != std::string::npos);
        // Header 与正文之间应包含标准空行分隔
        RARE_ASSERT(serialized.find("\r\n\r\nSGVsbG8=\r\n") != std::string::npos);

        std::cout << "[Test 1] EMailEntity basic & toString passed!" << std::endl;
    }

    // -------------------------------------------------------------------------
    // Test 2: EMailEntity::CreateAttach 文本/二进制附件与异常路径测试
    // -------------------------------------------------------------------------
    void test_email_entity_attach() {
        // 2.1 不存在的文件应安全返回 nullptr，不得死循环
        auto missing = rare::EMailEntity::CreateAttach("/tmp/non_existent_rare_email_attach_12345.bin");
        RARE_ASSERT(missing == nullptr);

        // 2.2 二进制 + 多块 (>1024 字节) 附件无损 Base64 编码验证
        const std::string attach_path = "/tmp/rare_test_email_attach.bin";
        std::string raw_payload;
        raw_payload.reserve(2500);
        raw_payload.append("RareVoyager-Email-Attach-Header\n");
        for (int i = 0; i < 2048; ++i) {
            raw_payload.push_back(static_cast<char>(i & 0xFF));
        }

        {
            std::ofstream ofs(attach_path, std::ios::binary | std::ios::trunc);
            RARE_ASSERT(ofs.is_open());
            ofs.write(raw_payload.data(), static_cast<std::streamsize>(raw_payload.size()));
        }

        auto attach = rare::EMailEntity::CreateAttach(attach_path);
        std::remove(attach_path.c_str());

        RARE_ASSERT(attach != nullptr);
        RARE_ASSERT(attach->getHeader("Content-Transfer-Encoding") == "base64");
        RARE_ASSERT(attach->getHeader("Content-Disposition") == "attachment");
        RARE_ASSERT(attach->getHeader("Content-Type") == "application/octet-stream;name=rare_test_email_attach.bin");
        RARE_ASSERT(rare::base64decode(attach->getContent()) == raw_payload);

        std::cout << "[Test 2] EMailEntity::CreateAttach (binary + missing file) passed!" << std::endl;
    }

    // -------------------------------------------------------------------------
    // Test 3: EMail 工厂方法、Getter/Setter、多附件挂载测试
    // -------------------------------------------------------------------------
    void test_email_model() {
        auto email =
                rare::EMail::Create("sender@example.com", "secret_auth_code", "Hello Subject", "<h1>Hello Body</h1>",
                                    {"to1@example.com", "to2@example.com"}, {"cc1@example.com"}, {"bcc1@example.com"});

        RARE_ASSERT(email != nullptr);
        RARE_ASSERT(email->getFromEMailAddress() == "sender@example.com");
        RARE_ASSERT(email->getFromEMailPasswd() == "secret_auth_code");
        RARE_ASSERT(email->getTitle() == "Hello Subject");
        RARE_ASSERT(email->getBody() == "<h1>Hello Body</h1>");
        RARE_ASSERT(email->getToEMailAddress().size() == 2);
        RARE_ASSERT(email->getCcEMailAddress().size() == 1);
        RARE_ASSERT(email->getBccEMailAddress().size() == 1);
        RARE_ASSERT(email->getEntitys().empty());

        email->setTitle("Updated Subject");
        email->setBody("Updated Body");
        RARE_ASSERT(email->getTitle() == "Updated Subject");
        RARE_ASSERT(email->getBody() == "Updated Body");

        auto e1 = std::make_shared<rare::EMailEntity>();
        e1->setContent("part1");
        auto e2 = std::make_shared<rare::EMailEntity>();
        e2->setContent("part2");
        email->addEntity(e1);
        email->addEntity(e2);
        RARE_ASSERT(email->getEntitys().size() == 2);
        RARE_ASSERT(email->getEntitys()[0]->getContent() == "part1");
        RARE_ASSERT(email->getEntitys()[1]->getContent() == "part2");

        std::cout << "[Test 3] EMail model Create / Getter / Setter / Entitys passed!" << std::endl;
    }

    // -------------------------------------------------------------------------
    // Test 4: SmtpClient 协程全链路集成测试（Mock SMTP Server）
    // -------------------------------------------------------------------------
    void test_smtp_client_integration() {
        // 4.1 正常发信（含 To/Cc/Bcc 去重 + 第二封带附件复用同一连接不重复 AUTH LOGIN）
        MockSmtpServer server(false);
        RARE_ASSERT(server.start());
        uint16_t port = server.port();

        const std::string attach_path = "/tmp/rare_smtp_attach.txt";
        const std::string attach_content = "Attachment content from csylar test_email!\n";
        {
            std::ofstream ofs(attach_path, std::ios::binary | std::ios::trunc);
            RARE_ASSERT(ofs.is_open());
            ofs << attach_content;
        }

        std::atomic<bool> done{false};
        {
            rare::IOManager iom(1, true, "test_email_ok");
            iom.schedule([port, &attach_path, &attach_content, &done]() {
                auto client = rare::SmtpClient::Create("127.0.0.1", port, false);
                RARE_ASSERT(client != nullptr);

                // 第一封：纯 HTML 邮件，测试 To / Cc / Bcc（故意重复一个地址验证去重）
                auto email1 = rare::EMail::Create("alice@example.com", "auth_pass_123", "Test Mail #1", "<p>Body 1</p>",
                                                  {"bob@example.com", "carol@example.com"},
                                                  {"carol@example.com", "dave@example.com"}, {"secret@example.com"});

                auto res1 = client->send(email1, 5000, true);
                RARE_ASSERT(res1 != nullptr);
                RARE_ASSERT(res1->result == rare::SmtpResult::OK);
                RARE_ASSERT(res1->msg == "ok");

                // 第二封：带附件 multipart/mixed，且复用已认证连接
                auto email2 = rare::EMail::Create("alice@example.com", "auth_pass_123", "Test Mail #2 With Attach",
                                                  "<p>Body 2</p>", {"bob@example.com"});
                auto entity = rare::EMailEntity::CreateAttach(attach_path);
                RARE_ASSERT(entity != nullptr);
                email2->addEntity(entity);

                auto res2 = client->send(email2, 5000, true);
                RARE_ASSERT(res2 != nullptr);
                RARE_ASSERT(res2->result == rare::SmtpResult::OK);

                std::string debug_info = client->getDebugInfo();
                RARE_ASSERT(debug_info.find("C: HELO 127.0.0.1\r\n") != std::string::npos);
                RARE_ASSERT(debug_info.find("C: AUTH LOGIN\r\n") != std::string::npos);
                RARE_ASSERT(debug_info.find("S: 235 Authentication successful\r\n") != std::string::npos);

                client->close();
                done = true;
            });
        }
        std::remove(attach_path.c_str());
        server.stop();
        RARE_ASSERT(done.load());

        // 核验 Mock Server 收到的命令序列
        auto cmds = server.commands();
        auto msgs = server.messages();
        RARE_ASSERT(msgs.size() == 2);

        int auth_count = 0;
        int rcpt_count = 0;
        bool saw_user_b64 = false;
        bool saw_pass_b64 = false;
        for (const auto& c: cmds) {
            if (c == "AUTH LOGIN") {
                ++auth_count;
            } else if (c == rare::base64encode("alice")) {
                saw_user_b64 = true;
            } else if (c == rare::base64encode("auth_pass_123")) {
                saw_pass_b64 = true;
            } else if (c.rfind("RCPT TO:", 0) == 0) {
                ++rcpt_count;
            }
        }
        // 同连接发两封邮件只应认证 1 次
        RARE_ASSERT(auth_count == 1);
        RARE_ASSERT(saw_user_b64);
        RARE_ASSERT(saw_pass_b64);
        // 第一封 4 个去重收件人 (bob, carol, dave, secret) + 第二封 1 个 (bob) = 5
        RARE_ASSERT(rcpt_count == 5);

        // 核验第一封邮件 DATA 头与隐私字段（不得泄露 Bcc）
        const std::string& m1 = msgs[0];
        RARE_ASSERT(m1.find("From: <alice@example.com>\r\n") != std::string::npos);
        RARE_ASSERT(m1.find("To: <bob@example.com>,<carol@example.com>\r\n") != std::string::npos);
        RARE_ASSERT(m1.find("Cc: <carol@example.com>,<dave@example.com>\r\n") != std::string::npos);
        RARE_ASSERT(m1.find("Bcc:") == std::string::npos);
        RARE_ASSERT(m1.find("secret@example.com") == std::string::npos);
        RARE_ASSERT(m1.find("Subject: Test Mail #1\r\n") != std::string::npos);
        RARE_ASSERT(m1.find("<p>Body 1</p>") != std::string::npos);

        // 核验第二封邮件 multipart/mixed 与附件 Base64 内容
        const std::string& m2 = msgs[1];
        RARE_ASSERT(m2.find("Content-Type: multipart/mixed;boundary=") != std::string::npos);
        RARE_ASSERT(m2.find("Content-Disposition: attachment\r\n") != std::string::npos);
        RARE_ASSERT(m2.find("rare_smtp_attach.txt") != std::string::npos);
        RARE_ASSERT(m2.find(rare::base64encode(attach_content)) != std::string::npos);

        std::cout << "[Test 4.1] SmtpClient send (HTML + To/Cc/Bcc + multipart attach + session reuse) passed!"
                  << std::endl;

        // 4.2 认证失败（535 错误码解析）
        MockSmtpServer auth_fail_server(true);
        RARE_ASSERT(auth_fail_server.start());
        uint16_t fail_port = auth_fail_server.port();

        std::atomic<bool> fail_checked{false};
        {
            rare::IOManager iom(1, true, "test_email_fail");
            iom.schedule([fail_port, &fail_checked]() {
                auto client = rare::SmtpClient::Create("127.0.0.1", fail_port, false);
                RARE_ASSERT(client != nullptr);
                auto email = rare::EMail::Create("alice@example.com", "wrong_pass", "Should Fail", "Body",
                                                 {"bob@example.com"});
                auto res = client->send(email, 5000, true);
                RARE_ASSERT(res != nullptr);
                RARE_ASSERT(res->result == 535);
                RARE_ASSERT(res->msg == "Error: authentication failed");
                client->close();
                fail_checked = true;
            });
        }
        auth_fail_server.stop();
        RARE_ASSERT(fail_checked.load());
        std::cout << "[Test 4.2] SmtpClient 535 auth error handling passed!" << std::endl;

        // 4.3 连接不可达端口应返回 nullptr
        std::atomic<bool> conn_fail_checked{false};
        {
            rare::IOManager iom(1, true, "test_email_conn_fail");
            iom.schedule([fail_port, &conn_fail_checked]() {
                // fail_port 已 stop，连接应失败
                auto client = rare::SmtpClient::Create("127.0.0.1", fail_port, false);
                RARE_ASSERT(client == nullptr);
                conn_fail_checked = true;
            });
        }
        RARE_ASSERT(conn_fail_checked.load());
        std::cout << "[Test 4.3] SmtpClient unreachable server handling passed!" << std::endl;
    }

    // -------------------------------------------------------------------------
    // 可选模式：连接真实 SMTP 服务器发送测试邮件
    // -------------------------------------------------------------------------
    int run_real_smtp_test(int argc, char** argv) {
        if (argc < 8) {
            std::cerr << "Usage: " << argv[0] << " --real <host> <port> <ssl:0|1> <from> <passwd> <to> [attach_file]"
                      << std::endl;
            return 1;
        }
        std::string host = argv[2];
        uint32_t port = static_cast<uint32_t>(std::stoul(argv[3]));
        bool ssl = (std::string(argv[4]) == "1" || std::string(argv[4]) == "true");
        std::string from = argv[5];
        std::string passwd = argv[6];
        std::string to = argv[7];
        std::string attach_file = (argc >= 9) ? argv[8] : "";

        int exit_code = 0;
        rare::IOManager iom(1, true, "test_email_real");
        iom.schedule([&]() {
            auto email = rare::EMail::Create(from, passwd, "csylar email module test",
                                             "<b>Hello!</b> This is a test email from csylar.", {to});
            if (!attach_file.empty()) {
                auto entity = rare::EMailEntity::CreateAttach(attach_file);
                if (!entity) {
                    RARE_LOG_ERROR(g_logger) << "failed to open attach file: " << attach_file;
                    exit_code = 1;
                    return;
                }
                email->addEntity(entity);
            }

            auto client = rare::SmtpClient::Create(host, port, ssl);
            if (!client) {
                RARE_LOG_ERROR(g_logger) << "connect smtp server failed: " << host << ":" << port << " ssl=" << ssl;
                exit_code = 1;
                return;
            }
            // 注意：第 2 个参数为 timeout_ms（毫秒），切勿误传 true
            auto result = client->send(email, 10000, true);
            RARE_LOG_INFO(g_logger) << "send result=" << result->result << " msg=" << result->msg;
            RARE_LOG_INFO(g_logger) << "debug:\n" << client->getDebugInfo();
            if (result->result != rare::SmtpResult::OK) {
                exit_code = 1;
            }
        });
        return exit_code;
    }

}// namespace

int main(int argc, char** argv) {
    if (argc >= 2 && std::string(argv[1]) == "--real") {
        return run_real_smtp_test(argc, argv);
    }

    test_email_entity_basic();
    test_email_entity_attach();
    test_email_model();
    test_smtp_client_integration();

    std::cout << "=== All email module tests passed! ===" << std::endl;
    return 0;
}
