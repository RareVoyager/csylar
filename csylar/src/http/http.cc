#include "http/http.h"

namespace rare {
    namespace http {
        /// @brief marco会生成所有的if语句用来判断
        /// @param m 待比较字符串
        /// @return Http方法
        HttpMethod StringToHttpMethod(const std::string& m) {
#define XX(num, name, string)             \
    if (strcmp(string, m.c_str()) == 0) { \
        return HttpMethod::name;          \
    }
#include "http/http_method.def"
#undef XX
            return HttpMethod::INVALID_METHOD;
        }

        /// @brief marco会生成所有的if语句用来判断
        /// @param m 待比较字符串
        /// @return Http方法
        HttpMethod CharsToHttpMethod(const char* m) {
#define XX(num, name, string)                      \
    if (strncmp(string, m, strlen(string)) == 0) { \
        return HttpMethod::name;                   \
    }
#include "http/http_method.def"
#undef XX
            return HttpMethod::INVALID_METHOD;
        }

        /// @brief 将方法名写入到一个字符串数组里
        static const char* s_method_string[] = {
#define XX(num, name, string) string,
#include "http/http_method.def"
#undef XX
        };


        const char* HttpMethodToString(const HttpMethod& m) {
            uint32_t idx = static_cast<uint32_t>(m);
            if (idx >= sizeof(s_method_string) / sizeof(s_method_string[0])) {
                return "<unknown>";
            }
            return s_method_string[idx];
        }


        const char* HttpStatusToString(const HttpStatus& s) {
            switch (s) {
#define XX(code, name, msg) \
    case HttpStatus::name:  \
        return msg;
#include "http/http_status.def"
#undef XX
            default:
                return "<unknown>";
            }
        }

        std::ostream& operator<<(std::ostream& os, const HttpRequest& req) {
            return req.dump(os);
        }

        std::ostream& operator<<(std::ostream& os, const HttpResponse& rsp) {
            return rsp.dump(os);
        }

        // strcasecmp() 是 POSIX 提供的 C 字符串比较函数，用于“忽略大小写”比较两个以 \0 结尾的字符串。
        bool CaseInsensitiveLess::operator()(const std::string& lhs, const std::string& rhs) const {
            return strcasecmp(lhs.c_str(), rhs.c_str()) < 0;
        }

        HttpRequest::HttpRequest(uint8_t version, bool close)
            : m_method(HttpMethod::GET),
              m_version(version),
              m_close(close),
              m_websocket(false),
              m_parserParamFlag(0),
              m_path("/") {
        }
        std::shared_ptr<HttpResponse> HttpRequest::createResponse() {
            HttpResponse::ptr rsp(new HttpResponse(getVersion(), isClose()));
            return rsp;
        }
        std::string HttpRequest::getHeader(const std::string& key, const std::string& def) const {
            auto it = m_headers.find(key);
            return it == m_headers.end() ? def : it->second;
        }
        std::string HttpRequest::getParam(const std::string& key, const std::string& def) {
            initQueryParam();
            initBodyParam();
            auto it = m_params.find(key);
            return it == m_params.end() ? def : it->second;
        }
        std::string HttpRequest::getCookie(const std::string& key, const std::string& def) {
            initCookies();
            auto it = m_cookies.find(key);
            return it == m_cookies.end() ? def : it->second;
        }
        void HttpRequest::setHeader(const std::string& key, const std::string& val) {
            m_headers[key] = val;
        }
        void HttpRequest::setParam(const std::string& key, const std::string& val) {
            m_params[key] = val;
        }

        void HttpRequest::setCookie(const std::string& key, const std::string& val) {
            m_cookies[key] = val;
        }
        void HttpRequest::delHeader(const std::string& key) {
            m_headers.erase(key);
        }

        void HttpRequest::delParam(const std::string& key) {
            m_params.erase(key);
        }

        void HttpRequest::delCookie(const std::string& key) {
            m_cookies.erase(key);
        }

        bool HttpRequest::hasHeader(const std::string& key, std::string* val) {
            auto it = m_headers.find(key);
            if (it == m_headers.end()) {
                return false;
            }
            if (val) {
                *val = it->second;
            }
            return true;
        }

        bool HttpRequest::hasParam(const std::string& key, std::string* val) {
            initQueryParam();
            initBodyParam();
            auto it = m_params.find(key);
            if (it == m_params.end()) {
                return false;
            }
            if (val) {
                *val = it->second;
            }
            return true;
        }

        bool HttpRequest::hasCookie(const std::string& key, std::string* val) {
            initCookies();
            auto it = m_cookies.find(key);
            if (it == m_cookies.end()) {
                return false;
            }
            if (val) {
                *val = it->second;
            }
            return true;
        }

        std::ostream& HttpRequest::dump(std::ostream& os) const {
            // GET /uri HTTP/1.1
            // Host: wwww.sylar.top
            //
            //
            os << HttpMethodToString(m_method) << " " << m_path << (m_query.empty() ? "" : "?") << m_query
               << (m_fragment.empty() ? "" : "#") << m_fragment << " HTTP/" << ((uint32_t)(m_version >> 4)) << "."
               << ((uint32_t)(m_version & 0x0F)) << "\r\n";
            if (!m_websocket) {
                os << "connection: " << (m_close ? "close" : "keep-alive") << "\r\n";
            }
            for (auto& i: m_headers) {
                if (!m_websocket && strcasecmp(i.first.c_str(), "connection") == 0) {
                    continue;
                }
                os << i.first << ": " << i.second << "\r\n";
            }

            if (!m_body.empty()) {
                os << "content-length: " << m_body.size() << "\r\n\r\n" << m_body;
            } else {
                os << "\r\n";
            }
            return os;
        }

