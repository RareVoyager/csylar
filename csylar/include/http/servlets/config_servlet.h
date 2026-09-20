/*************************************************
 * 描述:
 *
 * File: config_servlet.h
 * Author: Rare
 * Date: 2026/09/18-18:06
 * Update:
 * ************************************************/
#ifndef __RARE_CONFIG_SERVLET_H__
#define __RARE_CONFIG_SERVLET_H__
#include "http/servlet.h"
#include "utils/json_util.h"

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