#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace koda {

struct HttpHeaderLess {
  bool operator()(const std::string& left, const std::string& right) const noexcept;
};

using HttpHeaders = std::map<std::string, std::string, HttpHeaderLess>;

struct HttpRequest {
  std::string method;
  std::string url;
  HttpHeaders headers;
  std::string body;
  std::chrono::milliseconds connection_timeout{15000};
  std::chrono::milliseconds read_timeout{600000};
  std::chrono::milliseconds write_timeout{60000};
  // Zero leaves the response size limit to the implementation.
  std::size_t max_response_bytes = 0;
  bool follow_redirects = false;
  bool keep_alive = true;
  bool verify_tls = true;
  std::shared_ptr<std::atomic<bool>> cancellation;
};

struct HttpResponse {
  int status = 0;
  HttpHeaders headers;
};

enum class HttpClientErrorKind {
  connection,
  timeout,
  tls,
  cancelled,
  response_too_large,
  protocol,
  other,
};

class HttpClientError : public std::runtime_error {
 public:
  HttpClientError(HttpClientErrorKind kind, std::string message);

  HttpClientErrorKind kind() const noexcept;

 private:
  HttpClientErrorKind kind_;
};

using HttpResponseBodyHandler = std::function<bool(std::string_view)>;

class HttpClient {
 public:
  virtual ~HttpClient() = default;

  // Calls on_body for each response chunk and returns after the response ends.
  // Returning false from on_body aborts the request as a cancellation.
  virtual HttpResponse send(
      const HttpRequest& request,
      const HttpResponseBodyHandler& on_body) = 0;
};

// Called once per request and may be invoked from multiple session threads.
// Each returned client is used for that request only.
using HttpClientFactory =
    std::function<std::unique_ptr<HttpClient>()>;

// Returns the build-configured default request-scoped client factory.
// Builds without the default client throw std::runtime_error.
HttpClientFactory default_http_client_factory();
// Replaces an empty factory with the build-configured default.
HttpClientFactory normalize_http_client_factory(HttpClientFactory factory);

}  // namespace koda
