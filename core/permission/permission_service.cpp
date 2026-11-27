#include "permission_service.h"

#include "../common/errors.h"
#include "../common/log.h"

#include <chrono>
#include <set>

namespace koda {
namespace {

auto logger = create_logger("permission");

int effect_weight(const std::string& effect) {
  if (effect == "allow") return 0;
  if (effect == "ask") return 1;
  return 2;
}

}  // namespace

PermissionService::PermissionService(AppPaths paths) : paths_(std::move(paths)) {}

void PermissionService::assert_permission(
    const std::shared_ptr<SessionHandle>& handle,
    const Agent& agent,
    const std::string& call_id,
    const std::string& action,
    const std::vector<std::string>& resources,
    const std::vector<std::string>& save_patterns,
    std::shared_ptr<std::atomic<bool>> cancellation) {
  const auto state = handle->snapshot();
  const auto effect = evaluate(state.session.directory, agent, action, resources);
  if (effect == "allow") return;
  if (effect == "deny") {
    throw PermissionDeclinedError("权限规则不允许执行该操作（" + action + "）");
  }

  const auto request_id = new_id("per");
  auto waiter = std::make_shared<Waiter>();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    waiters_[request_id] = waiter;
  }
  try {
    handle->append({
        {"type", "permission.asked"},
        {"timestamp", now_ms()},
        {"requestID", request_id},
        {"callID", call_id},
        {"action", action},
        {"resources", resources},
        {"save", save_patterns},
    });
  } catch (...) {
    std::lock_guard<std::mutex> lock(mutex_);
    waiters_.erase(request_id);
    throw;
  }

  std::unique_lock<std::mutex> wait_lock(waiter->mutex);
  while (!waiter->done) {
    if (cancellation && cancellation->load(std::memory_order_acquire)) {
      wait_lock.unlock();
      {
        std::lock_guard<std::mutex> lock(mutex_);
        waiters_.erase(request_id);
      }
      handle->append({
          {"type", "permission.replied"},
          {"timestamp", now_ms()},
          {"requestID", request_id},
          {"reply", "reject"},
          {"feedback", "回合已中断，审批已取消"},
      });
      throw PermissionDeclinedError("回合已中断，审批已取消");
    }
    waiter->condition.wait_for(wait_lock, std::chrono::milliseconds(100));
  }
  if (waiter->result.reply == "reject") {
    throw PermissionDeclinedError(
        waiter->result.feedback && !waiter->result.feedback->empty()
            ? "用户拒绝执行：" + *waiter->result.feedback
            : "用户拒绝执行该操作");
  }
}

void PermissionService::reply(
    const std::shared_ptr<SessionHandle>& handle,
    const std::string& request_id,
    const std::string& reply,
    const std::optional<std::string>& feedback) {
  if (reply != "once" && reply != "always" && reply != "reject") {
    throw ValidationError("审批回应不合法");
  }
  const auto state = handle->snapshot();
  const auto iterator = state.pending_permissions.find(request_id);
  if (iterator == state.pending_permissions.end()) {
    throw NotFoundError("审批请求不存在或已经处理过了");
  }
  if (reply == "always") {
    const auto& request = iterator->second;
    std::vector<std::string> patterns;
    bool exact = false;
    if (request.contains("save") && request["save"].is_array()) {
      for (const auto& pattern : request["save"]) {
        if (pattern.is_string()) patterns.push_back(pattern.get<std::string>());
      }
    }
    if (patterns.empty() && request.contains("resources") &&
        request["resources"].is_array()) {
      for (const auto& resource : request["resources"]) {
        if (resource.is_string()) patterns.push_back(resource.get<std::string>());
      }
      exact = !patterns.empty();
    }
    remember(
        state.session.directory,
        json_string(request, "action"),
        patterns,
        exact);
  }

  Json event = {
      {"type", "permission.replied"},
      {"timestamp", now_ms()},
      {"requestID", request_id},
      {"reply", reply},
  };
  if (feedback && !feedback->empty()) event["feedback"] = *feedback;
  handle->append(std::move(event));

  std::shared_ptr<Waiter> waiter;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto waiter_iterator = waiters_.find(request_id);
    if (waiter_iterator != waiters_.end()) {
      waiter = waiter_iterator->second;
      waiters_.erase(waiter_iterator);
    }
  }
  if (waiter) {
    {
      std::lock_guard<std::mutex> lock(waiter->mutex);
      waiter->result = {reply, feedback};
      waiter->done = true;
    }
    waiter->condition.notify_all();
  }
}

