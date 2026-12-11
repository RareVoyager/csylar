/*************************************************
 * 描述:
 *
 * File: status_servlet.h
 * Author: Rare
 * Date: 2026/12/11-14:11
 * Update:
 * ************************************************/
#ifndef __RARE_STATUS_SERVLET_H__
#define __RARE_STATUS_SERVLET_H__


#include <cstdint>

#include "http/http_session.h"
#include "http/servlet.h"

namespace rare {
    namespace http {
        class StatusServlet : public Servlet {
        public:
            StatusServlet();
            virtual int32_t handle(HttpRequest::ptr request, HttpResponse::ptr response,
                                   HttpSession::ptr session) override;
        };
    }// namespace http
}// namespace rare

#endif