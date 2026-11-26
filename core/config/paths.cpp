#include "paths.h"

#include "../common/errors.h"
#include "../common/util.h"

#include <regex>

namespace koda {

AppPaths AppPaths::fixed() {
  const auto home = default_home_dir() / "koda";
  const auto state = home / ".koda";
  return {
      home,
      state,
      state / "config",
      state / "prompt",
      state / "sessions",
      state / "tool-output",
      state / "compaction-contexts",
      state / "workspaces.json",
      state / "permissions.json",
  };
}

std::filesystem::path AppPaths::session_directory(const std::string& session_id) const {
  if (!std::regex_match(session_id, std::regex(R"(^[A-Za-z0-9_-]{1,100}$)"))) {
    throw ValidationError("会话 ID 不合法");
  }
  return sessions / session_id;
}

}  // namespace koda
