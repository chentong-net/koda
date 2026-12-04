#include "http_client.h"

#include <stdexcept>

namespace koda {

HttpClientFactory default_http_client_factory() {
  throw std::runtime_error(
      "当前构建未启用默认 HTTP 客户端，"
      "请通过 CoreOptions::http_client_factory 注入实现");
}

}  // namespace koda
