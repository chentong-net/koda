#include "history.h"

#include "../common/log.h"

#include <algorithm>
#include <set>

namespace koda {
namespace {

auto logger = create_logger("session.history");

std::string assistant_text(const Json& message) {
  std::string text;
  if (!message.contains("parts") || !message["parts"].is_array()) return text;
  for (const auto& part : message["parts"]) {
    if (json_string(part, "type") == "text") text += json_string(part, "text");
  }
  return text;
}

std::vector<Json> assistant_tool_calls(const Json& message) {
  std::vector<Json> calls;
  if (!message.contains("parts") || !message["parts"].is_array()) return calls;
  for (const auto& part : message["parts"]) {
    if (json_string(part, "type") != "tool") continue;
    calls.push_back({
        {"callID", json_string(part, "callID")},
        {"name", json_string(part, "name")},
        {"input", part.value("input", Json::object())},
    });
  }
  return calls;
}

Json tool_content(const Json& part) {
  const auto state = part.value("state", Json::object());
  if (json_string(state, "status") == "success") {
    if (state.contains("content") && state["content"].is_array() && !state["content"].empty()) {
      return state["content"];
    }
    return Json::array({{{"type", "text"}, {"text", "（工具执行完成，没有输出）"}}});
  }
  if (json_string(state, "status") == "error") {
    if (state.contains("content") && state["content"].is_array() && !state["content"].empty()) {
      return state["content"];
    }
    return Json::array({{{"type", "text"},
                         {"text", "工具执行失败：" + json_string(state, "error", "未知错误")}}});
  }
  logger.warn("历史中存在未完成的工具调用", {{"callID", json_string(part, "callID")}});
  return Json::array({{{"type", "text"}, {"text", "（该工具调用没有返回结果）"}}});
}

std::string checkpoint_text(const std::string& summary) {
  return "<conversation-checkpoint>\n"
         "以下是更早对话的摘要。原始消息已由 compaction 替代，请把摘要当作已经发生的事实。\n\n" +
         summary + "\n</conversation-checkpoint>";
}

}  // namespace

std::size_t estimate_text_tokens(std::string_view text) {
  std::size_t ascii = 0;
  std::size_t wide = 0;
  for (std::size_t index = 0; index < text.size();) {
    const auto byte = static_cast<unsigned char>(text[index]);
    if (byte < 0x80) {
      ++ascii;
      ++index;
    } else {
      ++wide;
      if ((byte & 0xe0U) == 0xc0U) index += 2;
      else if ((byte & 0xf0U) == 0xe0U) index += 3;
      else if ((byte & 0xf8U) == 0xf0U) index += 4;
      else ++index;
    }
  }
  return std::max<std::size_t>(1, (ascii + 3) / 4 + wide);
}

std::size_t estimate_user_content_tokens(const Json& content) {
  std::size_t total = 0;
  if (!content.is_array()) return estimate_text_tokens(content.dump());
  for (const auto& part : content) {
    if (json_string(part, "type") == "text") total += estimate_text_tokens(json_string(part, "text"));
    else total += 1024;
  }
  return total;
}

std::size_t estimate_request_tokens(
    const std::vector<std::string>& system,
    const Json& messages,
    const Json& tools) {
  std::size_t total = 0;
  for (const auto& part : system) total += estimate_text_tokens(part);
  for (const auto& message : messages) {
    total += 4;
    const auto role = json_string(message, "role");
    if (role == "user") total += estimate_user_content_tokens(message["content"]);
    else if (role == "system") total += estimate_text_tokens(json_string(message, "text"));
    else if (role == "assistant") {
      total += estimate_text_tokens(json_string(message, "text"));
      if (message.contains("toolCalls")) {
        for (const auto& call : message["toolCalls"]) {
          total += 12 + estimate_text_tokens(call.value("input", Json::object()).dump());
        }
      }
    } else if (role == "tool") {
      total += estimate_user_content_tokens(message["content"]);
    }
  }
  for (const auto& tool : tools) total += 12 + estimate_text_tokens(tool.dump());
  return total;
}

std::vector<Json> select_history_messages(
    const ProjectedState& state,
    std::int64_t baseline_seq) {
  std::size_t compaction_index = state.messages.size();
  for (std::size_t index = state.messages.size(); index > 0; --index) {
    if (json_string(state.messages[index - 1], "role") == "compaction") {
      compaction_index = index - 1;
      break;
    }
  }
  std::vector<Json> selected;
  if (compaction_index == state.messages.size()) {
    selected = state.messages;
  } else {
    const auto checkpoint = state.messages[compaction_index];
    std::set<std::string> kept;
    if (checkpoint.contains("recentMessageIDs")) {
      for (const auto& id : checkpoint["recentMessageIDs"]) {
        if (id.is_string()) kept.insert(id.get<std::string>());
      }
    }
    selected.push_back(checkpoint);
    for (std::size_t index = 0; index < compaction_index; ++index) {
      if (kept.count(json_string(state.messages[index], "id")) != 0) {
        selected.push_back(state.messages[index]);
      }
    }
    for (std::size_t index = compaction_index + 1; index < state.messages.size(); ++index) {
      selected.push_back(state.messages[index]);
    }
  }
  std::vector<Json> filtered;
  for (const auto& message : selected) {
    if (json_string(message, "role") == "system") {
      const auto sequence = state.message_seq.count(json_string(message, "id")) != 0
                                ? state.message_seq.at(json_string(message, "id"))
                                : 0;
      if (sequence <= baseline_seq) continue;
    }
    filtered.push_back(message);
  }
  return filtered;
}

Json build_llm_messages(const ProjectedState& state, std::int64_t baseline_seq) {
  Json result = Json::array();
  for (const auto& message : select_history_messages(state, baseline_seq)) {
    const auto role = json_string(message, "role");
    if (role == "user") {
      result.push_back({{"role", "user"}, {"content", message["content"]}});
    } else if (role == "system") {
      result.push_back({{"role", "system"}, {"text", json_string(message, "text")}});
    } else if (role == "compaction") {
      result.push_back({
          {"role", "user"},
          {"content", Json::array({{{"type", "text"}, {"text", checkpoint_text(json_string(message, "text"))}}})},
      });
    } else if (role == "assistant") {
      const auto text = assistant_text(message);
      const auto calls = assistant_tool_calls(message);
      if (text.empty() && calls.empty()) continue;
      result.push_back({
          {"role", "assistant"},
          {"text", text},
          {"toolCalls", calls},
      });
      for (const auto& part : message["parts"]) {
        if (json_string(part, "type") != "tool") continue;
        result.push_back({
            {"role", "tool"},
            {"callID", json_string(part, "callID")},
            {"content", tool_content(part)},
        });
      }
    }
  }
  if (state.task) {
    const auto task_text = render_task_state(state.task, state.session.todos);
    if (!task_text.empty()) result.push_back({{"role", "system"}, {"text", task_text}});
  }
  return result;
}

}  // namespace koda
