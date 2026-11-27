#pragma once

#include "../agent/agent.h"
#include "../config/paths.h"
#include "../session/runtime.h"

#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>

namespace koda {

class PermissionService {
 public:
  explicit PermissionService(AppPaths paths);

  void assert_permission(
      const std::shared_ptr<SessionHandle>& handle,
      const Agent& agent,
      const std::string& call_id,
      const std::string& action,
      const std::vector<std::string>& resources,
      const std::vector<std::string>& save_patterns,
      std::shared_ptr<std::atomic<bool>> cancellation = {});
  void reply(
      const std::shared_ptr<SessionHandle>& handle,
      const std::string& request_id,
      const std::string& reply,
      const std::optional<std::string>& feedback = std::nullopt);
  Json pending(const std::shared_ptr<SessionHandle>& handle) const;

 private:
  struct ReplyResult {
    std::string reply;
    std::optional<std::string> feedback;
  };

  struct Waiter {
    std::mutex mutex;
    std::condition_variable condition;
    bool done = false;
    ReplyResult result;
  };

  struct SavedRule {
    std::string directory;
    std::string action;
    std::string resource;
    bool exact = false;
  };

  std::string evaluate(
      const std::string& directory,
      const Agent& agent,
      const std::string& action,
      const std::vector<std::string>& resources) const;
  std::vector<SavedRule> load_saved() const;
  void remember(
      const std::string& directory,
      const std::string& action,
      const std::vector<std::string>& patterns,
      bool exact = false);
  static std::string strictest(const std::string& left, const std::string& right);

  AppPaths paths_;
  mutable std::mutex mutex_;
  std::map<std::string, std::shared_ptr<Waiter>> waiters_;
  mutable std::recursive_mutex storage_mutex_;
};

}  // namespace koda
