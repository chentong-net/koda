#include "http_response.h"

namespace koda_server {

Json success_json(Json data) {
  return {
      {"code", 0},
      {"message", "SUCCESS"},
      {"data", std::move(data)},
  };
}

Json failure_json(const std::string& code, const std::string& message) {
  return {
      {"code", -1},
      {"errorCode", code},
      {"message", message},
  };
}

void send_json(httplib::Response& response, int status, const Json& body) {
  response.status = status;
  response.set_content(body.dump(), "application/json; charset=utf-8");
}

Json parse_json_body(const httplib::Request& request) {
  if (request.body.empty()) throw koda::ValidationError("请求体不能为空");
  try {
    auto body = Json::parse(request.body);
    if (!body.is_object()) throw koda::ValidationError("请求体必须是 JSON 对象");
    return body;
  } catch (const koda::ValidationError&) {
    throw;
  } catch (const std::exception& error) {
    throw koda::ValidationError(std::string("请求体不是合法 JSON：") + error.what());
  }
}

int status_for_exception(const std::exception& error) {
  if (const auto* typed = dynamic_cast<const koda::KodaError*>(&error)) {
    return typed->status();
  }
  return 500;
}

std::string code_for_exception(const std::exception& error) {
  if (const auto* typed = dynamic_cast<const koda::KodaError*>(&error)) {
    return typed->code();
  }
  return "internal_error";
}

}  // namespace koda_server
