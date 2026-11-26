#pragma once

#include "common/util.h"

#include <filesystem>

namespace koda_server {

struct ServerConfig {
  std::string host = "127.0.0.1";
  int port = 8080;
  std::string cors_origin = "*";
  std::string log_level = "info";
  std::filesystem::path config_file;
};

ServerConfig load_server_config(const std::filesystem::path& working_directory);

}  // namespace koda_server
