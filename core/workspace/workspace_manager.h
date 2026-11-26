#pragma once

#include "../config/paths.h"
#include "../session/types.h"
#include "workspace.h"

#include <functional>
#include <mutex>
#include <vector>

namespace koda {

class WorkspaceManager {
 public:
  using SessionLister = std::function<std::vector<Session>()>;
  using SessionDeleter = std::function<int(const std::string&)>;

  WorkspaceManager(
      AppPaths paths,
      std::string default_directory,
      SessionLister list_sessions,
      SessionDeleter delete_sessions);

  void initialize();
  std::vector<Workspace> list() const;
  Workspace add(const std::string& directory);
  Workspace rename(const std::string& id, const std::string& name);
  Workspace pin(const std::string& id, bool pinned);
  int remove(const std::string& id);
  std::optional<Workspace> get(const std::string& id) const;
  std::optional<Workspace> find_by_directory(const std::string& directory) const;

 private:
  std::vector<Workspace> synchronized() const;
  void write(const std::vector<Workspace>& workspaces) const;
  static std::string name_for(const fs::path& directory, const fs::path& default_directory);

  AppPaths paths_;
  fs::path default_directory_;
  SessionLister list_sessions_;
  SessionDeleter delete_sessions_;
  mutable std::mutex mutex_;
};

}  // namespace koda
