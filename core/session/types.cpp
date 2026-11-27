#include "types.h"

#include "../common/errors.h"

namespace koda {

Usage add_usage(const Usage& left, const Usage& right) {
  return {
      left.input + right.input,
      left.output + right.output,
      left.reasoning + right.reasoning,
      left.cache_read + right.cache_read,
      left.cache_write + right.cache_write,
  };
}

Json usage_json(const Usage& usage) {
  return {
      {"input", usage.input},
      {"output", usage.output},
      {"reasoning", usage.reasoning},
      {"cacheRead", usage.cache_read},
      {"cacheWrite", usage.cache_write},
  };
}

Usage usage_from_json(const Json& value) {
  Usage usage;
  usage.input = value.value("input", std::int64_t{0});
  usage.output = value.value("output", std::int64_t{0});
  usage.reasoning = value.value("reasoning", std::int64_t{0});
  usage.cache_read = value.value("cacheRead", std::int64_t{0});
  usage.cache_write = value.value("cacheWrite", std::int64_t{0});
  return usage;
}

Json todo_json(const Todo& todo) {
  return {{"content", todo.content}, {"status", todo.status}};
}

Todo todo_from_json(const Json& value) {
  Todo todo;
  todo.content = json_string(value, "content");
  todo.status = json_string(value, "status");
  if (todo.status != "pending" && todo.status != "in_progress" && todo.status != "completed") {
    throw ValidationError("待办状态不合法");
  }
  return todo;
}

Json session_json(const Session& session) {
  Json result = {
      {"id", session.id},
      {"title", session.title},
      {"directory", session.directory},
      {"agent", session.agent},
      {"modelConfigID", session.model_config_id},
      {"promptProfileID", session.prompt_profile_id},
      {"model", session.model},
      {"createdAt", session.created_at},
      {"updatedAt", session.updated_at},
      {"usage", usage_json(session.usage)},
      {"todos", Json::array()},
  };
  if (session.reasoning_effort) result["reasoningEffort"] = *session.reasoning_effort;
  result["compactionReasoningEffort"] =
      session.compaction_reasoning_effort.value_or(std::string(kDefaultCompactionReasoningEffort));
  if (session.pinned_at) result["pinnedAt"] = *session.pinned_at;
  for (const auto& todo : session.todos) result["todos"].push_back(todo_json(todo));
  return result;
}

Session session_from_json(const Json& value) {
  if (!value.is_object()) throw ValidationError("会话结构不合法");
  Session session;
  session.id = json_string(value, "id");
  session.title = json_string(value, "title");
  session.directory = json_string(value, "directory");
  session.agent = json_string(value, "agent");
  session.model_config_id = json_string(value, "modelConfigID");
  session.prompt_profile_id = json_string(value, "promptProfileID");
  session.model = json_string(value, "model");
  if (value.contains("reasoningEffort") && value["reasoningEffort"].is_string()) {
    session.reasoning_effort = value["reasoningEffort"].get<std::string>();
  }
  if (value.contains("compactionReasoningEffort") &&
      value["compactionReasoningEffort"].is_string()) {
    const auto effort = value["compactionReasoningEffort"].get<std::string>();
    if (effort != kDefaultCompactionReasoningEffort) {
      session.compaction_reasoning_effort = effort;
    }
  }
  session.created_at = value.value("createdAt", std::int64_t{0});
  session.updated_at = value.value("updatedAt", std::int64_t{0});
  if (value.contains("pinnedAt") && value["pinnedAt"].is_number()) {
    session.pinned_at = value["pinnedAt"].get<std::int64_t>();
  }
  if (value.contains("usage")) session.usage = usage_from_json(value["usage"]);
  if (value.contains("todos") && value["todos"].is_array()) {
    for (const auto& item : value["todos"]) session.todos.push_back(todo_from_json(item));
  }
  if (session.id.empty() || session.directory.empty() || session.model_config_id.empty() ||
      session.prompt_profile_id.empty()) {
    throw ValidationError("会话缺少必要字段");
  }
  return session;
}

}  // namespace koda
