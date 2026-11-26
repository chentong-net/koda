#pragma once

#include <optional>
#include <stdexcept>
#include <string>

namespace koda {

class LLMError : public std::runtime_error {
 public:
  LLMError(std::string kind, std::string message, std::optional<int> status = std::nullopt);
  const std::string& kind() const noexcept;
  std::optional<int> status() const noexcept;
  bool retryable() const noexcept;

 private:
  std::string kind_;
  std::optional<int> status_;
};

std::string classify_http_error(int status, const std::string& code, const std::string& message);

}  // namespace koda
