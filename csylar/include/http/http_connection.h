/*************************************************
 * 描述:
 *
 * File: http_connection.h
 * Author: Rare
 * Date: 2026/09/22-00:26
 * Update:
 * ************************************************/
#ifndef __RARE_ZLIB_STREAM_H__
#define __RARE_ZLIB_STREAM_H__

#include <list>
#include <vector>

#include "http/http.h"
#include "streams/socket_stream.h"
#include "streams/zlib_stream.h"

namespace rare {
    namespace http {
        struct HttpResult {
            typedef std::shared_ptr<HttpResult> ptr;
            enum class Error {
                OK = 0,                     // 成功，无错误
                INVALID_URL = 1,            // URL 非法或 URL 解析失败
                INVALID_HOST = 2,           // 主机地址无效或域名解析失败
                CONNECT_FAIL = 3,           // 连接服务器失败
                SEND_CLOSE_BY_PEER = 4,     // 发送数据时对端已关闭连接
                SEND_SOCKET_ERROR = 5,      // Socket 发送数据时发生错误
                TIMEOUT = 6,                // 连接、发送或接收操作超时
                CREATE_SOCKET_ERROR = 7,    // 创建 Socket 失败
                POOL_GET_CONNECTION = 8,    // 从连接池获取连接失败
                POOL_INVALID_CONNECTION = 9,// 从连接池获取到的连接已失效
            };
        };
    }// namespace http
}// namespace rare

#endif