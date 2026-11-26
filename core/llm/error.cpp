#include "error.h"

#include "../common/util.h"

namespace koda {

LLMError::LLMError(
    std::string kind,
    std::string message,
    std::optional<int> status)
    : std::runtime_error(std::move(message)), kind_(std::move(kind)), status_(status) {}

const std::string& LLMError::kind() const noexcept {
  return kind_;
}

std::optional<int> LLMError::status() const noexcept {
  return status_;
}

bool LLMError::retryable() const noexcept {
  return kind_ == "rate_limit" || kind_ == "network" || kind_ == "server";
}

std::string classify_http_error(
    int status,
    const std::string& code,
    const std::string& message) {
  const auto text = lower_ascii(code + " " + message);
  if (status == 401 || status == 403) return "auth";
  if (status == 429) return "rate_limit";
  if (status >= 500) return "server";
  if (status == 413 || text.find("context_length_exceeded") != std::string::npos ||
      text.find("context length") != std::string::npos ||
      text.find("maximum context") != std::string::npos ||
      text.find("context window") != std::string::npos ||
      text.find("too many tokens") != std::string::npos ||
      text.find("reduce the length") != std::string::npos ||
      text.find("prompt is too long") != std::string::npos) {
    return "context_overflow";
  }
  if (status == 400 || status == 404 || status == 422) return "invalid_request";
  return status >= 400 ? "invalid_request" : "unknown";
}

}  // namespace koda
