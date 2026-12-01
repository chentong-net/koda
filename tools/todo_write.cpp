#include "tools/todo_write.h"

#include "common/errors.h"

namespace koda::tools {

std::unique_ptr<Tool> todo_write_tool() {
  const Json parameters = Json::parse(R"({
    "type":"object",
    "properties":{
      "todos":{
        "type":"array",
        "items":{
          "type":"object",
          "properties":{
            "content":{"type":"string"},
            "status":{"type":"string","enum":["pending","in_progress","completed"]}
          },
          "required":["content","status"],
          "additionalProperties":false
        }
      }
    },
    "required":["todos"],
    "additionalProperties":false
  })");
  return std::make_unique<FunctionTool>(
      "todowrite",
      "维护当前会话任务清单。每次调用都提交完整清单；同一时刻只应有一项处于 in_progress。",
      parameters,
      "todowrite",
      "state",
      [](const Json&) { return std::vector<std::string>{}; },
      [](const Json&) { return std::vector<std::string>{}; },
      [](const Json& input, const ToolContext& context) {
        if (!input.contains("todos") || !input["todos"].is_array()) {
          throw ToolFailure("todos 必须是数组", "invalid_input");
        }
        std::vector<Todo> todos;
        for (const auto& item : input["todos"]) {
          Todo todo{trim(json_string(item, "content")), json_string(item, "status")};
          if (todo.content.empty()) throw ToolFailure("待办内容不能为空", "invalid_input");
          if (todo.status != "pending" && todo.status != "in_progress" &&
              todo.status != "completed") {
            throw ToolFailure("待办状态不合法", "invalid_input");
          }
          todos.push_back(std::move(todo));
        }
        const auto previous = context.get_todos();
        const bool changed = previous.size() != todos.size() ||
                             !std::equal(previous.begin(), previous.end(), todos.begin(), [](const Todo& left, const Todo& right) {
                               return left.content == right.content && left.status == right.status;
                             });
        context.set_todos(todos);
        const auto completed = std::count_if(todos.begin(), todos.end(), [](const Todo& todo) {
          return todo.status == "completed";
        });
        std::string text = "任务清单已更新（共 " + std::to_string(todos.size()) + " 项，已完成 " +
                           std::to_string(completed) + " 项）：\n";
        Json output_todos = Json::array();
        for (const auto& todo : todos) {
          const auto marker = todo.status == "completed" ? "[x]" : todo.status == "in_progress" ? "[~]" : "[ ]";
          text += std::string(marker) + " " + todo.content + "\n";
          output_todos.push_back(todo_json(todo));
        }
        return ToolResult{
            "success",
            {{"todos", output_todos}, {"total", todos.size()}, {"completed", completed}, {"changed", changed}},
            Json::array({{{"type", "text"}, {"text", trim(text)}}}),
            {},
            {{"effect", "state"}},
        };
      }
  );
}

}  // namespace koda::tools
