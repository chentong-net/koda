#pragma once

#include <stdexcept>
#include <string>

namespace koda {

class KodaError : public std::runtime_error {
 public:
  KodaError(std::string message, int status, std::string code = "error");
  int status() const noexcept;
  const std::string& code() const noexcept;

 private:
  int status_;
  std::string code_;
};

class ValidationError : public KodaError {
 public:
  explicit ValidationError(std::string message);
};

class NotFoundError : public KodaError {
 public:
  explicit NotFoundError(std::string message);
};

class ConflictError : public KodaError {
 public:
  explicit ConflictError(std::string message);
};

class ToolFailure : public std::runtime_error {
 public:
  ToolFailure(std::string message, std::string kind = "internal", bool retryable = false);
  const std::string& kind() const noexcept;
  bool retryable() const noexcept;

 private:
  std::string kind_;
  bool retryable_;
};

class PermissionDeclinedError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class OperationCancelledError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

}  // namespace koda
