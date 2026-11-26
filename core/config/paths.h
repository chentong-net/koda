#pragma once

#include <filesystem>

namespace koda {

struct AppPaths {
  std::filesystem::path home;
  std::filesystem::path state;
  std::filesystem::path config;
  std::filesystem::path prompt;
  std::filesystem::path sessions;
  std::filesystem::path tool_output;
  std::filesystem::path compaction;
  std::filesystem::path workspaces_file;
  std::filesystem::path permissions_file;

  static AppPaths fixed();
  std::filesystem::path session_directory(const std::string& session_id) const;
};

}  // namespace koda
