/*************************************************
 * 描述:
 *
 * File: http_connection.h
 * Author: Rare
 * Date: 2026/09/22-00:26
 * Update:
 * ************************************************/
#ifndef __RARE_HTTP_CONNECTION_H__
#define __RARE_HTTP_CONNECTION_H__

#include <list>
#include <string>
#include <vector>

#include "http/http.h"
#include "http/http_parser.h"
#include "logger.h"
#include "streams/socket_stream.h"
#include "streams/zlib_stream.h"
#include "uri.h"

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
            HttpResult(int _result, HttpResponse::ptr _response, const std::string& _error)
                : result(_result),
                  response(_response),
                  error(_error) {
            }
            /// @brief 错误码
            int result;
            /// @brief Http响应结构体
            HttpResponse::ptr response;
            /// @brief 错误描述
            std::string error;
            std::string toString() const;
        };

        class HttpConnection : public SocketStream {
            friend class HttpConnectionPool;

        public:
            typedef std::shared_ptr<HttpConnection> ptr;
            /**
             * @brief 发送HTTP的GET请求
             * @param[in] url 请求的url
             * @param[in] timeout_ms 超时时间(毫秒)
             * @param[in] headers HTTP请求头部参数
             * @param[in] body 请求消息体
             * @return 返回HTTP结果结构体
             */
            static HttpResult::ptr DoGet(const std::string& url, uint64_t timeout_ms,
                                         const std::map<std::string, std::string>& headers = {},
                                         const std::string& body = "");
            /**
             * @brief 发送HTTP的GET请求
             * @param[in] uri URI结构体
             * @param[in] timeout_ms 超时时间(毫秒)
             * @param[in] headers HTTP请求头部参数
             * @param[in] body 请求消息体
             * @return 返回HTTP结果结构体
             */
            static HttpResult::ptr DoGet(Uri::ptr uri, uint64_t timeout_ms,
                                         const std::map<std::string, std::string>& headers = {},
                                         const std::string& body = "");
            /**
             * @brief 发送HTTP的POST请求
             * @param[in] url 请求的url
             * @param[in] timeout_ms 超时时间(毫秒)
             * @param[in] headers HTTP请求头部参数
             * @param[in] body 请求消息体
             * @return 返回HTTP结果结构体
             */
            static HttpResult::ptr DoPost(const std::string& url, uint64_t timeout_ms,
                                          const std::map<std::string, std::string>& headers = {},
                                          const std::string& body = "");
            /**
             * @brief 发送HTTP的POST请求
             * @param[in] uri URI结构体
             * @param[in] timeout_ms 超时时间(毫秒)
             * @param[in] headers HTTP请求头部参数
             * @param[in] body 请求消息体
             * @return 返回HTTP结果结构体
             */
            static HttpResult::ptr DoPost(Uri::ptr uri, uint64_t timeout_ms,
                                          const std::map<std::string, std::string>& headers = {},
                                          const std::string& body = "");
            /**
             * @brief 发送HTTP请求
             * @param[in] method 请求类型
             * @param[in] uri 请求的url
             * @param[in] timeout_ms 超时时间(毫秒)
             * @param[in] headers HTTP请求头部参数
             * @param[in] body 请求消息体
             * @return 返回HTTP结果结构体
             */
            static HttpResult::ptr DoRequest(HttpMethod method, const std::string& url, uint64_t timeout_ms,
                                             const std::map<std::string, std::string>& headers = {},
                                             const std::string& body = "");
            /**
             * @brief 发送HTTP请求
             * @param[in] method 请求类型
             * @param[in] uri URI结构体
             * @param[in] timeout_ms 超时时间(毫秒)
             * @param[in] headers HTTP请求头部参数
             * @param[in] body 请求消息体
             * @return 返回HTTP结果结构体
             */
            static HttpResult::ptr DoRequest(HttpMethod method, Uri::ptr uri, uint64_t timeout_ms,
                                             const std::map<std::string, std::string>& headers = {},
                                             const std::string& body = "");
            /**
             * @brief 发送HTTP请求
             * @param[in] req 请求结构体
             * @param[in] uri URI结构体
             * @param[in] timeout_ms 超时时间(毫秒)
             * @return 返回HTTP结果结构体
             */
            static HttpResult::ptr DoRequest(HttpRequest::ptr req, Uri::ptr uri, uint64_t timeout_ms);
            /**
             * @brief 构造函数
             * @param[in] sock Socket类
             * @param[in] owner 是否掌握所有权
             */
            HttpConnection(Socket::ptr sock, bool owern = true);
            ~HttpConnection();

            /// @brief 接收Http响应
            HttpResponse::ptr recvResponse();

            /// @brief 发送Http请求
            int sendRequest(HttpRequest::ptr request);

        private:
            uint64_t m_createTime = 0;
            uint64_t m_request = 0;
        };


        class HttpConnectionPool {
        public:
            typedef std::shared_ptr<HttpConnectionPool> ptr;
            typedef Mutex MutexType;

            static HttpConnectionPool::ptr Create(const std::string& uri, const std::string& vhost, uint32_t max_size,
                                                  uint32_t max_alive_time, uint32_t max_request);

            HttpConnectionPool(const std::string& host, const std::string& vhost, uint16_t port, bool is_https,
                               uint32_t max_size, uint32_t max_alive_time, uint32_t max_request);

            HttpConnection::ptr getConnection();

            /**
             * @brief 发送HTTP的GET请求
             * @param[in] url 请求的url
             * @param[in] timeout_ms 超时时间(毫秒)
             * @param[in] headers HTTP请求头部参数
             * @param[in] body 请求消息体
             * @return 返回HTTP结果结构体
             */
            HttpResult::ptr doGet(const std::string& url, uint64_t timeout_ms,
                                  const std::map<std::string, std::string>& headers = {}, const std::string& body = "");

            /**
             * @brief 发送HTTP的GET请求
             * @param[in] uri URI结构体
             * @param[in] timeout_ms 超时时间(毫秒)
             * @param[in] headers HTTP请求头部参数
             * @param[in] body 请求消息体
             * @return 返回HTTP结果结构体
             */
            HttpResult::ptr doGet(Uri::ptr uri, uint64_t timeout_ms,
                                  const std::map<std::string, std::string>& headers = {}, const std::string& body = "");

            /**
             * @brief 发送HTTP的POST请求
             * @param[in] url 请求的url
             * @param[in] timeout_ms 超时时间(毫秒)
             * @param[in] headers HTTP请求头部参数
             * @param[in] body 请求消息体
             * @return 返回HTTP结果结构体
             */
            HttpResult::ptr doPost(const std::string& url, uint64_t timeout_ms,
                                   const std::map<std::string, std::string>& headers = {},
                                   const std::string& body = "");

            /**
             * @brief 发送HTTP的POST请求
             * @param[in] uri URI结构体
             * @param[in] timeout_ms 超时时间(毫秒)
             * @param[in] headers HTTP请求头部参数
             * @param[in] body 请求消息体
             * @return 返回HTTP结果结构体
             */
            HttpResult::ptr doPost(Uri::ptr uri, uint64_t timeout_ms,
                                   const std::map<std::string, std::string>& headers = {},
                                   const std::string& body = "");
            /**
             * @brief 发送HTTP请求
             * @param[in] method 请求类型
             * @param[in] uri 请求的url
             * @param[in] timeout_ms 超时时间(毫秒)
             * @param[in] headers HTTP请求头部参数
             * @param[in] body 请求消息体
             * @return 返回HTTP结果结构体
             */
            HttpResult::ptr doRequest(HttpMethod method, const std::string& url, uint64_t timeout_ms,
                                      const std::map<std::string, std::string>& headers = {},
                                      const std::string& body = "");
            /**
             * @brief 发送HTTP请求
             * @param[in] method 请求类型
             * @param[in] uri URI结构体
             * @param[in] timeout_ms 超时时间(毫秒)
             * @param[in] headers HTTP请求头部参数
             * @param[in] body 请求消息体
             * @return 返回HTTP结果结构体
             */
            HttpResult::ptr doRequest(HttpMethod method, Uri::ptr uri, uint64_t timeout_ms,
                                      const std::map<std::string, std::string>& headers = {},
                                      const std::string& body = "");
            /**
             * @brief 发送HTTP请求
             * @param[in] req 请求结构体
             * @param[in] timeout_ms 超时时间(毫秒)
             * @return 返回HTTP结果结构体
             */
            HttpResult::ptr doRequest(HttpRequest::ptr req, uint64_t timeout_ms);

        private:
            static void ReleasePtr(HttpConnection* ptr, HttpConnectionPool* pool);

        private:
            std::string m_host;
            std::string m_vhost;
            bool m_isHttps;
            uint16_t m_port;
            uint32_t m_maxSize;
            uint32_t m_maxAliveTime;
            uint32_t m_maxRequest;

            MutexType m_mutex;
            std::list<HttpConnection*> m_conns;
            std::atomic<int32_t> m_total = {0};
        };

    }// namespace http
}// namespace rare

#endif