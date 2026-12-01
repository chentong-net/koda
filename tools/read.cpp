#include "tools/read.h"

#include "common/errors.h"
#include "tool_path.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace koda::tools {
namespace {

constexpr std::size_t kDefaultLines = 2000;
constexpr std::size_t kMaxLineLength = 2000;
constexpr std::uintmax_t kMaxFileBytes = 20 * 1024 * 1024;
constexpr std::uintmax_t kMaxImageBytes = 5 * 1024 * 1024;
constexpr std::size_t kMaxDirectoryEntries = 500;

std::string input_path(const Json& input) {
  const auto path = json_string(input, "path");
  if (trim(path).empty()) throw ToolFailure("path 不能为空", "invalid_input");
  return path;
}

std::string format_bytes(std::uintmax_t bytes) {
  std::ostringstream output;
  if (bytes < 1024) {
    output << bytes << " B";
  } else if (bytes < 1024 * 1024) {
    output << std::fixed << static_cast<double>(bytes) / 1024.0 << " KB";
  } else {
    output << std::fixed << static_cast<double>(bytes) / (1024.0 * 1024.0) << " MB";
  }
  return output.str();
}

std::optional<std::string> image_mime(const fs::path& path) {
  const auto extension = lower_ascii(path.extension().string());
  if (extension == ".png") return "image/png";
  if (extension == ".jpg" || extension == ".jpeg") return "image/jpeg";
  if (extension == ".gif") return "image/gif";
  if (extension == ".webp") return "image/webp";
  if (extension == ".bmp") return "image/bmp";
  return std::nullopt;
}

ToolResult list_directory(const ResolvedPath& target, const Json& input) {
  (void)input;
  std::vector<std::string> entries;
  std::error_code error;
  for (const auto& entry : fs::directory_iterator(target.absolute, error)) {
    if (error) throw ToolFailure("无法读取目录：" + error.message(), "internal");
    std::string name = entry.path().filename().generic_string();
    if (entry.is_directory()) name += "/";
    entries.push_back(std::move(name));
  }
  std::sort(entries.begin(), entries.end());
  const auto total = entries.size();
  if (entries.size() > kMaxDirectoryEntries) entries.resize(kMaxDirectoryEntries);
  std::string text = target.display + "/（共 " + std::to_string(total) + " 项）\n";
  for (const auto& entry : entries) text += entry + "\n";
  if (total > entries.size()) {
    text += "...（还有 " + std::to_string(total - entries.size()) + " 项未显示）\n";
  }
  return text_result(
      {{"kind", "directory"}, {"path", target.display}, {"total", total}, {"entries", entries}},
      trim(text));
}

ToolResult read_image(const ResolvedPath& target, const std::string& mime, std::uintmax_t size) {
  if (size > kMaxImageBytes) {
    throw ToolFailure("图片超过 5 MB 读取上限", "invalid_input");
  }
  const auto data = read_binary_file(target.absolute);
  ToolResult result = text_result(
      {{"kind", "image"}, {"path", target.display}, {"mime", mime}, {"bytes", size}},
      "已读取图片：" + target.display + "（" + mime + "，" + format_bytes(size) + "）");
  result.content.push_back({
      {"type", "file"},
      {"mime", mime},
      {"data", base64_encode(data)},
      {"name", target.display},
  });
  result.metadata = {{"effect", "read"}};
  return result;
}

ToolResult read_text(const ResolvedPath& target, const Json& input) {
  const auto offset_value = input.value("offset", std::int64_t{1});
  const auto limit_value = input.value("limit", static_cast<std::int64_t>(kDefaultLines));
  if (offset_value <= 0 || limit_value <= 0) {
    throw ToolFailure("offset 和 limit 必须是正整数", "invalid_input");
  }
  const auto size = koda::file_size(target.absolute);
  if (size > kMaxFileBytes) {
    throw ToolFailure(
        "文件超过 20 MB，请改用 grep 检索：" + target.display,
        "invalid_input");
  }
  const auto data = read_binary_file(target.absolute);
  if (looks_binary(data)) {
    throw ToolFailure("文件看起来是二进制内容：" + target.display, "invalid_input");
  }
  const std::string content(data.begin(), data.end());
  auto lines = split(content, '\n');
  if (!lines.empty() && lines.back().empty()) lines.pop_back();
  const auto offset = static_cast<std::size_t>(offset_value - 1);
  const auto limit = static_cast<std::size_t>(limit_value);
  if (offset >= lines.size()) {
    throw ToolFailure(
        "起始行号超出文件范围（共 " + std::to_string(lines.size()) + " 行）",
        "invalid_input");
  }
  const auto end = std::min(lines.size(), offset + limit);
  const auto width = std::to_string(end).size();
  std::ostringstream output;
  output << target.display << "（共 " << lines.size() << " 行，显示第 " << offset + 1 << "-"
         << end << " 行）\n";
  for (std::size_t index = offset; index < end; ++index) {
    auto line = lines[index];
    if (line.size() > kMaxLineLength) {
      line = line.substr(0, utf8_prefix_bytes(line, kMaxLineLength)) +
             "...（本行过长已截断）";
    }
    output << std::setw(static_cast<int>(width)) << index + 1 << '\t' << line << '\n';
  }
  if (end < lines.size()) {
    output << "...（还有 " << lines.size() - end << " 行，可用 offset=" << end + 1
           << " 继续读取）";
  }
  return text_result(
      {
          {"kind", "file"},
          {"path", target.display},
          {"totalLines", lines.size()},
          {"startLine", offset + 1},
          {"endLine", end},
      },
      trim(output.str()));
}

}  // namespace

std::unique_ptr<Tool> read_tool() {
  return std::make_unique<FunctionTool>(
      "read",
      "读取文件内容或列出目录。返回文本行号；图片以内容块返回。单次最多读取 2000 行。",
      Json{
          {"type", "object"},
          {"properties",
           {
               {"path", {{"type", "string"}, {"description", "文件或目录路径"}}},
               {"offset", {{"type", "integer"}, {"minimum", 1}, {"description", "起始行号"}}},
               {"limit", {{"type", "integer"}, {"minimum", 1}, {"description", "最多读取行数"}}},
           }},
          {"required", {"path"}},
          {"additionalProperties", false},
      },
      "read",
      "read",
      [](const Json& input) {
        return std::vector<std::string>{input_path(input)};
      },
      [](const Json&) {
        return std::vector<std::string>{};
      },
      [](const Json& input, const ToolContext& context) {
        const auto target = resolve_tool_path(context, input_path(input));
        ensure_path_authorized(target, context);
        context.authorize("read", {target.display}, {});
        std::error_code error;
        if (!fs::exists(target.absolute, error) || error) {
          throw ToolFailure("路径不存在：" + target.display, "not_found");
        }
        if (fs::is_directory(target.absolute, error)) return list_directory(target, input);
        if (!fs::is_regular_file(target.absolute, error)) {
          throw ToolFailure("路径不是普通文件：" + target.display, "invalid_input");
        }
        const auto size = koda::file_size(target.absolute);
        if (const auto mime = image_mime(target.absolute)) {
          return read_image(target, *mime, size);
        }
        return read_text(target, input);
      }
  );
}

}  // namespace koda::tools
