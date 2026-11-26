#pragma once

#include "../common/util.h"

#include <functional>
#include <map>
#include <mutex>
#include <vector>

namespace koda {

using EventListener = std::function<void(const Json&)>;

class EventHub {
 public:
  std::uint64_t subscribe(const std::string& session_id, EventListener listener);
  void unsubscribe(const std::string& session_id, std::uint64_t subscription_id);
  void publish(const Json& event) const;

 private:
  struct Entry {
    std::uint64_t id;
    EventListener listener;
  };

  mutable std::mutex mutex_;
  std::map<std::string, std::vector<Entry>> listeners_;
  std::uint64_t next_id_ = 1;
};

}  // namespace koda
