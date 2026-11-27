#pragma once

#include "../common/util.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace koda {

inline constexpr std::string_view kDefaultCompactionReasoningEffort = "default";

struct Usage {
  std::int64_t input = 0;
  std::int64_t output = 0;
  std::int64_t reasoning = 0;
  std::int64_t cache_read = 0;
  std::int64_t cache_write = 0;
};

struct Todo {
  std::string content;
  std::string status;
};

struct Session {
  std::string id;
  std::string title;
  std::string directory;
  std::string agent;
  std::string model_config_id;
  std::string prompt_profile_id;
  std::optional<std::string> reasoning_effort;
  std::optional<std::string> compaction_reasoning_effort;
  std::string model;
  std::int64_t created_at = 0;
  std::int64_t updated_at = 0;
  std::optional<std::int64_t> pinned_at;
  Usage usage;
  std::vector<Todo> todos;
};

Usage add_usage(const Usage& left, const Usage& right);
Json usage_json(const Usage& usage);
Usage usage_from_json(const Json& value);
Json todo_json(const Todo& todo);
Todo todo_from_json(const Json& value);
Json session_json(const Session& session);
Session session_from_json(const Json& value);

}  // namespace koda
