#include "http_client.h"

#include "../common/util.h"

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
#include <cstdint>
#include <exception>
#include <mutex>
#include <thread>
#include <utility>

namespace koda {
namespace {

HttpClientErrorKind classify_error(httplib::Error error) {
  switch (error) {
    case httplib::Error::Canceled:
      return HttpClientErrorKind::cancelled;
    case httplib::Error::ConnectionTimeout:
    case httplib::Error::Timeout:
      return HttpClientErrorKind::timeout;
    case httplib::Error::SSLConnection:
    case httplib::Error::SSLLoadingCerts:
    case httplib::Error::SSLServerVerification:
    case httplib::Error::SSLServerHostnameVerification:
      return HttpClientErrorKind::tls;
    case httplib::Error::ExceedMaxPayloadSize:
      return HttpClientErrorKind::response_too_large;
    case httplib::Error::Connection:
    case httplib::Error::ConnectionClosed:
      return HttpClientErrorKind::connection;
    default:
      return HttpClientErrorKind::other;
  }
}

std::pair<time_t, time_t> timeout_parts(
    std::chrono::milliseconds timeout) {
  if (timeout.count() <= 0) return {0, 0};
  const auto seconds =
      std::chrono::duration_cast<std::chrono::seconds>(timeout);
  const auto microseconds =
      std::chrono::duration_cast<std::chrono::microseconds>(timeout - seconds);
  return {
      static_cast<time_t>(seconds.count()),
      static_cast<time_t>(microseconds.count()),
  };
}

void configure_timeout(
    httplib::Client& client,
    std::chrono::milliseconds connection,
    std::chrono::milliseconds read,
    std::chrono::milliseconds write) {
  const auto [connection_seconds, connection_microseconds] =
      timeout_parts(connection);
  const auto [read_seconds, read_microseconds] = timeout_parts(read);
  const auto [write_seconds, write_microseconds] = timeout_parts(write);
  client.set_connection_timeout(connection_seconds, connection_microseconds);
  client.set_read_timeout(read_seconds, read_microseconds);
  client.set_write_timeout(write_seconds, write_microseconds);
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
    while (!stopping_) {
      if (cancelled_->load(std::memory_order_acquire)) {
        lock.unlock();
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

class HttplibHttpClient final : public HttpClient {
 public:
  HttpResponse send(
      const HttpRequest& request,
      const HttpResponseBodyHandler& on_body) override {
    const auto parsed = parse_http_url(request.url);
    if (!parsed) {
      throw HttpClientError(
          HttpClientErrorKind::protocol,
          "HTTP 请求地址不是合法 URL");
    }
    if (request.cancellation &&
        request.cancellation->load(std::memory_order_acquire)) {
      throw HttpClientError(
          HttpClientErrorKind::cancelled,
          "HTTP 请求已取消");
    }

    httplib::Client client(
        parsed->scheme + "://" + parsed->host + ":" +
        std::to_string(parsed->port));
    configure_timeout(
        client,
        request.connection_timeout,
        request.read_timeout,
        request.write_timeout);
    client.set_follow_location(request.follow_redirects);
    client.set_keep_alive(request.keep_alive);
    client.enable_server_certificate_verification(request.verify_tls);
    if (request.max_response_bytes > 0) {
      client.set_payload_max_length(request.max_response_bytes);
    }
    RequestCancellation cancellation(client, request.cancellation);

    httplib::Request raw_request;
    raw_request.method = request.method;
    raw_request.path =
        parsed->base_path.empty() ? "/" : parsed->base_path;
    raw_request.body = request.body;
    for (const auto& [name, value] : request.headers) {
      raw_request.headers.emplace(name, value);
    }

    std::exception_ptr callback_error;
    raw_request.content_receiver =
        [&](const char* data, std::size_t size, std::size_t, std::size_t) {
          if (!on_body) return true;
          try {
            return on_body(std::string_view(data, size));
          } catch (...) {
            callback_error = std::current_exception();
            return false;
          }
        };

    httplib::Response raw_response;
    httplib::Error error = httplib::Error::Success;
    const bool sent = client.send(raw_request, raw_response, error);
    cancellation.stop();

    if (callback_error) std::rethrow_exception(callback_error);
    if (request.cancellation &&
        request.cancellation->load(std::memory_order_acquire)) {
      throw HttpClientError(
          HttpClientErrorKind::cancelled,
          "HTTP 请求已取消");
    }
    if (!sent) {
      throw HttpClientError(
          classify_error(error),
          "HTTP 请求失败：" + httplib::to_string(error));
    }

    HttpResponse response;
    response.status = raw_response.status;
    for (const auto& [name, value] : raw_response.headers) {
      response.headers[name] = value;
    }
    return response;
  }
};

}  // namespace

HttpClientFactory default_http_client_factory() {
  return [] {
    return std::make_unique<HttplibHttpClient>();
  };
}

}  // namespace koda
