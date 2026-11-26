#include "model_configs.h"

#include "common/log.h"
#include "http/http_response.h"
#include "route_utils.h"

#include <chrono>

namespace koda_server {
namespace {

constexpr const char* kModelConfigPattern = R"(/api/model-configs/([A-Za-z0-9_-]+))";
constexpr const char* kModelTestPattern = R"(/api/model-configs/([A-Za-z0-9_-]+)/test)";

std::map<std::string, std::string> parse_headers(const std::string& text) {
  std::map<std::string, std::string> headers;
  for (const auto& raw_line : koda::split(text, '\n')) {
    for (const auto& part : koda::split(raw_line, ';')) {
      const auto line = koda::trim(part);
      if (line.empty()) continue;
      const auto separator = line.find(':');
      if (separator == std::string::npos || separator == 0) {
        throw koda::ValidationError("附加请求头格式不正确，请使用 Name: Value");
      }
      const auto name = koda::trim(line.substr(0, separator));
      const auto value = koda::trim(line.substr(separator + 1));
      if (!std::regex_match(name, std::regex(R"(^[!#$%&'*+\-.^_`|~0-9A-Za-z]+$)"))) {
        throw koda::ValidationError("附加请求头名称不合法");
      }
      headers[name] = value;
    }
  }
  return headers;
}

koda::ModelConfigPatch parse_patch(const koda::Json& body) {
  koda::ModelConfigPatch patch;
  patch.name = koda::trim(koda::json_string(body, "name"));
  patch.base_url = koda::trim(koda::json_string(body, "baseUrl"));
  patch.model = koda::trim(koda::json_string(body, "model"));
  patch.context_window = body.value("contextWindow", std::int64_t{0});
  patch.max_output_tokens = body.value("maxOutputTokens", std::int64_t{0});
  patch.web_timeout_ms = body.value("webTimeoutMs", std::int64_t{30000});
  patch.web_max_response_bytes =
      body.value("webMaxResponseBytes", std::int64_t{8 * 1024 * 1024});
  patch.web_search_provider = koda::json_string(body, "webSearchProvider");
  patch.web_fetch_provider = koda::json_string(body, "webFetchProvider");
  if (body.contains("supportedReasoningEfforts")) {
    if (!body["supportedReasoningEfforts"].is_array()) {
      throw koda::ValidationError("supportedReasoningEfforts 必须是数组");
    }
    for (const auto& effort : body["supportedReasoningEfforts"]) {
      if (!effort.is_string()) throw koda::ValidationError("思考强度必须是字符串");
      patch.supported_reasoning_efforts.push_back(effort.get<std::string>());
    }
  }
  if (body.contains("temperature")) {
    if (body["temperature"].is_null()) {
      patch.clear_temperature = true;
    } else if (body["temperature"].is_number()) {
      patch.temperature = body["temperature"].get<double>();
    } else {
      throw koda::ValidationError("temperature 必须是数字或 null");
    }
  }
  if (body.contains("apiKey")) {
    if (body["apiKey"].is_null()) patch.clear_api_key = true;
    else if (body["apiKey"].is_string()) patch.api_key = koda::trim(body["apiKey"].get<std::string>());
    else throw koda::ValidationError("apiKey 必须是字符串或 null");
  }
  if (body.contains("extraHeaders")) {
    if (body["extraHeaders"].is_null()) patch.clear_headers = true;
    else if (body["extraHeaders"].is_string()) {
      patch.headers = parse_headers(body["extraHeaders"].get<std::string>());
    } else {
      throw koda::ValidationError("extraHeaders 必须是字符串或 null");
    }
  }
  if (body.contains("webSearchApiKey")) {
    if (body["webSearchApiKey"].is_null()) patch.clear_web_search_api_key = true;
    else if (body["webSearchApiKey"].is_string()) {
      patch.web_search_api_key = koda::trim(body["webSearchApiKey"].get<std::string>());
    } else {
      throw koda::ValidationError("webSearchApiKey 必须是字符串或 null");
    }
  }
  if (body.contains("webFetchApiKey")) {
    if (body["webFetchApiKey"].is_null()) patch.clear_web_fetch_api_key = true;
    else if (body["webFetchApiKey"].is_string()) {
      patch.web_fetch_api_key = koda::trim(body["webFetchApiKey"].get<std::string>());
    } else {
      throw koda::ValidationError("webFetchApiKey 必须是字符串或 null");
    }
  }
  return patch;
}

koda::Json connection_test(
    const std::string& base_url,
    const std::string& api_key,
    const std::map<std::string, std::string>& headers,
    const std::string& model) {
  const auto started = std::chrono::steady_clock::now();
  if (koda::trim(model).empty()) {
    return {{"ok", false}, {"latencyMs", 0}, {"model", model}, {"message", "模型 ID 尚未配置"}};
  }
  try {
    koda::LLMClient client({
        base_url,
        api_key,
        headers,
        10,
        15,
    });
    koda::LLMRequest request;
    request.model = model;
    request.system = {"你是模型连通性测试。收到用户输入后只回复 OK，不要调用工具。"};
    request.messages = koda::Json::array({
        {{"role", "user"},
         {"content", koda::Json::array({{{"type", "text"}, {"text", "ping"}}})}},
    });
    request.max_output_tokens = 16;
    request.session_id = "koda_model_test";
    client.stream(request, [](const koda::LLMEvent& event) {
      return event.type != "finish";
    });
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    return {{"ok", true}, {"latencyMs", elapsed}, {"model", model}};
  } catch (const std::exception& error) {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    return {
        {"ok", false},
        {"latencyMs", elapsed},
        {"model", model},
        {"message", error.what()},
    };
  }
}

}  // namespace

void register_model_config_routes(httplib::Server& server, koda::Core& core) {
  server.Get("/api/model-configs", [&core](const httplib::Request&, httplib::Response& response) {
    koda::Json configs = koda::Json::array();
    for (const auto& config : core.model_configs().list()) {
      configs.push_back(koda::ModelConfigStore::summary(config));
    }
    send_json(response, 200, success_json({
                                 {"availableReasoningEfforts", koda::reasoning_efforts()},
                                 {"configs", configs},
                             }));
  });

  server.Post("/api/model-configs", [&core](const httplib::Request& request, httplib::Response& response) {
    const auto config = core.model_configs().create(parse_patch(parse_json_body(request)));
    send_json(response, 201, success_json(koda::ModelConfigStore::detail(config)));
  });

  server.Post("/api/model-configs/test", [](const httplib::Request& request, httplib::Response& response) {
    const auto body = parse_json_body(request);
    const auto patch = parse_patch(body);
    send_json(response, 200, success_json(connection_test(
                                 patch.base_url,
                                 patch.api_key.value_or(""),
                                 patch.headers.value_or(std::map<std::string, std::string>{}),
                                 patch.model)));
  });

  server.Get(kModelConfigPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto config = core.model_configs().require(decoded_match(request.matches, 1));
    send_json(response, 200, success_json(koda::ModelConfigStore::detail(config)));
  });

  server.Patch(kModelConfigPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto config = core.model_configs().update(
        decoded_match(request.matches, 1),
        parse_patch(parse_json_body(request)));
    send_json(response, 200, success_json(koda::ModelConfigStore::detail(config)));
  });

  server.Delete(kModelConfigPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    core.model_configs().remove(decoded_match(request.matches, 1));
    send_json(response, 200, success_json());
  });

  server.Post(kModelTestPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto config = core.model_configs().require(decoded_match(request.matches, 1));
    send_json(response, 200, success_json(connection_test(
                                 config.base_url,
                                 config.api_key,
                                 config.headers,
                                 config.model)));
  });
}

}  // namespace koda_server
