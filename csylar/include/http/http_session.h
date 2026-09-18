/*************************************************
 * 描述: HTTPSession封装
 *
 * File: http_session.h
 * Author: Rare
 * Date: 2026/09/17-17:42
 * Update:
 * ************************************************/
#ifndef __RARE_HTTP_SESSION_H__
#define __RARE_HTTP_SESSION_H__

#include "http/http.h"
#include "http/http_parser.h"
#include "socket.h"
#include "streams/socket_stream.h"

/**
 * @brief HttpSession封装
 */
namespace rare {
    namespace http {
        class HttpSession : public SocketStream {
        public:
            typedef std::shared_ptr<HttpSession> ptr;

            /**
             * @brief 构造函数
             * @param[in] sock Socket类型
             * @param[in] owner 是否托管
             */
            HttpSession(Socket::ptr sock, bool owner = true);

            /**
             * @brief 接收HTTP请求
             */
            HttpRequest::ptr recvRequest();

            /**
             * @brief 发送HTTP响应
             * @param[in] rsp HTTP响应
             * @return >0 发送成功
             *         =0 对方关闭
             *         <0 Socket异常
             */
            int sendResponse(HttpResponse::ptr rsp);
        };
    }// namespace http
}// namespace rare
#endif