#include "http/ws_session.h"

namespace rare {
    namespace http {
        static auto g_logger = RARE_LOG_NAME("system");
        rare::ConfigVar<uint32_t>::ptr g_websocket_message_max_size = rare::Config::Lookup(
                "websocket.message.max_size", (uint32_t)1024 * 1024 * 32, "websocket message max size");

        std::string WSFrameHead::toString() const {
            std::stringstream ss;
            ss << "[WSFrameHead fin=" << fin << " rsv1=" << rsv1 << " rsv2=" << rsv2 << " rsv3=" << rsv3
               << " opcode=" << opcode << " mask=" << mask << " payload=" << payload << "]";
            return ss.str();
        }
        WSFrameMessage::WSFrameMessage(int opcode, const std::string& data) : m_opcode(opcode), m_data(data) {
        }


        WSSession::WSSession(Socket::ptr sock, bool owner) : HttpSession(sock, owner) {
        }

        HttpRequest::ptr WSSession::handleShake() {
            HttpRequest::ptr req;
            do {
                req = recvRequest();
                if (!req) {
                    RARE_LOG_INFO(g_logger) << "invalid http request";
                    break;
                }
                if (strcasecmp(req->getHeader("Upgrade").c_str(), "websocket")) {
                    RARE_LOG_INFO(g_logger) << "http header Upgrade != websocket";
                    break;
                }
                if (strcasecmp(req->getHeader("Connection").c_str(), "Upgrade")) {
                    RARE_LOG_INFO(g_logger) << "http header Connection != Upgrade";
                    break;
                }
                if (req->getHeaderAs<int>("Sec-webSocket-Version") != 13) {
                    RARE_LOG_INFO(g_logger) << "http header Sec-webSocket-Version != 13";
                    break;
                }
                std::string key = req->getHeader("Sec-WebSocket-Key");
                if (key.empty()) {
                    RARE_LOG_INFO(g_logger) << "http header Sec-WebSocket-Key = null";
                    break;
                }

                std::string v = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
                v = rare::base64encode(rare::sha1sum(v));
                req->setWebsocket(true);

                auto rsp = req->createResponse();
                rsp->setStatus(HttpStatus::SWITCHING_PROTOCOLS);
                rsp->setWebsocket(true);
                rsp->setReason("Web Socket Protocol Handshake");
                rsp->setHeader("Upgrade", "websocket");
                rsp->setHeader("Connection", "Upgrade");
                rsp->setHeader("Sec-WebSocket-Accept", v);

                sendResponse(rsp);
                RARE_LOG_DEBUG(g_logger) << *req;
                RARE_LOG_DEBUG(g_logger) << *rsp;
                return req;
            } while (false);
            if (req) {
                RARE_LOG_INFO(g_logger) << *req;
            }
            return nullptr;
        }

        WSFrameMessage::ptr WSSession::recvMessage() {
            return WSRecvMessage(this, false);
        }

        int32_t WSSession::sendMessage(WSFrameMessage::ptr msg, bool fin) {
            return WSSendMessage(this, msg, false, fin);
        }

        int32_t WSSession::sendMessage(const std::string& msg, int32_t opcode, bool fin) {
            return WSSendMessage(this, std::make_shared<WSFrameMessage>(opcode, msg), false, fin);
        }

        int32_t WSSession::ping() {
            return WSPing(this);
        }

        int32_t WSSession::pong() {
            return WSPong(this);
        }

