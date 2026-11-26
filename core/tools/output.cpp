#include "output.h"

#include <algorithm>

namespace koda {
namespace {

std::size_t utf8_prefix_length(std::string_view text, std::size_t bytes) {
  if (bytes >= text.size()) return text.size();
  std::size_t position = bytes;
  while (position > 0 &&
         (static_cast<unsigned char>(text[position]) & 0xc0U) == 0x80U) {
    --position;
  }
  return position;
}

std::size_t utf8_suffix_start(std::string_view text, std::size_t bytes) {
  if (bytes >= text.size()) return 0;
  std::size_t position = text.size() - bytes;
  while (position < text.size() &&
         (static_cast<unsigned char>(text[position]) & 0xc0U) == 0x80U) {
    ++position;
  }
  return position;
}

}  // namespace

BoundedContent bound_text(
    std::string text,
    const std::function<std::string(std::string_view)>& save,
    std::size_t max_lines,
    std::size_t max_bytes) {
  const auto line_count = static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n')) + 1;
  if (line_count <= max_lines && text.size() <= max_bytes) {
    return {std::move(text), {}};
  }

  const auto path = save(text);
  const auto marker = "...（输出过长已截断，完整内容保存在：" + path + "）";
  if (line_count > max_lines) {
    std::vector<std::string> lines;
    std::string line;
    for (const char ch : text) {
      line.push_back(ch);
      if (ch == '\n') {
        lines.push_back(std::move(line));
        line.clear();
      }
    }
    if (!line.empty()) lines.push_back(std::move(line));
    const auto head = std::max<std::size_t>(max_lines / 2, 1);
    const auto tail = line_count > 4 ? std::max<std::size_t>(max_lines / 2 - 4, 0) : 0;
    std::string bounded;
    for (std::size_t index = 0; index < head && index < lines.size(); ++index) {
      bounded += lines[index];
    }
    bounded += marker + "\n";
    for (std::size_t index = lines.size() > tail ? lines.size() - tail : 0;
         index < lines.size();
         ++index) {
      bounded += lines[index];
    }
    text = std::move(bounded);
  }

  if (text.size() > max_bytes) {
    const auto head_bytes = max_bytes / 2;
    const auto tail_bytes = max_bytes - head_bytes;
    const auto head_end = utf8_prefix_length(text, head_bytes);
    const auto tail_start = utf8_suffix_start(text, tail_bytes);
    text = text.substr(0, head_end) + "\n" + marker + "\n" + text.substr(tail_start);
  }
  return {std::move(text), {path}};
}

}  // namespace koda
