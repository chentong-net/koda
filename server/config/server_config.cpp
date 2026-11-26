#include "server_config.h"

#include "common/log.h"

#include <toml.hpp>

namespace koda_server {
namespace {

constexpr const char* kDefaultConfig = R"(# Koda Server 配置

[server]
host = "127.0.0.1"
port = 8080
cors_origin = "*"
log_level = "info"
)";

}  // namespace

ServerConfig load_server_config(const std::filesystem::path& working_directory) {
  ServerConfig config;
  config.config_file = working_directory / "koda_server_config.toml";
  std::error_code error;
  if (!std::filesystem::exists(config.config_file, error) || error) {
    koda::write_text_atomic(config.config_file, kDefaultConfig, 0600);
  }

  toml::table document;
  try {
    document = toml::parse_file(config.config_file.string());
  } catch (const std::exception& exception) {
    throw std::runtime_error("无法解析 Server 配置：" + std::string(exception.what()));
  }
  const auto* server = document["server"].as_table();
  if (server == nullptr) throw std::runtime_error("Server 配置缺少 [server]");
  config.host = server->operator[]("host").value<std::string>().value_or("127.0.0.1");
  config.port = server->operator[]("port").value<int>().value_or(8080);
  config.cors_origin =
      server->operator[]("cors_origin").value<std::string>().value_or("*");
  config.log_level =
      server->operator[]("log_level").value<std::string>().value_or("info");
  if (config.host.empty()) throw std::runtime_error("Server host 不能为空");
  if (config.port <= 0 || config.port > 65535) {
    throw std::runtime_error("Server port 必须在 1 到 65535 之间");
  }
  const auto level = koda::parse_log_level(config.log_level);
  koda::set_global_log_level(level);
  return config;
}

}  // namespace koda_server
