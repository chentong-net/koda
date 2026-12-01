#include "tools/write.h"

#include "common/errors.h"
#include "tool_path.h"

#include <algorithm>

namespace koda::tools {

std::unique_ptr<Tool> write_tool() {
  return std::make_unique<FunctionTool>(
      "write",
      "创建文件或整体覆盖已有文件。只做局部修改时应使用 edit。",
      Json{
          {"type", "object"},
          {"properties",
           {
               {"path", {{"type", "string"}, {"description", "要写入的文件路径"}}},
               {"content", {{"type", "string"}, {"description", "文件的完整内容"}}},
           }},
          {"required", {"path", "content"}},
          {"additionalProperties", false},
      },
      "edit",
      "mutation",
      [](const Json& input) {
        return std::vector<std::string>{json_string(input, "path")};
      },
      [](const Json& input) {
        return std::vector<std::string>{json_string(input, "path")};
      },
      [](const Json& input, const ToolContext& context) {
        const auto content = json_string(input, "content");
        if (content.size() > 20 * 1024 * 1024) {
          throw ToolFailure("写入内容超过 20 MB 上限", "invalid_input");
        }
        const auto target = resolve_tool_path(context, json_string(input, "path"));
        ensure_path_authorized(target, context);
        context.authorize("edit", {target.display}, {target.display});
        std::error_code error;
        const bool existed = fs::is_regular_file(target.absolute, error) && !error;
        write_text_atomic(target.absolute, content, 0600);
        const auto lines = std::count(content.begin(), content.end(), '\n') + 1;
        return ToolResult{
            "success",
            {
                {"path", target.display},
                {"bytes", content.size()},
                {"lines", lines},
                {"created", !existed},
            },
            Json::array({{{"type", "text"},
                          {"text", std::string(existed ? "已覆盖" : "已创建") + "文件：" +
                                       target.display + "（" + std::to_string(lines) + " 行）"}}}),
            {},
            {{"effect", "mutation"}, {"changedPaths", {target.display}}},
        };
      }
  );
}

}  // namespace koda::tools
