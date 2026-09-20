/*************************************************
 * 描述:
 *
 * File: status_servlet.h
 * Author: Rare
 * Date: 2026/09/18-18:06
 * Update:
 * ************************************************/
#ifndef __RARE_STATUS_SERVLET_H__
#define __RARE_STATUS_SERVLET_H__
#include <vector>

#include "http/servlet.h"
#include "module.h"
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