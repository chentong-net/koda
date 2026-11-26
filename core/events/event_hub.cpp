#include "event_hub.h"

#include "../common/log.h"

#include <algorithm>

namespace koda {
namespace {

auto logger = create_logger("events");

}  // namespace

std::uint64_t EventHub::subscribe(
    const std::string& session_id,
    EventListener listener) {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto id = next_id_++;
  listeners_[session_id].push_back({id, std::move(listener)});
  return id;
}

void EventHub::unsubscribe(
    const std::string& session_id,
    std::uint64_t subscription_id) {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto iterator = listeners_.find(session_id);
  if (iterator == listeners_.end()) return;
  auto& entries = iterator->second;
  entries.erase(
      std::remove_if(entries.begin(), entries.end(), [subscription_id](const Entry& entry) {
        return entry.id == subscription_id;
      }),
      entries.end());
  if (entries.empty()) listeners_.erase(iterator);
}

void EventHub::publish(const Json& event) const {
  const auto session_id = json_string(event, "sessionID");
  std::vector<EventListener> copy;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto iterator = listeners_.find(session_id);
    if (iterator == listeners_.end()) return;
    for (const auto& entry : iterator->second) copy.push_back(entry.listener);
  }
  for (const auto& listener : copy) {
    try {
      listener(event);
    } catch (const std::exception& exception) {
      logger.warn("事件订阅者处理失败", {
          {"sessionID", session_id},
          {"type", json_string(event, "type")},
          {"error", exception.what()},
      });
    }
  }
}

}  // namespace koda
