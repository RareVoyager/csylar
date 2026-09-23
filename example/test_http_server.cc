/*************************************************
 * 描述: http_server 测试
 *
 * File: test_http_server.cc
 * Author: Rare
 * Date: 2026/09/23-18:47
 * Update:
 * ************************************************/

#include "http/http_server.h"
#include "logger.h"


static auto g_logger = RARE_LOG_NAME("test");


void run() {
    rare::http::HttpServer::ptr server(new rare::http::HttpServer(true));
    rare::Address::ptr addr1 = rare::Address::LookupAnyIPAddress("0.0.0.0:8020");
    rare::Address::ptr addr2 = rare::Address::LookupAnyIPAddress("127.0.0.1:8030");
    std::vector<rare::Address::ptr> addr, fail;
    addr.push_back(addr1);
    addr.push_back(addr2);
    server->setName("chenanqi/1.0.0");
    while (!server->bind(addr, fail)) {
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
    auto sd = server->getServletDispatch();
    sd->addServlet("/rare/xx", [](rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                                  rare::http::HttpSession::ptr session) {
        res->setBody(req->toString());
        return 0;
    });

    sd->addGlobServlet("/rare/*", [](rare::http::HttpRequest::ptr req, rare::http::HttpResponse::ptr res,
                                     rare::http::HttpSession::ptr session) {
        res->setBody("Glob:\r\n" + req->toString() + "\r\n" + res->toString());
        return 0;
    });
    server->start();
}
int main() {
    rare::IOManager iom(2);
    iom.schedule(run);
    return 0;
}