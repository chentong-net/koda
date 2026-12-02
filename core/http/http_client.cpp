#include "http_client.h"

#include <algorithm>
#include <utility>

namespace koda {

bool HttpHeaderLess::operator()(
    const std::string& left,
    const std::string& right) const noexcept {
  const auto lower = [](unsigned char value) {
    return value >= 'A' && value <= 'Z'
               ? static_cast<unsigned char>(value - 'A' + 'a')
               : value;
  };
  return std::lexicographical_compare(
      left.begin(),
      left.end(),
      right.begin(),
      right.end(),
      [&](char lhs, char rhs) {
        return lower(static_cast<unsigned char>(lhs)) <
               lower(static_cast<unsigned char>(rhs));
      });
}

HttpClientError::HttpClientError(HttpClientErrorKind kind, std::string message)
    : std::runtime_error(std::move(message)), kind_(kind) {}

HttpClientErrorKind HttpClientError::kind() const noexcept {
  return kind_;
}

HttpClientFactory normalize_http_client_factory(HttpClientFactory factory) {
  return factory ? std::move(factory) : default_http_client_factory();
}

}  // namespace koda
