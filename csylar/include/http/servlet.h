/*************************************************
 * 描述: Servlet封装
 *
 * File: servlet.h
 * Author: Rare
 * Date: 2026/09/18-16:53
 * Update:
 * ************************************************/
#ifndef __RARE_SERVLET_H__
#define __RARE_SERVLET_H__
#include <fnmatch.h>

#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

#include "http/http.h"
#include "http/http_session.h"
#include "thread/mutex.h"

namespace rare {
    namespace http {
        /**
         * @brief Servlet 纯虚基类
         */
        class Servlet {
        public:
            /// 智能指针类型定义
            typedef std::shared_ptr<Servlet> ptr;

            /**
             * @brief 构造函数
             * @param[in] name 名称
             */
            Servlet(const std::string& name) : m_name(name) {
            }

            /**
             * @brief 析构函数
             */
            virtual ~Servlet() = default;

            /**
             * @brief 处理请求
             * @param[in] request HTTP请求
             * @param[in] response HTTP响应
             * @param[in] session HTTP连接
             * @return 是否处理成功
             */
            virtual int32_t handle(rare::http::HttpRequest::ptr request, rare::http::HttpResponse::ptr response,
                                   rare::http::HttpSession::ptr session) = 0;

            /**
             * @brief 返回Servlet名称
             */
            const std::string& getName() const {
                return m_name;
            }

        protected:
            /// 名称
            std::string m_name;
        };

        /**
         * @brief 函数式Servlet
         */
        class FunctionServlet : public Servlet {
        public:
            typedef std::shared_ptr<FunctionServlet> ptr;
            typedef std::function<int32_t(HttpRequest::ptr, HttpResponse::ptr, HttpSession::ptr)> callback;

            FunctionServlet(callback cb);

            virtual int32_t handle(HttpRequest::ptr request, HttpResponse::ptr response,
                                   HttpSession::ptr session) override;

        private:
            /// @brief 回调函数
            callback m_cb;
        };

        // Stage 2+: dynamic servlet creator layer. Stage 1 stores Servlet directly.
#if 0
        class IServletCreator {
        public:
            typedef std::shared_ptr<IServletCreator> ptr;
            virtual ~IServletCreator() = default;
            virtual Servlet::ptr get() const = 0;
            virtual std::string getName() const = 0;
        };

        class HoldServletCreator : public IServletCreator {
        public:
            typedef std::shared_ptr<HoldServletCreator> ptr;
            HoldServletCreator(Servlet::ptr slt) : m_servlet(slt) {
            }

            Servlet::ptr get() const override {
                return m_servlet;
            }

            std::string getName() const override {
                return m_servlet->getName();
            }

        private:
            Servlet::ptr m_servlet;
        };

        template<class T>
        class ServletCreator : public IServletCreator {
        public:
            typedef std::shared_ptr<ServletCreator> ptr;

            ServletCreator() {
            }

            Servlet::ptr get() const override {
                return Servlet::ptr(new T);
            }

            std::string getName() const override {
                return TypeToName<T>();
            }
        };
#endif

        /**
         * @brief Servlet分发器
         */
        class ServletDispatch : public Servlet {
        public:
            /// 智能指针类型定义
            typedef std::shared_ptr<ServletDispatch> ptr;
            /// 读写锁类型定义
            typedef RWMutex RWMutexType;

            /**
             * @brief 构造函数
             */
            ServletDispatch();
            virtual int32_t handle(rare::http::HttpRequest::ptr request, rare::http::HttpResponse::ptr response,
                                   rare::http::HttpSession::ptr session) override;

            /**
             * @brief 添加servlet
             * @param[in] uri uri
             * @param[in] slt serlvet
             */
            void addServlet(const std::string& uri, Servlet::ptr slt);

            /**
             * @brief 添加servlet
             * @param[in] uri uri
             * @param[in] cb FunctionServlet回调函数
             */
            void addServlet(const std::string& uri, FunctionServlet::callback cb);

            /**
             * @brief 添加模糊匹配servlet
             * @param[in] uri uri 模糊匹配 /sylar_*
             * @param[in] slt servlet
             */
            void addGlobServlet(const std::string& uri, Servlet::ptr slt);

            /**
             * @brief 添加模糊匹配servlet
             * @param[in] uri uri 模糊匹配 /sylar_*
             * @param[in] cb FunctionServlet回调函数
             */
            void addGlobServlet(const std::string& uri, FunctionServlet::callback cb);

            // Stage 2+: dynamic creator registration.
#if 0
            void addServletCreator(const std::string& uri, IServletCreator::ptr creator);
            void addGlobServletCreator(const std::string& uri, IServletCreator::ptr creator);

            template<class T>
            void addServletCreator(const std::string& uri) {
                addServletCreator(uri, std::make_shared<ServletCreator<T> >());
            }

            template<class T>
            void addGlobServletCreator(const std::string& uri) {
                addGlobServletCreator(uri, std::make_shared<ServletCreator<T> >());
            }
#endif

            /**
             * @brief 删除servlet
             * @param[in] uri uri
             */
            void delServlet(const std::string& uri);

            /**
             * @brief 删除模糊匹配servlet
             * @param[in] uri uri
             */
            void delGlobServlet(const std::string& uri);

            /**
             * @brief 返回默认servlet
             */
            Servlet::ptr getDefault() const {
                return m_default;
            }

            /**
             * @brief 设置默认servlet
             * @param[in] v servlet
             */
            void setDefault(Servlet::ptr v) {
                m_default = v;
            }


            /**
             * @brief 通过uri获取servlet
             * @param[in] uri uri
             * @return 返回对应的servlet
             */
            Servlet::ptr getServlet(const std::string& uri);

            /**
             * @brief 通过uri获取模糊匹配servlet
             * @param[in] uri uri
             * @return 返回对应的servlet
             */
            Servlet::ptr getGlobServlet(const std::string& uri);

            /**
             * @brief 通过uri获取servlet
             * @param[in] uri uri
             * @return 优先精准匹配,其次模糊匹配,最后返回默认
             */
            Servlet::ptr getMatchedServlet(const std::string& uri);

            // Stage 2+: servlet introspection for the status endpoint.
#if 0
            void listAllServletCreator(std::map<std::string, IServletCreator::ptr>& infos);
            void listAllGlobServletCreator(std::map<std::string, IServletCreator::ptr>& infos);
#endif

        private:
            /// 读写互斥量
            RWMutexType m_mutex;
            /// 精准匹配servlet MAP
            /// uri(/sylar/xxx) -> servlet
            std::unordered_map<std::string, Servlet::ptr> m_datas;
            /// 模糊匹配servlet 数组
            /// uri(/sylar/*) -> servlet
            std::vector<std::pair<std::string, Servlet::ptr> > m_globs;
            /// 默认servlet，所有路径都没匹配到时使用
            Servlet::ptr m_default;
        };


        /**
         * @brief NotFoundServlet(默认返回404)
         */
        class NotFoundServlet : public Servlet {
        public:
            /// 智能指针类型定义
            typedef std::shared_ptr<NotFoundServlet> ptr;
            /**
             * @brief 构造函数
             */
            NotFoundServlet(const std::string& name);
            virtual int32_t handle(rare::http::HttpRequest::ptr request, rare::http::HttpResponse::ptr response,
                                   rare::http::HttpSession::ptr session) override;

        private:
            std::string m_name;
            std::string m_content;
        };

    }// namespace http
}// namespace rare
#endif
