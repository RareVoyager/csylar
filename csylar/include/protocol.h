/*************************************************
 * 描述: 自定义协议
 *
 * File: protocol.h
 * Author: Rare
 * Date: 2026/12/02-10:26
 * Update:
 * ************************************************/
#ifndef __RARE_PROTOCOL_H__
#define __RARE_PROTOCOL_H__

#include <cstdint>
#include <memory>

#include "bytearray.h"
#include "streams/stream.h"

namespace rare {
    class Message {
    public:
        typedef std::shared_ptr<Message> ptr;
        enum MessageType {
            REQUEST = 1, /// 请求
            RESPONSE = 2,/// 响应
            NOTIFY = 3   /// 注意
        };
        virtual ~Message() {
        }
        virtual ByteArray::ptr toByteArray();
        virtual bool serializeToByteArray(ByteArray::ptr bytearray) = 0;
        virtual bool parseFromByteArray(ByteArray::ptr bytearray) = 0;
        virtual std::string toString() const = 0;
        virtual const std::string& getName() const = 0;
        virtual int32_t getType() const = 0;
    };

    class MessageDecoder {
    public:
        typedef std::shared_ptr<MessageDecoder> ptr;

        virtual ~MessageDecoder() {
        }
        virtual Message::ptr parseFrom(Stream::ptr stream) = 0;
        virtual int32_t serializeTo(Stream::ptr stream, Message::ptr msg) = 0;
    };

    class Request : public Message {
    public:
        typedef std::shared_ptr<Request> ptr;

        Request();

        uint32_t getSn() const {
            return m_sn;
        }
        uint32_t getCmd() const {
            return m_cmd;
        }

        void setSn(uint32_t v) {
            m_sn = v;
        }
        void setCmd(uint32_t v) {
            m_cmd = v;
        }

        virtual bool serializeToByteArray(ByteArray::ptr bytearray) override;
        virtual bool parseFromByteArray(ByteArray::ptr bytearray) override;

    protected:
        uint32_t m_sn;
        uint32_t m_cmd;
    };


    class Response : public Message {
    public:
        typedef std::shared_ptr<Response> ptr;

        Response();

        uint32_t getSn() const {
            return m_sn;
        }
        uint32_t getCmd() const {
            return m_cmd;
        }
        uint32_t getResult() const {
            return m_result;
        }
        const std::string& getResultStr() const {
            return m_resultStr;
        }

        void setSn(uint32_t v) {
            m_sn = v;
        }
        void setCmd(uint32_t v) {
            m_cmd = v;
        }
        void setResult(uint32_t v) {
            m_result = v;
        }
        void setResultStr(const std::string& v) {
            m_resultStr = v;
        }

        virtual bool serializeToByteArray(ByteArray::ptr bytearray) override;
        virtual bool parseFromByteArray(ByteArray::ptr bytearray) override;

    protected:
        uint32_t m_sn;
        uint32_t m_cmd;
        uint32_t m_result;
        std::string m_resultStr;
    };

    class Notify : public Message {
    public:
        typedef std::shared_ptr<Notify> ptr;
        Notify();

        uint32_t getNotify() const {
            return m_notify;
        }
        void setNotify(uint32_t v) {
            m_notify = v;
        }

        virtual bool serializeToByteArray(ByteArray::ptr bytearray) override;
        virtual bool parseFromByteArray(ByteArray::ptr bytearray) override;

    protected:
        uint32_t m_notify;
    };

}// namespace rare

#endif