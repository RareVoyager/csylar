/*************************************************
 * 描述: HTTP服务器封装
 *
 * File: http_server.h
 * Author: Rare
 * Date: 2026/09/17-17:40
 * Update:
 * ************************************************/
#ifndef __RARE_HTTP_SERVER_H__
#define __RARE_HTTP_SERVER_H__


#include <memory>

#include "http/servlet.h"
#include "iomanager.h"
// Stage 2+: management endpoints; not part of the stage-1 HTTP server.
// #include "servlets/config_servlet.h"
// #include "servlets/status_servlet.h"
#include "tcp_server.h"

namespace rare {
    namespace http {
        class HttpServer : public TcpServer {
        public:
            /// 智能指针类型
            typedef std::shared_ptr<HttpServer> ptr;

            /**
             * @brief 构造函数
             * @param[in] keepalive 是否长连接
             * @param[in] worker 工作调度器
             * @param[in] accept_worker 接收连接调度器
             */
            HttpServer(bool keepalive = false, rare::IOManager* worker = rare::IOManager::GetThis(),
                       rare::IOManager* io_worker = rare::IOManager::GetThis(),
                       rare::IOManager* accept_worker = rare::IOManager::GetThis());

            /**
             * @brief 获取ServletDispatch
             */
            ServletDispatch::ptr getServletDispatch() const {
                return m_dispatch;
            }

            /**
             * @brief 设置ServletDispatch
             */
            void setServletDispatch(ServletDispatch::ptr v) {
                m_dispatch = v;
            }

            virtual void setName(const std::string& v) override;

        protected:
            virtual void handleClient(Socket::ptr client) override;

        private:
            /// 是否支持长连接
            bool m_isKeepalive;
            /// Servlet分发器
            ServletDispatch::ptr m_dispatch;
        };
    }// namespace http
}// namespace rare

#endif