        WSFrameMessage::ptr WSRecvMessage(Stream* stream, bool client) {
            int opcode = 0;
            std::string data;
            int cur_len = 0;
            do {
                // 读2字节的基础帧头
                WSFrameHead ws_head;
                if (stream->readFixSize(&ws_head, sizeof(ws_head)) <= 0) {
                    break;
                }
                RARE_LOG_INFO(g_logger) << "WSFrameHead" << ws_head.toString();
                // 自动处理控制帧 如果收到客户端发来的PING，服务端自动恢复PONG
                if (ws_head.opcode == WSFrameHead::PING) {
                    RARE_LOG_INFO(g_logger) << "PING";
                    if (WSPong(stream) <= 0) {
                        break;
                    }
                } else if (ws_head.opcode == WSFrameHead::PONG) {
                } else if (ws_head.opcode == WSFrameHead::CONTINUE || ws_head.opcode == WSFrameHead::TEXT_FRAME ||
                           ws_head.opcode == WSFrameHead::BIN_FRAME) {
                    // 合法性检查
                    if (!client && !ws_head.mask) {
                        RARE_LOG_INFO(g_logger) << "WSFrameHead mask != 1";
                        break;
                    }
                    // 变长载荷长度解析
                    uint64_t length = 0;
                    if (ws_head.payload == 126) {
                        uint16_t len = 0;
                        if (stream->readFixSize(&len, sizeof(len)) <= 0) {
                            break;
                        }
                        length = rare::byteswapOnLittleEndian(len);
                    } else {
                        length = ws_head.payload;
                    }
                    if ((cur_len + length) >= g_websocket_message_max_size->getValue()) {
                        RARE_LOG_WARN(g_logger)
                                << "WSFrameMessage length > " << g_websocket_message_max_size->getValue() << " ("
                                << (cur_len + length) << ")";
                        break;
                    }

                    // 读取掩码并异或解码
                    char mask[4] = {0};
                    if (ws_head.mask) {
                        if (stream->readFixSize(mask, sizeof(mask)) <= 0) {
                            break;
                        }
                    }
                    data.resize(cur_len + length);
                    if (stream->readFixSize(&data[cur_len], length) <= 0) {
                        break;
                    }

                    if (ws_head.mask) {
                        for (int i = 0; i < (int)length; ++i) {
                            data[cur_len + i] ^= mask[i % 4];
                        }
                    }
                    cur_len += length;
                    // 处理分片 最终返回
                    if (!opcode && ws_head.opcode != WSFrameHead::CONTINUE) {
                        opcode = ws_head.opcode;
                    }

                    if (ws_head.fin) {
                        RARE_LOG_DEBUG(g_logger) << data;
                        return WSFrameMessage::ptr(new WSFrameMessage(opcode, std::move(data)));
                    }
                } else {
                    RARE_LOG_DEBUG(g_logger) << "invalid opcode=" << ws_head.opcode;
                }
            } while (true);
            stream->close();
            return nullptr;
        }

        int32_t WSSendMessage(Stream* stream, WSFrameMessage::ptr msg, bool client, bool fin) {
            do {
                WSFrameHead ws_head;
                memset(&ws_head, 0, sizeof(ws_head));
                ws_head.fin = fin;
                ws_head.opcode = msg->getOpcode();
                ws_head.mask = client;
                uint64_t size = msg->getData().size();
                if (size < 126) {
                    ws_head.payload = size;
                } else if (size < 65536) {
                    ws_head.payload = 126;
                } else {
                    ws_head.payload = 127;
                }

                if (stream->writeFixSize(&ws_head, sizeof(ws_head)) <= 0) {
                    break;
                }
                if (ws_head.payload == 126) {
                    uint16_t len = size;
                    len = rare::byteswapOnLittleEndian(len);
                    if (stream->writeFixSize(&len, sizeof(len)) <= 0) {
                        break;
                    }
                } else if (ws_head.payload == 127) {
                    uint64_t len = rare::byteswapOnLittleEndian(size);
                    if (stream->writeFixSize(&len, sizeof(len)) <= 0) {
                        break;
                    }
                }
                if (client) {
                    char mask[4];
                    uint32_t rand_value = rand();
                    memcpy(mask, &rand_value, sizeof(mask));
                    std::string& data = msg->getData();
                    for (size_t i = 0; i < data.size(); ++i) {
                        data[i] ^= mask[i % 4];
                    }

                    if (stream->writeFixSize(mask, sizeof(mask)) <= 0) {
                        break;
                    }
                }
                if (stream->writeFixSize(msg->getData().c_str(), size) <= 0) {
                    break;
                }
                return size + sizeof(ws_head);
            } while (0);
            stream->close();
            return -1;
        }


        int32_t WSPing(Stream* stream) {
            WSFrameHead ws_head;
            memset(&ws_head, 0, sizeof(ws_head));
            ws_head.fin = 1;
            ws_head.opcode = WSFrameHead::PING;
            int32_t v = stream->writeFixSize(&ws_head, sizeof(ws_head));
            if (v <= 0) {
                stream->close();
            }
            return v;
        }

        int32_t WSPong(Stream* stream) {
            WSFrameHead ws_head;
            memset(&ws_head, 0, sizeof(ws_head));
            ws_head.fin = 1;
            ws_head.opcode = WSFrameHead::PONG;
            int32_t v = stream->writeFixSize(&ws_head, sizeof(ws_head));
            if (v <= 0) {
                stream->close();
            }
            return v;
        }

    }// namespace http
}// namespace rare
