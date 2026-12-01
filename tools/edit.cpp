#include "tools/edit.h"

#include "common/errors.h"
#include "tool_path.h"

namespace koda::tools {
namespace {

std::size_t count_occurrences(const std::string& text, const std::string& needle) {
  if (needle.empty()) return 0;
  std::size_t count = 0;
  std::size_t offset = 0;
  while ((offset = text.find(needle, offset)) != std::string::npos) {
    ++count;
    offset += needle.size();
  }
  return count;
}

Json summarize_change(const std::string& before, const std::string& after) {
  const auto before_lines = split(before, '\n');
  const auto after_lines = split(after, '\n');
  std::size_t prefix = 0;
  while (prefix < before_lines.size() && prefix < after_lines.size() &&
         before_lines[prefix] == after_lines[prefix]) {
    ++prefix;
  }
  std::size_t suffix = 0;
  while (suffix < before_lines.size() - prefix && suffix < after_lines.size() - prefix &&
         before_lines[before_lines.size() - 1 - suffix] ==
             after_lines[after_lines.size() - 1 - suffix]) {
    ++suffix;
  }
  return {
      {"startLine", prefix + 1},
      {"removed", before_lines.size() - prefix - suffix},
      {"added", after_lines.size() - prefix - suffix},
  };
}

}  // namespace

std::unique_ptr<Tool> edit_tool() {
  return std::make_unique<FunctionTool>(
      "edit",
      "在文件中精确替换字符串。默认要求原文只出现一次；使用 replaceAll 可替换全部出现位置。",
      Json{
          {"type", "object"},
          {"properties",
           {
               {"path", {{"type", "string"}, {"description", "要修改的文件"}}},
               {"oldString", {{"type", "string"}, {"description", "必须精确匹配的原文"}}},
               {"newString", {{"type", "string"}, {"description", "替换后的文本"}}},
               {"replaceAll", {{"type", "boolean"}, {"description", "是否替换全部出现位置"}}},
           }},
          {"required", {"path", "oldString", "newString"}},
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
        const auto old_string = json_string(input, "oldString");
        if (old_string.empty()) throw ToolFailure("oldString 不能为空", "invalid_input");
        const auto new_string = json_string(input, "newString");
        if (old_string == new_string) throw ToolFailure("oldString 与 newString 相同", "invalid_input");
        const auto target = resolve_tool_path(context, json_string(input, "path"));
        ensure_path_authorized(target, context);
        context.authorize("edit", {target.display}, {target.display});
        std::error_code error;
        if (!fs::is_regular_file(target.absolute, error) || error) {
          throw ToolFailure("文件不存在或不是普通文件：" + target.display, "not_found");
        }
        const auto before_marker = file_mtime_marker(target.absolute);
        const auto original = read_text_file(target.absolute);
        const auto occurrences = count_occurrences(original, old_string);
        if (occurrences == 0) {
          throw ToolFailure("找不到要替换的内容，请先用 read 确认原文", "invalid_input");
        }
        if (occurrences > 1 && !json_bool(input, "replaceAll", false)) {
          throw ToolFailure(
              "原文在文件中出现了 " + std::to_string(occurrences) +
                  " 次，请提供更多上下文或设置 replaceAll",
              "invalid_input");
        }
        auto updated = original;
        if (json_bool(input, "replaceAll", false)) {
          updated = replace_all(updated, old_string, new_string);
        } else {
          const auto position = updated.find(old_string);
          updated.replace(position, old_string.size(), new_string);
        }
        if (file_mtime_marker(target.absolute) != before_marker) {
          throw ToolFailure("文件在读取后被其他程序修改，请重新读取", "transient", true);
        }
        write_text_atomic(target.absolute, updated, 0600);
        auto change = summarize_change(original, updated);
        change["path"] = target.display;
        change["replaced"] = json_bool(input, "replaceAll", false) ? occurrences : 1;
        return ToolResult{
            "success",
            change,
            Json::array({{{"type", "text"},
                          {"text", "已修改 " + target.display + "：第 " +
                                       std::to_string(change.value("startLine", 1)) + " 行起，替换 " +
                                       std::to_string(change.value("replaced", 1)) + " 处"}}}),
            {},
            {{"effect", "mutation"}, {"changedPaths", {target.display}}},
        };
      }
  );
}

}  // namespace koda::tools
