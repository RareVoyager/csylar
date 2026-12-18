#include <cstdlib>
#include <iostream>

#include "config.h"
#include "http/http_connection.h"
#include "iomanager.h"
#include "logger.h"
#include "util/json_util.h"

rare::ConfigVar<std::string>::ptr g_request_url =
        rare::Config::Lookup("api.request_url", std::string("https://sub.omniai.cc/v1/responses"), "请求url");
rare::ConfigVar<std::string>::ptr g_api_key = rare::Config::Lookup("api.key", std::string(""), "请求apikey");
rare::ConfigVar<std::string>::ptr g_model = rare::Config::Lookup("api.model", std::string("gpt-6.3-astra"), "请求模型");

auto logger = RARE_LOG_NAME("ai_client");
auto loggercmd = RARE_LOG_NAME("cmd");

int main(int argc, char** argv) {
    const std::string conf_file = (argc > 1) ? argv[1] : "../../../api.yml";
    try {
        YAML::Node root = YAML::LoadFile(conf_file);
        rare::Config::LoadFromYaml(root);
        RARE_LOG_INFO(loggercmd) << "LoadConfFile ok: " << conf_file;
    } catch (const std::exception& e) {
        RARE_LOG_WARN(loggercmd) << "LoadConfFile failed (" << conf_file << "): " << e.what();
    }

    std::string api_key = g_api_key->getValue();
    if (api_key.empty()) {
        if (const char* env_key = std::getenv("OPENAI_API_KEY")) {
            api_key = env_key;
        }
    }

    RARE_LOG_DEBUG(loggercmd) << "g_request_url: " << g_request_url->getValue();
    RARE_LOG_DEBUG(loggercmd) << "g_api_key: " << (api_key.empty() ? "(empty)" : "(configured)");
    RARE_LOG_DEBUG(loggercmd) << "g_model: " << g_model->getValue();

    logger->clearAppenders();
    logger->addAppender(std::make_shared<rare::FileLogAppender>("log.log"));

    rare::IOManager iom(2, true, "ai_client");
    iom.schedule([api_key]() {
        std::map<std::string, std::string> req_map;
        if (!api_key.empty()) {
            req_map.insert({"Authorization", "Bearer " + api_key});
        }
        req_map.insert({"Accept", "application/json"});
        req_map.insert({"Accept-Encoding", "gzip"});

        // 当前测试 GET（如 https://httpbin.org/anything）
        // 如需请求 OpenAI Responses API，改为 DoPost 并附带 Content-Type 与 JSON body：
        // req_map.insert({"Content-Type", "application/json"});
        // Json::Value body;
        // body["model"] = g_model->getValue();
        // body["input"] = "你好，请介绍一下你自己";
        // body["stream"] = false;
        // auto rsp = rare::http::HttpConnection::DoPost(g_request_url->getValue(), 60000, req_map,
        //                                               rare::JsonUtil::ToString(body));
        auto rsp = rare::http::HttpConnection::DoGet(g_request_url->getValue(), 60000, req_map);
        // auto rsp = rare::http::HttpConnection::DoPost(g_request_url->getValue(), 60000, req_map);


        if (!rsp || rsp->result != 0 || !rsp->response) {
            RARE_LOG_ERROR(loggercmd) << "request failed: " << (rsp ? rsp->toString() : "rsp is null");
            return;
        }

        if ((int)rsp->response->getStatus() != 200) {
            RARE_LOG_ERROR(loggercmd) << "HTTP status=" << (int)rsp->response->getStatus() << "\n" << rsp->toString();
            return;
        }

        RARE_LOG_DEBUG(logger) << rsp->toString();

        Json::Value rsp_json;
        if (rare::JsonUtil::FromString(rsp_json, rsp->response->getBody())) {
            if (rsp_json.isMember("output") && rsp_json["output"].isArray() && !rsp_json["output"].empty() &&
                rsp_json["output"][0].isMember("content") && rsp_json["output"][0]["content"].isArray() &&
                !rsp_json["output"][0]["content"].empty() && rsp_json["output"][0]["content"][0].isMember("text")) {
                std::cout << rsp_json["output"][0]["content"][0]["text"].asString() << std::endl;
            } else {
                std::cout << rsp_json.toStyledString() << std::endl;
            }
            RARE_LOG_DEBUG(loggercmd) << "success";
        } else {
            RARE_LOG_ERROR(loggercmd) << "JSON解析失败，原始响应体:\n" << rsp->response->getBody();
        }

        RARE_LOG_DEBUG(loggercmd) << "finished";
    });
    return 0;
}
