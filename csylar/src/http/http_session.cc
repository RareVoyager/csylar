#include "http/http_session.h"

namespace rare {
    namespace http {
        HttpSession::HttpSession(Socket::ptr sock, bool owner) : SocketStream(sock, owner) {
        }
        HttpRequest::ptr HttpSession::recvRequest() {
            // 创建 httpRequestParser
            // HttpRequestParser::ptr parser(new HttpRequestParser);
        }
        int HttpSession::sendResponse(HttpResponse::ptr rsp) {
            std::stringstream ss;
            ss << *rsp;
            std::string data = ss.str();
            return writeFixSize(data.c_str(), data.size());
        }
    }// namespace http
}// namespace rare