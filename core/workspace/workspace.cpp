#include "workspace.h"

#include "../common/errors.h"

namespace koda {

Json workspace_json(const Workspace& workspace) {
  Json result = {
      {"id", workspace.id},
      {"name", workspace.name},
      {"directory", workspace.directory},
      {"createdAt", workspace.created_at},
      {"updatedAt", workspace.updated_at},
  };
  if (workspace.pinned_at) result["pinnedAt"] = *workspace.pinned_at;
  return result;
}

Workspace workspace_from_json(const Json& value) {
  Workspace workspace;
  workspace.id = json_string(value, "id");
  workspace.name = json_string(value, "name");
  workspace.directory = json_string(value, "directory");
  workspace.created_at = value.value("createdAt", std::int64_t{0});
  workspace.updated_at = value.value("updatedAt", std::int64_t{0});
  if (value.contains("pinnedAt") && value["pinnedAt"].is_number()) {
    workspace.pinned_at = value["pinnedAt"].get<std::int64_t>();
  }
  if (workspace.id.empty() || workspace.name.empty() || workspace.directory.empty()) {
    throw ValidationError("工作区结构不合法");
  }
  return workspace;
}

}  // namespace koda
