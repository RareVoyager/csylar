/*************************************************
 * 描述:
 *
 * File: http11_parser.h
 * Author: Rare
 * Date: 2026/09/17-17:57
 * Update:
 * ************************************************/
#ifndef __RARE_HTTP11_PARSER_H__
#define __RARE_HTTP11_PARSER_H__

#include "http11_common.h"
typedef struct http_parser {
    int cs;            ///< 当前解析状态
    size_t body_start; ///< HTTP Body 起始位置
    int content_len;   ///< HTTP Body 长度
    size_t nread;      ///< 已解析字节数
    size_t mark;       ///< 通用起始位置标记
    size_t field_start;///< Header 字段名起始位置
    size_t field_len;  ///< Header 字段名长度
    size_t query_start;///< Query String 起始位置
    int xml_sent;      ///< XML 处理状态
    int json_sent;     ///< JSON 处理状态
    void* data;        ///< 用户自定义上下文
    int uri_relaxed;   ///< 是否启用宽松 URI 解析

    field_cb http_field;      ///< Header 字段解析回调
    element_cb request_method;///< HTTP Method 解析回调
    element_cb request_uri;   ///< URI 解析回调
    element_cb fragment;      ///< Fragment 解析回调
    element_cb request_path;  ///< Path 解析回调
    element_cb query_string;  ///< Query String 解析回调
    element_cb http_version;  ///< HTTP 版本解析回调
    element_cb header_done;   ///< Header 解析完成回调
} http_parser;

int http_parser_init(http_parser* parser);
int http_parser_finish(http_parser* parser);
size_t http_parser_execute(http_parser* parser, const char* data, size_t len, size_t off);
int http_parser_has_error(http_parser* parser);
int http_parser_is_finished(http_parser* parser);

#define http_parser_nread(parser) (parser)->nread

#endif