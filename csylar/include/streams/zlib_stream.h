/*************************************************
 * 描述:
 *
 * File: zlib_stream.h
 * Author: Rare
 * Date: 2026/09/22-00:26
 * Update:
 * ************************************************/
#ifndef __RARE_ZLIB_STREAM_H__
#define __RARE_ZLIB_STREAM_H__

#include <zlib.h>

#include <memory>

#include "macro.h"
#include "streams/stream.h"

namespace rare {
    class ZlibStream : public Stream {
    public:
        typedef std::shared_ptr<ZlibStream> ptr;
        /**
         * @brief 压缩数据格式类型，用于指定 zlib 压缩流采用的数据封装格式。
         */
        enum Type {
            ZLIB,   ///< 标准 zlib 格式，包含 zlib 头和校验信息
            DEFLATE,///< 原始 DEFLATE 数据流，不包含 zlib/gzip 头和尾部信息
            GZIP    ///< gzip 格式，包含 gzip 头、尾部以及校验信息
        };

        /**
         * @brief 压缩策略
         * 用于向 zlib 提供数据特征提示，从而选择更合适的压缩算法策略。
         * 策略通常不会影响压缩结果的正确性，只会影响压缩率和压缩速度。
         */
        enum Strategy {
            DEFAULT = Z_DEFAULT_STRATEGY,///< 默认压缩策略，适用于一般数据
            FILTERED = Z_FILTERED,       ///< 适用于经过过滤器处理或具有较小数值差的数据
            HUFFMAN = Z_HUFFMAN_ONLY,    ///< 仅使用 Huffman 编码，不进行字符串匹配
            FIXED = Z_FIXED,             ///< 使用固定 Huffman 编码表，不生成动态 Huffman 表
            RLE = Z_RLE                  ///< 针对连续重复数据优化的游程编码策略
        };

        /**
         * @brief 压缩等级，用于控制压缩速度与压缩率之间的权衡。
         */
        enum CompressLevel {
            NO_COMPRESSION = Z_NO_COMPRESSION,         ///< 不进行压缩，仅进行数据封装
            BEST_SPEED = Z_BEST_SPEED,                 ///< 优先压缩速度，压缩率较低
            BEST_COMPRESSION = Z_BEST_COMPRESSION,     ///< 优先压缩率，压缩速度较慢
            DEFAULT_COMPRESSION = Z_DEFAULT_COMPRESSION///< 使用 zlib 默认压缩等级
        };

        static ZlibStream::ptr CreateGzip(bool encode, uint32_t buff_size = 4096);
        static ZlibStream::ptr CreateZlib(bool encode, uint32_t buff_size = 4096);
        static ZlibStream::ptr CreateDeflate(bool encode, uint32_t buff_size = 4096);
        static ZlibStream::ptr Create(bool encode, uint32_t buff_size = 4096, Type type = DEFLATE,
                                      int level = DEFAULT_COMPRESSION, int window_bits = 15, int memlevel = 8,
                                      Strategy strategy = DEFAULT);


        ZlibStream(bool encode, uint32_t buff_size = 4096);
        ~ZlibStream();

        virtual int read(void* buffer, size_t length) override;
        virtual int read(ByteArray::ptr ba, size_t length) override;
        virtual int write(const void* buffer, size_t length) override;
        virtual int write(ByteArray::ptr ba, size_t length) override;
        virtual void close() override;

        int flush();
        bool isFree() const {
            return m_free;
        }
        void setFree(bool v) {
            m_free = v;
        }

        bool isEncode() const {
            return m_encode;
        }
        void setEncode(bool v) {
            m_encode = v;
        }

        std::vector<iovec>& getBuffers() {
            return m_buffs;
        }

        std::string getResult() const;
        rare::ByteArray::ptr getByteArray();

    private:
        int init(Type type = DEFLATE, int level = DEFAULT_COMPRESSION, int window_bits = 15, int memlevel = 8,
                 Strategy strategy = DEFAULT);
        int encode(const iovec* v, const uint64_t& size, bool finish);
        int decode(const iovec* v, const uint64_t& size, bool finish);


    private:
        z_stream m_zstream;
        uint32_t m_buffersize;
        bool m_encode;
        bool m_free;
        std::vector<iovec> m_buffs;
    };
}// namespace rare
#endif