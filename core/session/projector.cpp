#include "projector.h"

#include "../common/log.h"

#include <algorithm>
#include <sstream>

namespace koda {
namespace {

auto logger = create_logger("session.projector");

void push_message(
    ProjectedState& state,
    Json message,
    std::int64_t seq) {
  const auto id = json_string(message, "id");
  state.message_index[id] = state.messages.size();
  state.message_seq[id] = seq;
  state.messages.push_back(std::move(message));
}

void apply_session_update(Session& session, const Json& event) {
  if (event.contains("title") && event["title"].is_string()) {
    session.title = event["title"].get<std::string>();
  }
  if (event.contains("model") && event["model"].is_string()) {
    session.model = event["model"].get<std::string>();
  }
  if (event.contains("modelConfigID") && event["modelConfigID"].is_string()) {
    session.model_config_id = event["modelConfigID"].get<std::string>();
  }
  if (event.contains("promptProfileID") && event["promptProfileID"].is_string()) {
    session.prompt_profile_id = event["promptProfileID"].get<std::string>();
  }
  if (event.contains("reasoningEffort")) {
    if (event["reasoningEffort"].is_null()) {
      session.reasoning_effort.reset();
    } else if (event["reasoningEffort"].is_string()) {
      session.reasoning_effort = event["reasoningEffort"].get<std::string>();
    }
  }
  if (event.contains("compactionReasoningEffort")) {
    if (event["compactionReasoningEffort"].is_null()) {
      session.compaction_reasoning_effort.reset();
    } else if (event["compactionReasoningEffort"].is_string()) {
      const auto effort = event["compactionReasoningEffort"].get<std::string>();
      if (effort == kDefaultCompactionReasoningEffort) {
        session.compaction_reasoning_effort.reset();
      } else {
        session.compaction_reasoning_effort = effort;
      }
    }
  }
  if (event.contains("usage")) session.usage = usage_from_json(event["usage"]);
  if (event.contains("pinnedAt")) {
    if (event["pinnedAt"].is_null()) {
      session.pinned_at.reset();
    } else if (event["pinnedAt"].is_number()) {
      session.pinned_at = event["pinnedAt"].get<std::int64_t>();
    }
  }
  session.updated_at = event.value("timestamp", session.updated_at);
}

Json* assistant_message(ProjectedState& state, const std::string& message_id) {
  const auto iterator = state.message_index.find(message_id);
  if (iterator == state.message_index.end()) return nullptr;
  auto& message = state.messages[iterator->second];
  if (json_string(message, "role") != "assistant") return nullptr;
  return &message;
}

}  // namespace

ProjectedState create_projected_state(Session session) {
  ProjectedState state;
  state.session = std::move(session);
  return state;
}

ProjectedState project_events(Session session, const std::vector<Json>& events) {
  auto state = create_projected_state(std::move(session));
  for (const auto& event : events) apply_event(state, event);
  return state;
}

void apply_event(ProjectedState& state, const Json& event) {
  const auto seq = event.value("seq", std::int64_t{0});
  state.last_seq = std::max(state.last_seq, seq);
  const auto type = json_string(event, "type");

  if (type == "session.created" && event.contains("session")) {
    state.session = session_from_json(event["session"]);
  } else if (type == "session.updated") {
    apply_session_update(state.session, event);
  } else if (type == "session.todos" && event.contains("todos")) {
    state.session.todos.clear();
    for (const auto& item : event["todos"]) state.session.todos.push_back(todo_from_json(item));
    state.session.updated_at = event.value("timestamp", state.session.updated_at);
  } else if (type == "task.updated" && event.contains("task")) {
    state.task = event["task"];
  } else if (type == "input.admitted") {
    auto input = event;
    input["inputID"] = json_string(event, "inputID");
    state.pending_inputs[json_string(event, "inputID")] = std::move(input);
  } else if (type == "input.promoted") {
    const auto input_id = json_string(event, "inputID");
    const auto iterator = state.pending_inputs.find(input_id);
    Json content = Json::array();
    std::string text;
    if (iterator != state.pending_inputs.end()) {
      text = json_string(iterator->second, "text");
      if (iterator->second.contains("content") && iterator->second["content"].is_array()) {
        content = iterator->second["content"];
      }
      state.pending_inputs.erase(iterator);
    }
    if (content.empty()) content.push_back({{"type", "text"}, {"text", text}});
    push_message(
        state,
        {
            {"id", json_string(event, "messageID")},
            {"role", "user"},
            {"createdAt", event.value("timestamp", now_ms())},
            {"content", content},
        },
        seq);
  } else if (type == "message.started") {
    push_message(
        state,
        {
            {"id", json_string(event, "messageID")},
            {"role", "assistant"},
            {"model", json_string(event, "model")},
            {"createdAt", event.value("timestamp", now_ms())},
            {"parts", Json::array()},
        },
        seq);
  } else if (type == "part.text" || type == "part.reasoning") {
    auto* message = assistant_message(state, json_string(event, "messageID"));
    if (message != nullptr) {
      const auto index = event.value("index", std::size_t{0});
      while ((*message)["parts"].size() <= index) (*message)["parts"].push_back(Json::object());
      (*message)["parts"][index] = {
          {"type", type == "part.text" ? "text" : "reasoning"},
          {"text", json_string(event, "text")},
      };
    }
  } else if (type == "tool.called") {
    auto* message = assistant_message(state, json_string(event, "messageID"));
    if (message != nullptr) {
      const auto index = event.value("index", std::size_t{0});
      while ((*message)["parts"].size() <= index) (*message)["parts"].push_back(Json::object());
      (*message)["parts"][index] = {
          {"type", "tool"},
          {"callID", json_string(event, "callID")},
          {"name", json_string(event, "name")},
          {"input", event.value("input", Json())},
          {"state", {{"status", "pending"}}},
      };
      state.tool_index[json_string(event, "callID")] = {
          json_string(event, "messageID"), index};
    }
  } else if (type == "tool.settled") {
    const auto call_id = json_string(event, "callID");
    const auto location = state.tool_index.find(call_id);
    if (location != state.tool_index.end()) {
      const auto message_iterator = state.message_index.find(location->second.first);
      if (message_iterator != state.message_index.end()) {
        auto& parts = state.messages[message_iterator->second]["parts"];
        if (parts.size() > location->second.second) {
          Json tool_state;
          if (json_string(event, "status") == "success") {
            tool_state = {
                {"status", "success"},
                {"output", event.value("output", Json())},
                {"content", event.value("content", Json::array())},
                {"outputPaths", event.value("outputPaths", Json::array())},
            };
            if (event.contains("metadata")) tool_state["metadata"] = event["metadata"];
          } else {
            tool_state = {
                {"status", "error"},
                {"error", json_string(event, "error", "工具执行失败")},
            };
            if (event.contains("output")) tool_state["output"] = event["output"];
            if (event.contains("content")) tool_state["content"] = event["content"];
            if (event.contains("outputPaths")) tool_state["outputPaths"] = event["outputPaths"];
            if (event.contains("metadata")) tool_state["metadata"] = event["metadata"];
          }
          parts[location->second.second]["state"] = std::move(tool_state);
        }
      }
    }
  } else if (type == "message.ended") {
    const auto message_id = json_string(event, "messageID");
    const auto iterator = state.message_index.find(message_id);
    if (iterator != state.message_index.end()) {
      auto& message = state.messages[iterator->second];
      message["finish"] = json_string(event, "finish");
      message["completedAt"] = event.value("timestamp", now_ms());
      if (event.contains("error")) message["error"] = event["error"];
      if (event.contains("usage")) {
        message["usage"] = event["usage"];
        state.session.usage = add_usage(state.session.usage, usage_from_json(event["usage"]));
      }
    }
  } else if (type == "compaction.started") {
    state.active_compaction_id = json_string(event, "compactionID");
  } else if (type == "compaction.failed") {
    state.active_compaction_id.reset();
  } else if (type == "compaction.ended") {
    state.active_compaction_id.reset();
    push_message(
        state,
        {
            {"id", json_string(event, "messageID")},
            {"role", "compaction"},
            {"createdAt", event.value("timestamp", now_ms())},
            {"text", json_string(event, "text")},
            {"recentMessageIDs", event.value("recentMessageIDs", Json::array())},
        },
        seq);
  } else if (type == "context.updated") {
    push_message(
        state,
        {
            {"id", json_string(event, "messageID")},
            {"role", "system"},
            {"createdAt", event.value("timestamp", now_ms())},
            {"text", json_string(event, "text")},
        },
        seq);
  } else if (type == "permission.asked") {
    state.pending_permissions[json_string(event, "requestID")] = event;
  } else if (type == "permission.replied") {
    state.pending_permissions.erase(json_string(event, "requestID"));
  } else if (type == "question.asked") {
    state.pending_questions[json_string(event, "requestID")] = event;
  } else if (type == "question.replied" || type == "question.cancelled") {
    state.pending_questions.erase(json_string(event, "requestID"));
  } else if (type == "run.started") {
    state.running = true;
  } else if (type == "run.idle") {
    state.running = false;
  }
}

std::vector<Json> pending_input_list(const ProjectedState& state) {
  std::vector<Json> result;
  for (const auto& [id, input] : state.pending_inputs) {
    (void)id;
    result.push_back(input);
  }
  std::sort(result.begin(), result.end(), [](const Json& left, const Json& right) {
    return left.value("seq", std::int64_t{0}) < right.value("seq", std::int64_t{0});
  });
  return result;
}

Json render_task_state(const std::optional<Json>& task, const std::vector<Todo>& todos) {
  if (!task) return {};
  const auto& value = *task;
  const auto& contract = value.value("contract", Json::object());
  const auto& budget = value.value("budget", Json::object());
  std::ostringstream output;
  output << "<task-state>\n";
  output << "阶段：" << json_string(value, "phase") << "\n";
  output << "目标：" << json_string(contract, "goal") << "\n";
  output << "任务类型：" << json_string(contract, "kind") << "\n";
  output << "验收条件：\n";
  if (contract.contains("acceptance") && contract["acceptance"].is_array()) {
    for (const auto& item : contract["acceptance"]) {
      output << "- " << item.get<std::string>() << "\n";
    }
  }
  output << "当前待办：\n";
  if (todos.empty()) {
    output << "- 无\n";
  } else {
    for (const auto& todo : todos) {
      const auto marker = todo.status == "completed" ? "[x]" : todo.status == "in_progress" ? "[~]" : "[ ]";
      output << "- " << marker << ' ' << todo.content << "\n";
    }
  }
  output << "步骤窗口：" << budget.value("usedSteps", 0) << '/' << budget.value("checkpointSteps", 30)
         << "（累计 " << budget.value("totalSteps", 0) << "，软上限 " << budget.value("softSteps", 21)
         << "）\n";
  if (value.contains("lastObservation")) {
    output << "最近观察：" << value["lastObservation"].get<std::string>() << "\n";
  }
  if (value.contains("outcome")) {
    const auto& outcome = value["outcome"];
    output << "任务结果：" << json_string(outcome, "status") << "，"
           << json_string(outcome, "summary") << "\n";
  }
  output << "</task-state>";
  return output.str();
}

}  // namespace koda
