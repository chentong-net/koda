#pragma once

#include "../common/util.h"
#include "../session/types.h"

#include <atomic>
#include <functional>

namespace koda {

struct ToolContext {
  std::string session_id;
  fs::path directory;
  fs::path protected_state_directory;
  std::string call_id;
  std::shared_ptr<std::atomic<bool>> cancellation;
  std::function<void(
      const std::string& action,
      const std::vector<std::string>& resources,
      const std::vector<std::string>& save)>
      authorize;
  std::function<Json(const Json& questions)> ask_question;
  std::function<std::vector<Todo>()> get_todos;
  std::function<void(std::vector<Todo>)> set_todos;
};

struct ToolResult {
  std::string status = "success";
  Json output;
  Json content = Json::array();
  std::string error;
  Json metadata = Json::object();
};

inline ToolResult text_result(Json output, std::string text) {
  ToolResult result;
  result.output = std::move(output);
  result.content = Json::array({{{"type", "text"}, {"text", std::move(text)}}});
  return result;
}

struct ToolSpec {
  std::string name;
  std::string description;
  Json parameters = Json::object();
  std::string permission;
  std::string effect = "state";
  std::function<std::vector<std::string>(const Json&)> resources;
  std::function<std::vector<std::string>(const Json&)> save_patterns;
  std::function<ToolResult(const Json&, const ToolContext&)> execute;
};

Json tool_definition(const ToolSpec& tool);

}  // namespace koda
