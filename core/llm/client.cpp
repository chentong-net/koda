#include "client.h"

#include "../common/errors.h"
#include "../common/log.h"
#include "error.h"

#include <algorithm>
#include <chrono>
#include <exception>

namespace koda {
namespace {

auto logger = create_logger("llm");

}  // namespace

LLMClient::LLMClient(
    LLMClientConfig config,
    HttpClientFactory http_client_factory)
    : config_(std::move(config)),
      http_client_factory_(
          normalize_http_client_factory(std::move(http_client_factory))) {}

void LLMClient::stream(const LLMRequest& request, const LLMEventHandler& handler) const {
  if (trim(request.model).empty()) {
    throw LLMError("invalid_request", "模型 ID 尚未配置");
  }
  const auto parsed = parse_http_url(config_.base_url);
  if (!parsed) throw LLMError("invalid_request", "模型接口地址不是合法 URL");
  if (request.cancellation && request.cancellation->load(std::memory_order_acquire)) {
    throw OperationCancelledError("模型请求已取消");
  }

  HttpHeaders headers = {
      {"Accept", "text/event-stream"},
      {"User-Agent", "Koda/0.1"},
  };
  if (!trim(config_.api_key).empty()) {
    headers["Authorization"] = "Bearer " + config_.api_key;
  }
  for (const auto& [name, value] : config_.headers) {
    headers.erase(name);
    headers.emplace(name, value);
  }
  if (!request.session_id.empty()) headers["X-Session-Id"] = request.session_id;
  headers["Content-Type"] = "application/json";

  const auto body = build_request_body(request).dump();
  SseParser sse;
  StreamDecoder decoder;
  std::string error_body;
  bool callback_stopped = false;
  std::exception_ptr stream_error;

  const auto path = join_url_path(
      parsed->base_path.empty() ? "/" : parsed->base_path,
      "/chat/completions");
  logger.debug("发起模型请求", {
      {"url", parsed->scheme + "://" + parsed->host + ":" + std::to_string(parsed->port) + path},
      {"model", request.model},
      {"messages", request.messages.size()},
      {"tools", request.tools.size()},
  });

  HttpRequest http_request;
  http_request.method = "POST";
  http_request.url = parsed->scheme + "://" + parsed->host + ":" +
                     std::to_string(parsed->port) + path;
  http_request.headers = std::move(headers);
  http_request.body = body;
  http_request.connection_timeout =
      std::chrono::seconds(config_.connection_timeout_seconds);
  http_request.read_timeout =
      std::chrono::seconds(config_.read_timeout_seconds);
  http_request.write_timeout = std::chrono::seconds(60);
  http_request.follow_redirects = true;
  http_request.keep_alive = false;
  http_request.verify_tls = true;
  http_request.cancellation = request.cancellation;

  std::unique_ptr<HttpClient> client;
  try {
    client = http_client_factory_();
  } catch (const std::exception& error) {
    throw LLMError(
        "network",
        "模型服务连接失败：" + std::string(error.what()));
  }
  if (!client) {
    throw LLMError("network", "模型服务连接失败：HTTP 客户端工厂返回空实现");
  }

  HttpResponse result;
  try {
    result = client->send(
        http_request,
        [&](std::string_view data) {
          if (request.cancellation &&
              request.cancellation->load(std::memory_order_acquire)) {
            callback_stopped = true;
            return false;
          }
          if (error_body.size() < 1024 * 1024) {
            error_body.append(data.data(), data.size());
          }
          for (const auto& payload : sse.feed(data.data(), data.size())) {
            try {
              if (!decoder.push(payload, handler)) {
                callback_stopped = true;
                return false;
              }
            } catch (...) {
              stream_error = std::current_exception();
              callback_stopped = true;
              return false;
            }
          }
          return true;
        });
  } catch (const OperationCancelledError&) {
    throw;
  } catch (const HttpClientError& error) {
    if (stream_error) std::rethrow_exception(stream_error);
    if (request.cancellation &&
        request.cancellation->load(std::memory_order_acquire)) {
      throw OperationCancelledError("模型请求已取消");
    }
    if (callback_stopped ||
        error.kind() == HttpClientErrorKind::cancelled) {
      throw OperationCancelledError("模型请求已取消");
    }
    throw LLMError(
        "network",
        "模型服务连接失败：" + std::string(error.what()));
  } catch (const std::exception& error) {
    if (stream_error) std::rethrow_exception(stream_error);
    if (request.cancellation &&
        request.cancellation->load(std::memory_order_acquire)) {
      throw OperationCancelledError("模型请求已取消");
    }
    throw LLMError(
        "network",
        "模型服务连接失败：" + std::string(error.what()));
  }

  if (stream_error) std::rethrow_exception(stream_error);
  if (request.cancellation && request.cancellation->load(std::memory_order_acquire)) {
    throw OperationCancelledError("模型请求已取消");
  }
  if (callback_stopped) throw OperationCancelledError("模型请求已取消");
  if (result.status < 200 || result.status >= 300) {
    const auto message = response_error_message(error_body);
    const auto kind = classify_http_error(result.status, "", message);
    throw LLMError(
        kind,
        "模型服务返回 " + std::to_string(result.status) + "：" + message,
        result.status);
  }
  const auto content_type = result.headers.find("Content-Type");
  if (content_type != result.headers.end() &&
      lower_ascii(content_type->second).find("text/event-stream") ==
          std::string::npos) {
    throw LLMError("protocol", "模型服务没有返回 text/event-stream 响应");
  }

  if (auto payload = sse.finish()) {
    if (!decoder.push(*payload, handler)) throw OperationCancelledError("模型请求已取消");
  }
  decoder.finish(handler);
}

}  // namespace koda