Json PermissionService::pending(const std::shared_ptr<SessionHandle>& handle) const {
  const auto state = handle->snapshot();
  Json result = Json::array();
  for (const auto& [id, request] : state.pending_permissions) {
    (void)id;
    result.push_back(request);
  }
  std::sort(result.begin(), result.end(), [](const Json& left, const Json& right) {
    return left.value("seq", std::int64_t{0}) < right.value("seq", std::int64_t{0});
  });
  return result;
}

std::string PermissionService::evaluate(
    const std::string& directory,
    const Agent& agent,
    const std::string& action,
    const std::vector<std::string>& resources) const {
  struct EvaluatedRule {
    PermissionRule rule;
    bool exact = false;
  };
  std::vector<EvaluatedRule> rules;
  for (const auto& rule : agent.permissions) {
    rules.push_back({rule, false});
  }
  for (const auto& rule : load_saved()) {
    if (rule.directory == directory) {
      rules.push_back({
          {rule.action, rule.resource, "allow"},
          rule.exact,
      });
    }
  }
  std::string strictest_effect = "allow";
  const auto targets = resources.empty() ? std::vector<std::string>{"*"} : resources;
  for (const auto& resource : targets) {
    std::string effect = "ask";
    for (const auto& rule : rules) {
      const bool resource_matches =
          rule.exact ? rule.rule.resource == resource
                     : match_wildcard(rule.rule.resource, resource);
      if (match_wildcard(rule.rule.action, action) && resource_matches) {
        effect = rule.rule.effect;
      }
    }
    strictest_effect = strictest(strictest_effect, effect);
  }
  return strictest_effect;
}

std::vector<PermissionService::SavedRule> PermissionService::load_saved() const {
  std::lock_guard<std::recursive_mutex> lock(storage_mutex_);
  std::error_code error;
  if (!fs::is_regular_file(paths_.permissions_file, error) || error) return {};
  try {
    const auto document = Json::parse(read_text_file(paths_.permissions_file));
    std::vector<SavedRule> result;
    if (!document.contains("rules") || !document["rules"].is_array()) return result;
    for (const auto& value : document["rules"]) {
      SavedRule rule{
          json_string(value, "directory"),
          json_string(value, "action"),
          json_string(value, "resource"),
          value.value("exact", false),
      };
      if (!rule.directory.empty() && !rule.action.empty() && !rule.resource.empty()) {
        result.push_back(std::move(rule));
      }
    }
    return result;
  } catch (const std::exception&) {
    return {};
  }
}

void PermissionService::remember(
    const std::string& directory,
    const std::string& action,
    const std::vector<std::string>& patterns,
    bool exact) {
  std::lock_guard<std::recursive_mutex> lock(storage_mutex_);
  auto rules = load_saved();
  std::set<std::tuple<std::string, std::string, std::string, bool>> known;
  for (const auto& rule : rules) {
    known.emplace(rule.directory, rule.action, rule.resource, rule.exact);
  }
  for (const auto& pattern : patterns) {
    if (pattern.empty()) continue;
    if (known.emplace(directory, action, pattern, exact).second) {
      rules.push_back({directory, action, pattern, exact});
    }
  }
  Json items = Json::array();
  for (const auto& rule : rules) {
    Json item = {
        {"directory", rule.directory},
        {"action", rule.action},
        {"resource", rule.resource},
    };
    if (rule.exact) item["exact"] = true;
    items.push_back(std::move(item));
  }
  write_text_atomic(
      paths_.permissions_file,
      Json{{"version", 1}, {"rules", items}}.dump(2) + "\n",
      0600);
  logger.info("已记住授权规则", {{"directory", directory}, {"action", action}});
}

std::string PermissionService::strictest(
    const std::string& left,
    const std::string& right) {
  return effect_weight(left) >= effect_weight(right) ? left : right;
}

}  // namespace koda