        std::string HttpRequest::toString() const {
            std::stringstream ss;
            dump(ss);
            return ss.str();
        }

        void HttpRequest::init() {
            std::string conn = getHeader("connection");
            if (!conn.empty()) {
                // 请求处理完成后，不关闭 TCP 连接
                if (strcasecmp(conn.c_str(), "keep-alive") == 0) {
                    m_close = false;
                } else {
                    m_close = true;
                }
            }
        }

        void HttpRequest::initParam() {
            initQueryParam();
            initBodyParam();
            initCookies();
        }

        /**
         * @brief 解析参数
         * @param str 请求参数
         * @param m map容器
         * @param flag 查找的符号
         * @param trim 函数
         */
#define PARSE_PARAM(str, m, flag, trim)                                                            \
    size_t pos = 0;                                                                                \
    do {                                                                                           \
        size_t last = pos;                                                                         \
        pos = str.find('=', pos);                                                                  \
        if (pos == std::string::npos) {                                                            \
            break;                                                                                 \
        }                                                                                          \
        size_t key = pos;                                                                          \
        pos = str.find(flag, pos);                                                                 \
        m.insert(std::make_pair(trim(str.substr(last, key - last)),                                \
                                rare::StringUtil::UrlDecode(str.substr(key + 1, pos - key - 1)))); \
        if (pos == std::string::npos) {                                                            \
            break;                                                                                 \
        }                                                                                          \
        ++pos;                                                                                     \
    } while (true)

        void HttpRequest::initQueryParam() {
            // 说明已经查询过了
            if (m_parserParamFlag & 0x1) {
                return;
            }
            //  m.insert(std::make_pair(trim(str.substr(last, key - last))));
            PARSE_PARAM(m_query, m_params, '&', );
            m_parserParamFlag |= 1;
        }// namespace rare

        void HttpRequest::initBodyParam() {
            if (m_parserParamFlag & 0x2) {
                return;
            }
            std::string content_type = getHeader("content-type");
            // strcasestr() 用来在一个 C 字符串中，忽略大小写地查找另一个子字符串。找到了会返回匹配位置的指针
            if (strcasestr(content_type.c_str(), "application/x-www-form-urlencoded") == nullptr) {
                m_parserParamFlag |= 0x2;
                return;
            }
            PARSE_PARAM(m_body, m_params, '&', );
            m_parserParamFlag |= 2;
        }

        void HttpRequest::initCookies() {
            if (m_parserParamFlag & 0x4) {
                return;
            }
            std::string cookie = getHeader("cookie");
            if (cookie.empty()) {
                m_parserParamFlag |= 0x4;
                return;
            }
            PARSE_PARAM(cookie, m_cookies, ';', rare::StringUtil::Trim);
            m_parserParamFlag |= 4;
        }

        HttpResponse::HttpResponse(uint8_t version, bool close)
            : m_status(HttpStatus::OK),
              m_version(version),
              m_close(close),
              m_websocket(false) {
        }

        std::string HttpResponse::getHeader(const std::string& key, const std::string& def) const {
            auto it = m_headers.find(key);
            return it == m_headers.end() ? def : it->second;
        }

        void HttpResponse::setHeader(const std::string& key, const std::string& val) {
            m_headers[key] = val;
        }

        void HttpResponse::delHeader(const std::string& key) {
            m_headers.erase(key);
        }

        std::ostream& HttpResponse::dump(std::ostream& os) const {
            os << "HTTP/" << ((uint32_t)(m_version >> 4)) << "." << ((uint32_t)(m_version & 0x0F)) << " "
               << (uint32_t)m_status << " " << (m_reason.empty() ? HttpStatusToString(m_status) : m_reason) << "\r\n";

            for (auto& i: m_headers) {
                if (!m_websocket && strcasecmp(i.first.c_str(), "connection") == 0) {
                    continue;
                }
                os << i.first << ": " << i.second << "\r\n";
            }
            for (auto& i: m_cookies) {
                os << "Set-Cookie: " << i << "\r\n";
            }
            if (!m_websocket) {
                os << "connection: " << (m_close ? "close" : "keep-alive") << "\r\n";
            }
            if (!m_body.empty()) {
                os << "content-length: " << m_body.size() << "\r\n\r\n" << m_body;
            } else if (!m_websocket && m_status != HttpStatus::NO_CONTENT && m_status != HttpStatus::NOT_MODIFIED &&
                       ((uint32_t)m_status < 100 || (uint32_t)m_status >= 200)) {
                os << "content-length: 0\r\n\r\n";
            } else {
                os << "\r\n";
            }
            return os;
        }

        std::string HttpResponse::toString() const {
            std::stringstream ss;
            dump(ss);
            return ss.str();
        }

        void HttpResponse::setRedirect(const std::string& uri) {
            m_status = HttpStatus::FOUND;
            setHeader("Location", uri);
        }

        void HttpResponse::setCookie(const std::string& key, const std::string& val, time_t expired,
                                     const std::string& path, const std::string& domain, bool secure) {
            std::stringstream ss;
            ss << key << "=" << val;
            if (expired > 0) {
                // 星期, 日 月 年 时:分:秒
                ss << ";expires=" << rare::Time2Str(expired, "%a, %d %b %Y %H:%M:%S") << " GMT";
            }
            if (!domain.empty()) {
                ss << ";domain=" << domain;
            }
            if (!path.empty()) {
                ss << ";path=" << path;
            }
            if (secure) {
                ss << ";secure";
            }
            m_cookies.push_back(ss.str());
        }

    }// namespace http
}// namespace rare