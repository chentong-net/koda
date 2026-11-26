#include "errors.h"

namespace koda {

KodaError::KodaError(std::string message, int status, std::string code)
    : std::runtime_error(std::move(message)), status_(status), code_(std::move(code)) {}

int KodaError::status() const noexcept {
  return status_;
}

const std::string& KodaError::code() const noexcept {
  return code_;
}

ValidationError::ValidationError(std::string message)
    : KodaError(std::move(message), 422, "validation_error") {}

NotFoundError::NotFoundError(std::string message)
    : KodaError(std::move(message), 404, "not_found") {}

ConflictError::ConflictError(std::string message)
    : KodaError(std::move(message), 409, "conflict") {}

ToolFailure::ToolFailure(std::string message, std::string kind, bool retryable)
    : std::runtime_error(std::move(message)), kind_(std::move(kind)), retryable_(retryable) {}

const std::string& ToolFailure::kind() const noexcept {
  return kind_;
}

bool ToolFailure::retryable() const noexcept {
  return retryable_;
}

}  // namespace koda
