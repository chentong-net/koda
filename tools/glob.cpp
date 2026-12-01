#include "tools/glob.h"

#include "common/errors.h"
#include "tool_path.h"

#include <algorithm>
#include <set>

namespace koda::tools {
namespace {

constexpr std::size_t kMaxResults = 200;

bool ignored_directory(const std::string& name) {
  static const std::set<std::string> ignored = {
      ".git", "node_modules", "dist", "out", "build", ".next", ".nuxt", "coverage",
      ".venv", "venv", "__pycache__", "target", ".cache", ".koda"};
  return ignored.count(name) != 0;
}

}  // namespace

std::unique_ptr<Tool> glob_tool() {
  return std::make_unique<FunctionTool>(
      "glob",
      "按文件名模式查找文件，返回相对工作目录的路径，最多 200 条。默认跳过依赖和构建目录。",
      Json{
          {"type", "object"},
          {"properties",
           {
               {"pattern", {{"type", "string"}, {"description", "glob 模式，例如 **/*.cpp"}}},
               {"path", {{"type", "string"}, {"description", "搜索起始目录"}}},
           }},
          {"required", {"pattern"}},
          {"additionalProperties", false},
      },
      "glob",
      "read",
      [](const Json& input) {
        return std::vector<std::string>{json_string(input, "pattern")};
      },
      [](const Json& input) {
        return std::vector<std::string>{json_string(input, "pattern")};
      },
      [](const Json& input, const ToolContext& context) {
        const auto pattern = trim(json_string(input, "pattern"));
        if (pattern.empty()) throw ToolFailure("pattern 不能为空", "invalid_input");
        std::optional<ResolvedPath> root;
        if (input.contains("path") && !trim(json_string(input, "path")).empty()) {
          root = resolve_tool_path(context, json_string(input, "path"));
          ensure_path_authorized(*root, context);
        }
        context.authorize("glob", {pattern}, {pattern});
        const auto base = root ? root->absolute : context.directory;
        std::error_code error;
        if (!fs::is_directory(base, error) || error) {
          throw ToolFailure("搜索起始目录不存在", "not_found");
        }
        std::vector<std::string> matches;
        fs::recursive_directory_iterator iterator(base, fs::directory_options::skip_permission_denied, error);
        const fs::recursive_directory_iterator end;
        for (; iterator != end && !error; iterator.increment(error)) {
          const auto name = iterator->path().filename().generic_string();
          if (iterator->is_directory(error)) {
            if (ignored_directory(name) || name.empty() || name.front() == '.') {
              iterator.disable_recursion_pending();
            }
            continue;
          }
          if (!iterator->is_regular_file(error) || (!name.empty() && name.front() == '.')) continue;
          const auto relative = fs::relative(iterator->path(), base, error).generic_string();
          if (error) continue;
          if (!glob_match(pattern, relative)) continue;
          const auto display_root = root ? *root : ResolvedPath{context.directory, false, "."};
          const auto display = path_for_display(context.directory, iterator->path());
          (void)display_root;
          matches.push_back(display);
        }
        std::sort(matches.begin(), matches.end());
        const auto total = matches.size();
        if (matches.size() > kMaxResults) matches.resize(kMaxResults);
        std::string text;
        if (matches.empty()) {
          text = "没有找到匹配 " + pattern + " 的文件。";
        } else {
          text = "匹配 " + pattern + " 的文件共 " + std::to_string(total) + " 个：\n";
          for (const auto& match : matches) text += match + "\n";
          if (total > matches.size()) {
            text += "...（另有 " + std::to_string(total - matches.size()) + " 条未显示）";
          }
        }
        return text_result(
            {{"pattern", pattern}, {"matches", matches}, {"total", total}},
            trim(text));
      }
  );
}

}  // namespace koda::tools
