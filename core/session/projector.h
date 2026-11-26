#pragma once

#include "types.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace koda {

struct ProjectedState {
  Session session;
  std::vector<Json> messages;
  std::map<std::string, Json> pending_inputs;
  std::map<std::string, Json> pending_permissions;
  std::map<std::string, Json> pending_questions;
  std::optional<Json> task;
  bool running = false;
  std::optional<std::string> active_compaction_id;
  std::int64_t last_seq = 0;
  std::map<std::string, std::size_t> message_index;
  std::map<std::string, std::int64_t> message_seq;
  std::map<std::string, std::pair<std::string, std::size_t>> tool_index;
};

ProjectedState create_projected_state(Session session);
ProjectedState project_events(Session session, const std::vector<Json>& events);
void apply_event(ProjectedState& state, const Json& event);
std::vector<Json> pending_input_list(const ProjectedState& state);
Json render_task_state(const std::optional<Json>& task, const std::vector<Todo>& todos);

}  // namespace koda
