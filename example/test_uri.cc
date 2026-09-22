/*************************************************
 * 描述: uri测试
 *
 * File: test_uri.cc
 * Author: Rare
 * Date: 2026/09/22-14:21
 * Update:
 * ************************************************/

#include "logger.h"
#include "uri.h"
#include "util.h"

static auto g_logger = RARE_LOG_NAME("info");
int main(int argc, char** argv) {
    rare::Uri::ptr uri = rare::Uri::Create("https://chunyujin.top/");
    RARE_LOG_DEBUG(g_logger) << uri->toString();
    RARE_LOG_DEBUG(g_logger) << uri->getFragment();
    auto addr = uri->createAddress();
    // Address 重载了 << 运算符
    RARE_LOG_DEBUG(g_logger) << *addr;

    return 0;
}