/*************************************************
 * 描述: http模块测试
 *
 * File: test_http.cc
 * Author: Rare
 * Date: 2026/09/23-17:54
 * Update:
 * ************************************************/

#include <iostream>
#include <sstream>

#include "http/http.h"
#include "logger.h"
static auto g_logger = RARE_LOG_NAME("test");

void test_request() {
    rare::http::HttpRequest::ptr request(new rare::http::HttpRequest);
    request->setHeader("host", "www.baidu.com");
    request->setHeader("language", "english");
    request->setBody("hello rare");
    std::stringstream ss;
    request->dump(ss);
    RARE_LOG_DEBUG(g_logger) << ss.str();
}

void test_response() {
    rare::http::HttpResponse::ptr response(new rare::http::HttpResponse);
    response->setHeader("X-X", "rare");
    response->setBody("hello rare");
    response->setStatus(rare::http::HttpStatus(400));
    response->setClose(false);
    response->setCookie("key", "100", time(0), "\\rare", "www.baidu.com", true);
    response->setCookie("vvv", "aaa", time(0), "\\chenanqi", "www.rarevoayger.com", false);

    std::stringstream ss;
    response->dump(ss);
    RARE_LOG_DEBUG(g_logger) << ss.str();
}

int main() {
    test_request();
    test_response();
    return 0;
}