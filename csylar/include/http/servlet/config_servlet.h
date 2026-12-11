/*************************************************
 * 描述:
 *
 * File: config_servlet.h
 * Author: Rare
 * Date: 2026/12/11-14:02
 * Update:
 * ************************************************/
#ifndef __RARE_CONFIG_SERVLET_H__
#define __RARE_CONFIG_SERVLET_H__

#include <cstdint>

#include "http/http_session.h"
#include "http/servlet.h"

namespace rare {
    namespace http {
        class ConfigServlet : public Servlet {
        public:
            ConfigServlet();
            virtual int32_t handle(HttpRequest::ptr request, HttpResponse::ptr response,
                                   HttpSession::ptr session) override;
        };
    }// namespace http
}// namespace rare

#endif