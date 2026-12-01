#include "tools/question.h"

#include "common/errors.h"

namespace koda::tools {

std::unique_ptr<Tool> question_tool() {
  const Json parameters = Json::parse(R"({
    "type":"object",
    "properties":{
      "questions":{
        "type":"array",
        "minItems":1,
        "items":{
          "type":"object",
          "properties":{
            "header":{"type":"string"},
            "question":{"type":"string"},
            "multiple":{"type":"boolean"},
            "options":{
              "type":"array",
              "minItems":1,
              "items":{
                "type":"object",
                "properties":{
                  "label":{"type":"string"},
                  "description":{"type":"string"}
                },
                "required":["label"],
                "additionalProperties":false
              }
            }
          },
          "required":["header","question","options"],
          "additionalProperties":false
        }
      }
    },
    "required":["questions"],
    "additionalProperties":false
  })");
  return std::make_unique<FunctionTool>(
      "question",
      "在执行过程中向用户提问，用于确认歧义、取舍或必要约束。可一次提出多个问题。",
      parameters,
      "question",
      "state",
      [](const Json&) { return std::vector<std::string>{"*"}; },
      [](const Json&) { return std::vector<std::string>{}; },
      [](const Json& input, const ToolContext& context) {
        if (!input.contains("questions") || !input["questions"].is_array() ||
            input["questions"].empty()) {
          throw ToolFailure("至少需要一个待回答的问题", "invalid_input");
        }
        Json questions = Json::array();
        for (std::size_t index = 0; index < input["questions"].size(); ++index) {
          auto question = input["questions"][index];
          question["id"] = "q" + std::to_string(index);
          if (trim(json_string(question, "header")).empty() ||
              trim(json_string(question, "question")).empty() ||
              !question.contains("options") || !question["options"].is_array() ||
              question["options"].empty()) {
            throw ToolFailure("问题结构不完整", "invalid_input");
          }
          questions.push_back(std::move(question));
        }
        context.authorize("question", {"*"}, {});
        const auto answers = context.ask_question(questions);
        std::string text = "用户已经回答：\n";
        for (std::size_t index = 0; index < questions.size(); ++index) {
          const auto& question = questions[index];
          Json answer = Json::object();
          for (const auto& item : answers) {
            if (json_string(item, "questionID") == json_string(question, "id")) answer = item;
          }
          std::vector<std::string> values;
          if (answer.contains("selected") && answer["selected"].is_array()) {
            for (const auto& selected : answer["selected"]) {
              if (selected.is_string()) values.push_back(selected.get<std::string>());
            }
          }
          const auto custom = json_string(answer, "custom");
          if (!custom.empty()) values.push_back(custom);
          std::string rendered;
          for (std::size_t value_index = 0; value_index < values.size(); ++value_index) {
            if (value_index > 0) rendered += "、";
            rendered += values[value_index];
          }
          if (json_bool(answer, "skipped", false)) rendered = "已跳过";
          if (rendered.empty()) rendered = "未回答";
          text += std::to_string(index + 1) + ". " + json_string(question, "header") + "：" +
                  rendered + "\n";
        }
        return ToolResult{
            "success",
            {{"answers", answers}},
            Json::array({{{"type", "text"}, {"text", trim(text)}}}),
            {},
            {{"effect", "state"}},
        };
      }
  );
}

}  // namespace koda::tools
