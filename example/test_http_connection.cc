#include <fstream>
#include <iostream>

#include "http/http_connection.h"
#include "http/http_parser.h"
#include "iomanager.h"
#include "logger.h"
#include "streams/zlib_stream.h"

static rare::Logger::ptr g_logger = RARE_LOG_ROOT();

void test_pool() {
    rare::http::HttpConnectionPool::ptr pool(
            new rare::http::HttpConnectionPool("www.baidu.com", "", 80, false, 10, 1000 * 30, 5));

    rare::IOManager::GetThis()->addTimer(
            1000,
            [pool]() {
                auto r = pool->doGet("/", 300);
                RARE_LOG_INFO(g_logger) << r->toString();
            },
            true);
}

void run() {
    rare::Address::ptr addr = rare::Address::LookupAnyIPAddress("www.baidu.com:80");
    if (!addr) {
        RARE_LOG_INFO(g_logger) << "get addr error";
        return;
    }

    rare::Socket::ptr sock = rare::Socket::CreateTCP(addr);
    bool rt = sock->connect(addr);
    if (!rt) {
        RARE_LOG_INFO(g_logger) << "connect " << *addr << " failed";
        return;
    }

    rare::http::HttpConnection::ptr conn(new rare::http::HttpConnection(sock));
    rare::http::HttpRequest::ptr req(new rare::http::HttpRequest);
    req->setPath("/");
    req->setHeader("host", "www.baidu.com");
    req->setHeader("chen", "wang");
    RARE_LOG_INFO(g_logger) << "req:" << std::endl << *req;

    conn->sendRequest(req);
    auto rsp = conn->recvResponse();

    if (!rsp) {
        RARE_LOG_INFO(g_logger) << "recv response error";
        return;
    }
    RARE_LOG_INFO(g_logger) << "rsp:" << std::endl << *rsp;

    std::ofstream ofs("rsp.dat");
    ofs << *rsp;

    RARE_LOG_INFO(g_logger) << "=========================";

    auto r = rare::http::HttpConnection::DoGet("http://www.baidu.com/", 300);
    RARE_LOG_INFO(g_logger) << "result=" << r->result << " error=" << r->error
                            << " rsp=" << (r->response ? r->response->toString() : "");

    RARE_LOG_INFO(g_logger) << "=========================";
    test_pool();
}

void test_https() {
    auto r = rare::http::HttpConnection::DoGet(
            "http://www.baidu.com/", 300,
            {{"Accept-Encoding", "gzip, deflate, br"}, {"Connection", "keep-alive"}, {"User-Agent", "curl/7.29.0"}});
    RARE_LOG_INFO(g_logger) << "result=" << r->result << " error=" << r->error
                            << " rsp=" << (r->response ? r->response->toString() : "");

    // rare::http::HttpConnectionPool::ptr pool(new rare::http::HttpConnectionPool(
    //             "www.baidu.com", "", 80, false, 10, 1000 * 30, 5));
    auto pool = rare::http::HttpConnectionPool::Create("https://www.baidu.com", "", 10, 1000 * 30, 5);
    rare::IOManager::GetThis()->addTimer(
            1000,
            [pool]() {
                auto r = pool->doGet("/", 3000,
                                     {{"Accept-Encoding", "gzip, deflate, br"}, {"User-Agent", "curl/7.29.0"}});
                RARE_LOG_INFO(g_logger) << r->toString();
            },
            true);
}

void test_data() {
    rare::Address::ptr addr = rare::Address::LookupAny("www.baidu.com:80");
    auto sock = rare::Socket::CreateTCP(addr);

    sock->connect(addr);
    const char buff[] =
            "GET / HTTP/1.1\r\n"
            "connection: close\r\n"
            "Accept-Encoding: gzip, deflate, br\r\n"
            "Host: www.baidu.com\r\n\r\n";
    sock->send(buff, sizeof(buff));

    std::string line;
    line.resize(1024);

    std::ofstream ofs("http.dat", std::ios::binary);
    int total = 0;
    int len = 0;
    while ((len = sock->recv(&line[0], line.size())) > 0) {
        total += len;
        ofs.write(line.c_str(), len);
    }
    std::cout << "total: " << total << " tellp=" << ofs.tellp() << std::endl;
    ofs.flush();
}

void test_parser() {
    std::ifstream ifs("http.dat", std::ios::binary);
    std::string content;
    std::string line;
    line.resize(1024);

    int total = 0;
    while (!ifs.eof()) {
        ifs.read(&line[0], line.size());
        content.append(&line[0], ifs.gcount());
        total += ifs.gcount();
    }

    std::cout << "length: " << content.size() << " total: " << total << std::endl;
    rare::http::HttpResponseParser parser;
    size_t nparse = parser.execute(&content[0], content.size(), false);
    std::cout << "finish: " << parser.isFinished() << std::endl;
    content.resize(content.size() - nparse);
    std::cout << "rsp: " << *parser.getData() << std::endl;

    auto& client_parser = parser.getParser();
    std::string body;
    int cl = 0;
    do {
        size_t nparse = parser.execute(&content[0], content.size(), true);
        std::cout << "content_len: " << client_parser.content_len << " left: " << content.size() << std::endl;
        cl += client_parser.content_len;
        content.resize(content.size() - nparse);
        body.append(content.c_str(), client_parser.content_len);
        content = content.substr(client_parser.content_len + 2);
    } while (!client_parser.chunks_done);

    std::cout << "total: " << body.size() << " content:" << cl << std::endl;

    rare::ZlibStream::ptr stream = rare::ZlibStream::CreateGzip(false);
    stream->write(body.c_str(), body.size());
    stream->flush();

    body = stream->getResult();

    std::ofstream ofs("http.txt");
    ofs << body;
}

int main(int argc, char** argv) {
    rare::IOManager iom(2);
    // iom.schedule(run);
    iom.schedule(run);
    std::shared_ptr<rare::FileLogAppender> file = std::make_shared<rare::FileLogAppender>("file.log");

    g_logger->addAppender(file);
    return 0;
}
