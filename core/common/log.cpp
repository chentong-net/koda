#include "log.h"

#include "util.h"

#include <iostream>

namespace koda {
namespace {

std::shared_ptr<std::atomic<LogLevel>> log_threshold() {
  static auto threshold = std::make_shared<std::atomic<LogLevel>>(LogLevel::info);
  return threshold;
}
std::mutex log_mutex;

}  // namespace

Logger::Logger(std::string scope, std::shared_ptr<std::atomic<LogLevel>> threshold)
    : scope_(std::move(scope)), threshold_(std::move(threshold)) {}

Logger Logger::child(std::string_view scope) const {
  return Logger(scope_ + "." + std::string(scope), threshold_);
}

void Logger::debug(std::string_view message, const nlohmann::json& data) const {
  write(LogLevel::debug, message, data);
}

void Logger::info(std::string_view message, const nlohmann::json& data) const {
  write(LogLevel::info, message, data);
}

void Logger::warn(std::string_view message, const nlohmann::json& data) const {
  write(LogLevel::warn, message, data);
}

void Logger::error(std::string_view message, const nlohmann::json& data) const {
  write(LogLevel::error, message, data);
}

void Logger::write(LogLevel level, std::string_view message, const nlohmann::json& data) const {
  if (static_cast<int>(level) < static_cast<int>(threshold_->load(std::memory_order_relaxed))) {
    return;
  }
  nlohmann::json entry = {
      {"time", utc_timestamp()},
      {"level", log_level_name(level)},
      {"scope", scope_},
      {"message", std::string(message)},
  };
  if (!data.is_null() && !data.empty()) {
    entry["data"] = data;
  }
  std::lock_guard<std::mutex> lock(log_mutex);
  std::cerr << entry.dump() << '\n';
}

LogLevel parse_log_level(std::string_view value) {
  const auto normalized = lower_ascii(std::string(value));
  if (normalized == "debug") return LogLevel::debug;
  if (normalized == "warn") return LogLevel::warn;
  if (normalized == "error") return LogLevel::error;
  return LogLevel::info;
}

std::string log_level_name(LogLevel value) {
  switch (value) {
    case LogLevel::debug:
      return "debug";
    case LogLevel::info:
      return "info";
    case LogLevel::warn:
      return "warn";
    case LogLevel::error:
      return "error";
  }
  return "info";
}

Logger create_logger(std::string_view scope) {
  return Logger(std::string(scope), log_threshold());
}

void set_global_log_level(LogLevel level) {
  log_threshold()->store(level, std::memory_order_relaxed);
}

}  // namespace koda
