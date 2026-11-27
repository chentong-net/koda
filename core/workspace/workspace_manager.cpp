#include "workspace_manager.h"

#include "../common/errors.h"
#include "../common/log.h"

#include <algorithm>
#include <set>

namespace koda {
namespace {

auto logger = create_logger("workspace");

bool compare_workspaces(const Workspace& left, const Workspace& right) {
  const bool left_default = left.name == "默认工作区";
  const bool right_default = right.name == "默认工作区";
  if (left_default != right_default) return left_default;
  if (left.pinned_at || right.pinned_at) {
    if (!left.pinned_at) return false;
    if (!right.pinned_at) return true;
    if (*left.pinned_at != *right.pinned_at) return *left.pinned_at > *right.pinned_at;
  }
  return left.created_at < right.created_at;
}

}  // namespace

WorkspaceManager::WorkspaceManager(
    AppPaths paths,
    std::string default_directory,
    SessionLister list_sessions,
    SessionDeleter delete_sessions)
    : paths_(std::move(paths)),
      default_directory_(fs::absolute(expand_home(default_directory))),
      list_sessions_(std::move(list_sessions)),
      delete_sessions_(std::move(delete_sessions)) {}

void WorkspaceManager::initialize() {
  std::lock_guard<std::mutex> lock(mutex_);
  ensure_directory(default_directory_, 0700);
  write(synchronized());
}

std::vector<Workspace> WorkspaceManager::list() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return synchronized();
}

Workspace WorkspaceManager::add(const std::string& directory) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (trim(directory).empty()) {
    throw ValidationError("工作区目录不能为空");
  }
  const auto resolved = fs::absolute(expand_home(trim(directory))).lexically_normal();
  std::error_code error;
  if (!fs::is_directory(resolved, error) || error) {
    throw ValidationError("工作区目录不存在或不是目录");
  }
  auto workspaces = synchronized();
  const auto found = std::find_if(workspaces.begin(), workspaces.end(), [&](const Workspace& item) {
    return item.directory == resolved.generic_string();
  });
  if (found != workspaces.end()) return *found;
  Workspace workspace{
      new_id("ws"),
      name_for(resolved, default_directory_),
      resolved.generic_string(),
      now_ms(),
      now_ms(),
      std::nullopt,
  };
  workspaces.push_back(workspace);
  write(workspaces);
  logger.info("已添加工作区", {{"workspaceID", workspace.id}, {"directory", workspace.directory}});
  return workspace;
}

Workspace WorkspaceManager::rename(const std::string& id, const std::string& name) {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto normalized = trim(name);
  if (normalized.empty()) throw ValidationError("工作区名称不能为空");
  auto workspaces = synchronized();
  const auto iterator = std::find_if(workspaces.begin(), workspaces.end(), [&](const Workspace& item) {
    return item.id == id;
  });
  if (iterator == workspaces.end()) throw NotFoundError("工作区不存在");
  if (iterator->directory == default_directory_.generic_string()) {
    throw ValidationError("默认工作区不能重命名");
  }
  iterator->name = normalized;
  iterator->updated_at = now_ms();
  auto result = *iterator;
  write(workspaces);
  return result;
}

Workspace WorkspaceManager::pin(const std::string& id, bool pinned) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto workspaces = synchronized();
  const auto iterator = std::find_if(workspaces.begin(), workspaces.end(), [&](const Workspace& item) {
    return item.id == id;
  });
  if (iterator == workspaces.end()) throw NotFoundError("工作区不存在");
  if (iterator->directory == default_directory_.generic_string()) {
    throw ValidationError("默认工作区始终位于第一位");
  }
  iterator->pinned_at = pinned
                            ? std::optional<std::int64_t>(now_ms())
                            : std::nullopt;
  iterator->updated_at = now_ms();
  auto result = *iterator;
  write(workspaces);
  return result;
}

int WorkspaceManager::remove(const std::string& id) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto workspaces = synchronized();
  const auto iterator = std::find_if(workspaces.begin(), workspaces.end(), [&](const Workspace& item) {
    return item.id == id;
  });
  if (iterator == workspaces.end()) throw NotFoundError("工作区不存在");
  if (iterator->directory == default_directory_.generic_string()) {
    throw ValidationError("默认工作区不能删除");
  }
  const auto directory = iterator->directory;
  const int deleted_sessions = delete_sessions_(directory);
  workspaces.erase(iterator);
  write(workspaces);
  logger.info("已删除工作区", {
      {"workspaceID", id},
      {"directory", directory},
      {"deletedSessions", deleted_sessions},
  });
  return deleted_sessions;
}

std::optional<Workspace> WorkspaceManager::get(const std::string& id) const {
  std::lock_guard<std::mutex> lock(mutex_);
  for (const auto& workspace : synchronized()) {
    if (workspace.id == id) return workspace;
  }
  return std::nullopt;
}

std::optional<Workspace> WorkspaceManager::find_by_directory(
    const std::string& directory) const {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto resolved = fs::absolute(expand_home(directory)).lexically_normal().generic_string();
  for (const auto& workspace : synchronized()) {
    if (workspace.directory == resolved) return workspace;
  }
  return std::nullopt;
}

std::vector<Workspace> WorkspaceManager::synchronized() const {
  std::vector<Workspace> workspaces;
  std::error_code error;
  if (fs::is_regular_file(paths_.workspaces_file, error) && !error) {
    try {
      const auto document = Json::parse(read_text_file(paths_.workspaces_file));
      if (document.contains("workspaces") && document["workspaces"].is_array()) {
        for (const auto& value : document["workspaces"]) {
          try {
            workspaces.push_back(workspace_from_json(value));
          } catch (const std::exception&) {
          }
        }
      }
    } catch (const std::exception&) {
    }
  }

  const auto default_string = default_directory_.generic_string();
  const auto default_iterator = std::find_if(workspaces.begin(), workspaces.end(), [&](const Workspace& item) {
    return item.directory == default_string;
  });
  if (default_iterator == workspaces.end()) {
    workspaces.push_back({
        new_id("ws"),
        "默认工作区",
        default_string,
        now_ms(),
        now_ms(),
        std::nullopt,
    });
  } else {
    default_iterator->name = "默认工作区";
    default_iterator->pinned_at.reset();
  }

  std::set<std::string> known;
  for (const auto& workspace : workspaces) known.insert(workspace.directory);
  for (const auto& session : list_sessions_()) {
    if (known.insert(session.directory).second) {
      workspaces.push_back({
          new_id("ws"),
          name_for(fs::path(session.directory), default_directory_),
          session.directory,
          session.created_at,
          session.updated_at,
          std::nullopt,
      });
    }
  }
  std::sort(workspaces.begin(), workspaces.end(), compare_workspaces);
  return workspaces;
}

void WorkspaceManager::write(const std::vector<Workspace>& workspaces) const {
  ensure_directory(paths_.state, 0700);
  Json items = Json::array();
  for (const auto& workspace : workspaces) items.push_back(workspace_json(workspace));
  write_text_atomic(
      paths_.workspaces_file,
      Json{{"version", 1}, {"workspaces", items}}.dump(2) + "\n",
      0600);
}

std::string WorkspaceManager::name_for(
    const fs::path& directory,
    const fs::path& default_directory) {
  if (directory.lexically_normal() == default_directory.lexically_normal()) return "默认工作区";
  const auto name = directory.filename().generic_string();
  return name.empty() ? directory.generic_string() : name;
}

}  // namespace koda
