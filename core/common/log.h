#pragma once

#include <nlohmann/json.hpp>

#include <atomic>
#include <mutex>
#include <string>
#include <string_view>

namespace koda {

enum class LogLevel {
  debug = 10,
  info = 20,
  warn = 30,
  error = 40,
};

class Logger {
 public:
  Logger(std::string scope, std::shared_ptr<std::atomic<LogLevel>> threshold);
  Logger child(std::string_view scope) const;

  void debug(std::string_view message, const nlohmann::json& data = {}) const;
  void info(std::string_view message, const nlohmann::json& data = {}) const;
  void warn(std::string_view message, const nlohmann::json& data = {}) const;
  void error(std::string_view message, const nlohmann::json& data = {}) const;

 private:
  void write(LogLevel level, std::string_view message, const nlohmann::json& data) const;

  std::string scope_;
  std::shared_ptr<std::atomic<LogLevel>> threshold_;
};

LogLevel parse_log_level(std::string_view value);
std::string log_level_name(LogLevel value);
Logger create_logger(std::string_view scope);
void set_global_log_level(LogLevel level);

}  // namespace koda
