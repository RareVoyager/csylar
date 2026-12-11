/*************************************************
 * 描述: rock流封装
 *
 * File: rock_stream.h
 * Author: Rare
 * Date: 2026/12/02-15:06
 * Update:
 * ************************************************/
#ifndef __RARE_ROCK_STREAM_H__
#define __RARE_ROCK_STREAM_H__

#include <any>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>

#include "protocol.h"
#include "rock/rock_protocol.h"
#include "streams/async_socket_stream.h"
#include "streams/load_balance.h"
#include "streams/service_discovery.h"
#include "streams/socket_stream.h"

namespace rare {
    struct RockResult {
        typedef std::shared_ptr<RockResult> ptr;
        RockResult(uint32_t _result, int32_t _used, RockResponse::ptr rsp, RockRequest::ptr req)
            : result(_result),
              used(_used),
              response(rsp),
              request(req) {
        }

        int32_t result;
        int32_t used;
        RockResponse::ptr response;
        RockRequest::ptr request;

        std::string toString() const;
    };

    class RockStream : public AsyncSocketStream {
    public:
        typedef std::shared_ptr<RockStream> ptr;
        typedef std::function<bool(rare::RockRequest::ptr, rare::RockResponse::ptr, rare::RockStream::ptr)>
                request_handler;
        typedef std::function<bool(rare::RockNotify::ptr, rare::RockStream::ptr)> notify_handler;

        RockStream(Socket::ptr sock);
        ~RockStream();
        int32_t sendMessage(Message::ptr msg);
        RockResult::ptr request(RockRequest::ptr req, uint32_t timeout_ms);
        request_handler getRequestHandler() const {
            return m_requestHandler;
        }
        notify_handler getNotifyHandler() const {
            return m_notifyHandler;
        }

        void setRequestHandler(request_handler v) {
            m_requestHandler = v;
        }
        void setNotifyHandler(notify_handler v) {
            m_notifyHandler = v;
        }

        template<class T>
        void setData(const T& v) {
            m_data = v;
        }

        template<class T>
        T getData() {
            try {
                return std::any_cast<T>(m_data);
            } catch (...) {
            }
            return T();
        }

    protected:
        struct RockSendCtx : public SendCtx {
            typedef std::shared_ptr<RockSendCtx> ptr;
            Message::ptr msg;
            virtual bool doSend(AsyncSocketStream::ptr stream) override;
        };

        struct RockCtx : public Ctx {
            typedef std::shared_ptr<RockCtx> ptr;
            RockRequest::ptr request;
            RockResponse::ptr response;
            virtual bool doSend(AsyncSocketStream::ptr stream) override;
        };

        virtual Ctx::ptr doRecv() override;
        void handleRequest(rare::RockRequest::ptr req);
        void handleNotify(rare::RockNotify::ptr rsp);

    private:
        RockMessageDecoder::ptr m_decoder;
        request_handler m_requestHandler;
        notify_handler m_notifyHandler;
        std::any m_data;
    };

    class RockSession : public RockStream {
    public:
        typedef std::shared_ptr<RockSession> ptr;
        RockSession(Socket::ptr sock);
    };

    class RockConnection : public RockStream {
    public:
        typedef std::shared_ptr<RockConnection> ptr;
        RockConnection();
        bool connect(rare::Address::ptr addr);
    };

    class RockSDLoadBalance : public SDLoadBalance {
    public:
        typedef std::shared_ptr<RockSDLoadBalance> ptr;
        RockSDLoadBalance(IServiceDiscovery::ptr sd);
        virtual void start();
        virtual void stop();

        void start(const std::unordered_map<std::string, std::unordered_map<std::string, std::string>>& confs);

        RockResult::ptr request(const std::string& domain, const std::string& service, RockRequest::ptr req,
                                uint32_t timeout_ms, uint64_t idx = -1);
    };
}// namespace rare

#endif