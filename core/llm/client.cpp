#include "client.h"

#include "../common/cancellation.h"
#include "../common/errors.h"
#include "../common/log.h"
#include "error.h"

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <httplib.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>

namespace koda {
namespace {

auto logger = create_logger("llm");

std::string transport_error(httplib::Error error) {
  return std::string("模型服务连接失败：") + httplib::to_string(error);
}

class RequestCancellation {
 public:
  RequestCancellation(
      httplib::Client& client,
      std::shared_ptr<std::atomic<bool>> cancelled)
      : client_(client), cancelled_(std::move(cancelled)) {
    if (!cancelled_) return;
    worker_ = std::thread([this] { wait_and_stop(); });
  }

  ~RequestCancellation() {
    stop();
  }

  RequestCancellation(const RequestCancellation&) = delete;
  RequestCancellation& operator=(const RequestCancellation&) = delete;

  void stop() {
    if (!worker_.joinable()) return;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stopping_ = true;
    }
    condition_.notify_all();
    worker_.join();
  }

 private:
  void wait_and_stop() {
    std::unique_lock<std::mutex> lock(mutex_);
    bool interruption_logged = false;
    while (!stopping_) {
      if (cancelled_->load(std::memory_order_acquire)) {
        lock.unlock();
        if (!interruption_logged) {
          logger.debug("正在中断模型请求");
          interruption_logged = true;
        }
        client_.stop();
        lock.lock();
      }
      condition_.wait_for(lock, std::chrono::milliseconds(25), [this] {
        return stopping_;
      });
    }
  }

  httplib::Client& client_;
  std::shared_ptr<std::atomic<bool>> cancelled_;
  std::mutex mutex_;
  std::condition_variable condition_;
  bool stopping_ = false;
  std::thread worker_;
};

}  // namespace

LLMClient::LLMClient(LLMClientConfig config) : config_(std::move(config)) {}

void LLMClient::stream(const LLMRequest& request, const LLMEventHandler& handler) const {
  if (trim(request.model).empty()) {
    throw LLMError("invalid_request", "模型 ID 尚未配置");
  }
  const auto parsed = parse_http_url(config_.base_url);
  if (!parsed) throw LLMError("invalid_request", "模型接口地址不是合法 URL");
  if (request.cancellation && request.cancellation->load(std::memory_order_acquire)) {
    throw OperationCancelledError("模型请求已取消");
  }

  httplib::Client client(parsed->scheme + "://" + parsed->host + ":" +
                        std::to_string(parsed->port));
  client.set_connection_timeout(config_.connection_timeout_seconds, 0);
  client.set_read_timeout(config_.read_timeout_seconds, 0);
  client.set_write_timeout(60, 0);
  client.set_follow_location(true);
  client.set_keep_alive(false);
  client.enable_server_certificate_verification(true);
  client.set_default_headers({{"User-Agent", "Koda/0.1"}});
  RequestCancellation request_cancellation(client, request.cancellation);

  httplib::Headers headers = {
      {"Accept", "text/event-stream"},
  };
  if (!trim(config_.api_key).empty()) {
    headers.emplace("Authorization", "Bearer " + config_.api_key);
  }
  for (const auto& [name, value] : config_.headers) {
    headers.erase(name);
    headers.emplace(name, value);
  }
  if (!request.session_id.empty()) headers.emplace("X-Session-Id", request.session_id);
  // Post() 的重载会追加 Content-Type，先移除配置中的同名头以避免重复。
  headers.erase("Content-Type");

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

  auto result = client.Post(
      path,
      headers,
      body,
      "application/json",
      [&](const char* data, std::size_t size) {
        if (request.cancellation &&
            request.cancellation->load(std::memory_order_acquire)) {
          callback_stopped = true;
          return false;
        }
        if (error_body.size() < 1024 * 1024) {
          error_body.append(data, size);
        }
        for (const auto& payload : sse.feed(data, size)) {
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
  request_cancellation.stop();

  if (stream_error) std::rethrow_exception(stream_error);
  if (request.cancellation && request.cancellation->load(std::memory_order_acquire)) {
    throw OperationCancelledError("模型请求已取消");
  }
  if (!result) {
    if (callback_stopped) throw OperationCancelledError("模型请求已取消");
    throw LLMError("network", transport_error(result.error()));
  }
  if (result->status < 200 || result->status >= 300) {
    const auto message = response_error_message(error_body);
    const auto kind = classify_http_error(result->status, "", message);
    throw LLMError(kind, "模型服务返回 " + std::to_string(result->status) + "：" + message, result->status);
  }
  const auto content_type = result->get_header_value("Content-Type");
  if (!content_type.empty() && content_type.find("text/event-stream") == std::string::npos) {
    throw LLMError("protocol", "模型服务没有返回 text/event-stream 响应");
  }

  if (auto payload = sse.finish()) {
    if (!decoder.push(*payload, handler)) throw OperationCancelledError("模型请求已取消");
  }
  decoder.finish(handler);
}

}  // namespace koda
