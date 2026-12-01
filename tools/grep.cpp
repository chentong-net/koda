#include "tools/grep.h"

#include "common/errors.h"
#include "tool_path.h"

#include <algorithm>
#include <map>
#include <regex>
#include <set>

namespace koda::tools {
namespace {

constexpr std::size_t kMaxMatches = 200;
constexpr std::uintmax_t kMaxFileBytes = 2 * 1024 * 1024;
constexpr std::size_t kMaxMatchLength = 400;

bool ignored_directory(const std::string& name) {
  static const std::set<std::string> ignored = {
      ".git", "node_modules", "dist", "out", "build", ".next", ".nuxt", "coverage",
      ".venv", "venv", "__pycache__", "target", ".cache", ".koda"};
  return ignored.count(name) != 0;
}

bool include_matches(const std::string& include, const std::string& relative) {
  if (include.empty()) return true;
  const auto basename = fs::path(relative).filename().generic_string();
  return glob_match(include, relative) || glob_match(include, basename) ||
         glob_match("**/" + include, relative);
}

Json scan_file(
    const fs::path& file,
    const std::string& display,
    const std::regex& expression,
    std::size_t budget) {
  Json matches = Json::array();
  std::error_code error;
  const auto size = fs::file_size(file, error);
  if (error || size == 0 || size > kMaxFileBytes) return matches;
  std::vector<std::uint8_t> bytes;
  try {
    bytes = read_binary_file(file);
  } catch (const std::exception&) {
    return matches;
  }
  if (looks_binary(bytes)) return matches;
  const std::string content(bytes.begin(), bytes.end());
  const auto lines = split(content, '\n');
  for (std::size_t index = 0; index < lines.size() && matches.size() < budget; ++index) {
    const auto& line = lines[index];
    if (!std::regex_search(line, expression)) continue;
    auto text = trim(line);
    if (text.size() > kMaxMatchLength) {
      text = text.substr(0, utf8_prefix_bytes(text, kMaxMatchLength)) + "...";
    }
    matches.push_back({{"path", display}, {"line", index + 1}, {"text", text}});
  }
  return matches;
}

}  // namespace

std::unique_ptr<Tool> grep_tool() {
  return std::make_unique<FunctionTool>(
      "grep",
      "按正则表达式检索文件内容，返回文件、行号和匹配行，最多 200 处。",
      Json{
          {"type", "object"},
          {"properties",
           {
               {"pattern", {{"type", "string"}, {"description", "正则表达式"}}},
               {"path", {{"type", "string"}, {"description", "目录或文件路径"}}},
               {"include", {{"type", "string"}, {"description", "文件 glob 过滤"}}},
               {"ignoreCase", {{"type", "boolean"}, {"description", "是否忽略大小写"}}},
           }},
          {"required", {"pattern"}},
          {"additionalProperties", false},
      },
      "grep",
      "read",
      [](const Json& input) {
        return std::vector<std::string>{json_string(input, "pattern")};
      },
      [](const Json& input) {
        return std::vector<std::string>{json_string(input, "pattern")};
      },
      [](const Json& input, const ToolContext& context) {
        const auto pattern = json_string(input, "pattern");
        if (pattern.empty()) throw ToolFailure("pattern 不能为空", "invalid_input");
        std::regex expression;
        try {
          expression = std::regex(
              pattern,
              json_bool(input, "ignoreCase", false) ? std::regex::ECMAScript | std::regex::icase
                                                    : std::regex::ECMAScript);
        } catch (const std::regex_error& error) {
          throw ToolFailure("正则表达式不合法：" + std::string(error.what()), "invalid_input");
        }
        if (std::regex_search("", expression)) {
          throw ToolFailure("正则表达式不能匹配空字符串", "invalid_input");
        }
        std::optional<ResolvedPath> target;
        if (input.contains("path") && !trim(json_string(input, "path")).empty()) {
          target = resolve_tool_path(context, json_string(input, "path"));
          ensure_path_authorized(*target, context);
        }
        context.authorize("grep", {pattern}, {pattern});
        std::error_code error;
        const auto base = target ? target->absolute : context.directory;
        if (!fs::exists(base, error)) throw ToolFailure("检索路径不存在", "not_found");
        const auto include = json_string(input, "include");
        Json matches = Json::array();
        std::size_t scanned = 0;
        bool truncated = false;

        auto consider = [&](const fs::path& file) {
          const auto relative = path_for_display(context.directory, file);
          if (!include_matches(include, relative)) return;
          ++scanned;
          const auto found = scan_file(file, relative, expression, kMaxMatches - matches.size());
          for (const auto& match : found) matches.push_back(match);
          if (matches.size() >= kMaxMatches) truncated = true;
        };

        if (fs::is_regular_file(base, error)) {
          consider(base);
        } else {
          fs::recursive_directory_iterator iterator(
              base, fs::directory_options::skip_permission_denied, error);
          const fs::recursive_directory_iterator end;
          for (; iterator != end && matches.size() < kMaxMatches; iterator.increment(error)) {
            const auto name = iterator->path().filename().generic_string();
            if (iterator->is_directory(error)) {
              if (ignored_directory(name) || (!name.empty() && name.front() == '.')) {
                iterator.disable_recursion_pending();
              }
              continue;
            }
            if (!iterator->is_regular_file(error) || (!name.empty() && name.front() == '.')) continue;
            consider(iterator->path());
          }
        }

        std::map<std::string, std::vector<Json>> grouped;
        for (const auto& match : matches) {
          grouped[json_string(match, "path")].push_back(match);
        }
        std::string text;
        if (matches.empty()) {
          text = "在 " + std::to_string(scanned) + " 个文件中没有找到匹配 " + pattern + " 的内容。";
        } else {
          text = "匹配 " + pattern + " 的结果：" + std::to_string(grouped.size()) +
                 " 个文件，共 " + std::to_string(matches.size()) + " 处";
          if (truncated) text += "（已达上限，结果被截断）";
          text += "\n\n";
          for (const auto& [path, found] : grouped) {
            text += path + ":\n";
            for (const auto& match : found) {
              text += "  " + std::to_string(match.value("line", 0)) + ": " +
                      json_string(match, "text") + "\n";
            }
            text += "\n";
          }
        }
        return text_result(
            {
                {"pattern", pattern},
                {"matches", matches},
                {"scanned", scanned},
                {"truncated", truncated},
            },
            trim(text));
      }
  );
}

}  // namespace koda::tools
