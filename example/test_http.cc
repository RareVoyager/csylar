/*************************************************
 * 描述: http模块测试
 *
 * File: test_http.cc
 * Author: Rare
 * Date: 2026/09/23-17:54
 * Update:
 * ************************************************/

#include <iostream>

#include "http/http.h"

void test_request() {
    rare::http::HttpRequest::ptr request(new rare::http::HttpRequest);
    request->setHeader("host", "www.baidu.com");
    request->setBody("hello rare");
    request->dump(std::cout) << std::endl;
}

void test_response() {
    rare::http::HttpResponse::ptr response(new rare::http::HttpResponse);
    response->setHeader("X-X", "rare");
    response->setBody("hello rare");
    response->setStatus(rare::http::HttpStatus(400));
    response->setClose(false);
    response->setCookie("key", "100", time(0), "\\rare", "www.baidu.com", true);
    response->dump(std::cout) << std::endl;
}

int main() {
    test_request();
    test_response();
    return 0;
}