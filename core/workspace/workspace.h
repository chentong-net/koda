#pragma once

#include "../common/util.h"

#include <cstdint>
#include <optional>
#include <string>

namespace koda {

struct Workspace {
  std::string id;
  std::string name;
  std::string directory;
  std::int64_t created_at = 0;
  std::int64_t updated_at = 0;
  std::optional<std::int64_t> pinned_at;
};

Json workspace_json(const Workspace& workspace);
Workspace workspace_from_json(const Json& value);

}  // namespace koda
