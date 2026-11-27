#include "util.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <random>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace koda {

std::int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::string utc_timestamp(std::int64_t milliseconds) {
  const std::time_t seconds = static_cast<std::time_t>(milliseconds / 1000);
  std::tm tm{};
  gmtime_r(&seconds, &tm);
  std::ostringstream stream;
  stream << std::put_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
  return stream.str();
}

std::string random_hex(std::size_t bytes) {
  std::random_device device;
  std::mt19937_64 engine(device());
  std::uniform_int_distribution<unsigned int> distribution(0, 255);
  static constexpr char digits[] = "0123456789abcdef";
  std::string result;
  result.reserve(bytes * 2);
  for (std::size_t index = 0; index < bytes; ++index) {
    const auto value = distribution(engine);
    result.push_back(digits[(value >> 4U) & 0x0fU]);
    result.push_back(digits[value & 0x0fU]);
  }
  return result;
}

std::string new_id(std::string_view prefix) {
  return std::string(prefix) + "_" + random_hex(12);
}

std::string trim(std::string_view value) {
  std::size_t start = 0;
  while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start])) != 0) {
    ++start;
  }
  std::size_t end = value.size();
  while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) {
    --end;
  }
  return std::string(value.substr(start, end - start));
}

std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return value;
}

bool starts_with(std::string_view value, std::string_view prefix) {
  return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

bool ends_with(std::string_view value, std::string_view suffix) {
  return value.size() >= suffix.size() &&
         value.substr(value.size() - suffix.size()) == suffix;
}

std::vector<std::string> split(std::string_view value, char separator) {
  std::vector<std::string> result;
  std::size_t start = 0;
  while (start <= value.size()) {
    const auto position = value.find(separator, start);
    if (position == std::string_view::npos) {
      result.emplace_back(value.substr(start));
      break;
    }
    result.emplace_back(value.substr(start, position - start));
    start = position + 1;
  }
  return result;
}

std::string replace_all(std::string value, std::string_view from, std::string_view to) {
  if (from.empty()) {
    return value;
  }
  std::size_t position = 0;
  while ((position = value.find(from, position)) != std::string::npos) {
    value.replace(position, from.size(), to);
    position += to.size();
  }
  return value;
}

std::size_t utf8_prefix_bytes(std::string_view value, std::size_t maximum_bytes) {
  if (maximum_bytes >= value.size()) {
    return value.size();
  }
  auto end = maximum_bytes;
  while (end > 0 &&
         (static_cast<unsigned char>(value[end]) & 0xc0U) == 0x80U) {
    --end;
  }
  return end;
}

std::string truncate_text(std::string_view value, std::size_t maximum) {
  if (value.size() <= maximum) {
    return std::string(value);
  }
  const auto end = utf8_prefix_bytes(value, maximum);
  return std::string(value.substr(0, end)) + "…";
}

std::string single_line(std::string_view value) {
  std::string result;
  bool previous_space = false;
  for (const char ch : value) {
    const bool space = std::isspace(static_cast<unsigned char>(ch)) != 0;
    if (space) {
      if (!previous_space) {
        result.push_back(' ');
      }
    } else {
      result.push_back(ch);
    }
    previous_space = space;
  }
  return trim(result);
}

std::string json_compact(const Json& value) {
  return value.dump();
}

fs::path default_home_dir() {
  const char* home = std::getenv("HOME");
  if (home == nullptr || *home == '\0') {
    throw std::runtime_error("HOME environment variable is not set");
  }
  return fs::path(home);
}

fs::path expand_home(std::string_view value) {
  if (value == "~") {
    return default_home_dir();
  }
  if (starts_with(value, "~/")) {
    return default_home_dir() / fs::path(value.substr(2));
  }
  return fs::path(value);
}

bool path_is_within(const fs::path& parent, const fs::path& candidate) {
  std::error_code error;
  const auto normalized_parent = fs::weakly_canonical(parent, error);
  if (error) {
    return false;
  }
  fs::path probe = candidate;
  while (!probe.parent_path().empty() && !fs::exists(probe, error)) {
    probe = probe.parent_path();
  }
  const auto normalized_candidate = fs::weakly_canonical(probe, error);
  if (error) {
    return false;
  }
  auto parent_it = normalized_parent.begin();
  auto candidate_it = normalized_candidate.begin();
  for (; parent_it != normalized_parent.end(); ++parent_it, ++candidate_it) {
    if (candidate_it == normalized_candidate.end() || *parent_it != *candidate_it) {
      return false;
    }
  }
  return true;
}

std::string path_for_display(const fs::path& workspace, const fs::path& absolute) {
  std::error_code error;
  const auto relative = fs::relative(absolute, workspace, error);
  if (!error && !relative.empty() && relative.native().find("..") != 0) {
    return relative.generic_string();
  }
  return absolute.generic_string();
}

std::string read_text_file(const fs::path& file) {
  std::ifstream stream(file, std::ios::binary);
  if (!stream) {
    throw std::runtime_error("无法读取文件：" + file.generic_string());
  }
  std::ostringstream output;
  output << stream.rdbuf();
  return output.str();
}

std::vector<std::uint8_t> read_binary_file(const fs::path& file) {
  std::ifstream stream(file, std::ios::binary);
  if (!stream) {
    throw std::runtime_error("无法读取文件：" + file.generic_string());
  }
  stream.seekg(0, std::ios::end);
  const auto size = stream.tellg();
  if (size < 0) {
    throw std::runtime_error("无法确定文件大小：" + file.generic_string());
  }
  stream.seekg(0, std::ios::beg);
  std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
  }
  if (!stream && !data.empty()) {
    throw std::runtime_error("读取文件失败：" + file.generic_string());
  }
  return data;
}

void ensure_directory(const fs::path& directory, unsigned mode) {
  std::error_code error;
  fs::create_directories(directory, error);
  if (error) {
    throw std::runtime_error("无法创建目录：" + directory.generic_string() + "：" + error.message());
  }
  if (::chmod(directory.c_str(), static_cast<mode_t>(mode)) != 0) {
    throw std::runtime_error("无法设置目录权限：" + directory.generic_string());
  }
}

void write_text_atomic(const fs::path& file, std::string_view content, unsigned mode) {
  ensure_directory(file.parent_path());
  const fs::path temporary = file.parent_path() /
                             ("." + file.filename().generic_string() + "." + random_hex(6) + ".tmp");
  const int descriptor = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL, static_cast<mode_t>(mode));
  if (descriptor < 0) {
    throw std::runtime_error("无法创建临时文件：" + temporary.generic_string() + "：" + std::strerror(errno));
  }
  bool closed = false;
  try {
    std::size_t written = 0;
    while (written < content.size()) {
      const auto result = ::write(descriptor, content.data() + written, content.size() - written);
      if (result < 0) {
        throw std::runtime_error("写入文件失败：" + temporary.generic_string() + "：" + std::strerror(errno));
      }
      written += static_cast<std::size_t>(result);
    }
    if (::fsync(descriptor) != 0) {
      throw std::runtime_error("同步文件失败：" + temporary.generic_string());
    }
    if (::close(descriptor) != 0) {
      throw std::runtime_error("关闭文件失败：" + temporary.generic_string());
    }
    closed = true;
    if (::rename(temporary.c_str(), file.c_str()) != 0) {
      throw std::runtime_error("替换文件失败：" + file.generic_string() + "：" + std::strerror(errno));
    }
    ::chmod(file.c_str(), static_cast<mode_t>(mode));
  } catch (...) {
    if (!closed) ::close(descriptor);
    ::unlink(temporary.c_str());
    throw;
  }
}

std::uintmax_t file_size(const fs::path& file) {
  std::error_code error;
  const auto size = fs::file_size(file, error);
  if (error) {
    throw std::runtime_error("无法读取文件大小：" + file.generic_string());
  }
  return size;
}

std::string file_mtime_marker(const fs::path& file) {
  std::error_code error;
  const auto time = fs::last_write_time(file, error);
  if (error) {
    throw std::runtime_error("无法读取文件修改时间：" + file.generic_string());
  }
  return std::to_string(static_cast<long long>(time.time_since_epoch().count())) + ":" +
         std::to_string(koda::file_size(file));
}

bool looks_binary(const std::vector<std::uint8_t>& data) {
  const auto count = std::min<std::size_t>(data.size(), 8192);
  return std::find(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(count), 0) !=
         data.begin() + static_cast<std::ptrdiff_t>(count);
}

std::string base64_encode(const std::vector<std::uint8_t>& data) {
  static constexpr char alphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string output;
  output.reserve(((data.size() + 2) / 3) * 4);
  for (std::size_t index = 0; index < data.size(); index += 3) {
    const std::uint32_t first = data[index];
    const std::uint32_t second = index + 1 < data.size() ? data[index + 1] : 0;
    const std::uint32_t third = index + 2 < data.size() ? data[index + 2] : 0;
    const std::uint32_t value = (first << 16U) | (second << 8U) | third;
    output.push_back(alphabet[(value >> 18U) & 0x3fU]);
    output.push_back(alphabet[(value >> 12U) & 0x3fU]);
    output.push_back(index + 1 < data.size() ? alphabet[(value >> 6U) & 0x3fU] : '=');
    output.push_back(index + 2 < data.size() ? alphabet[value & 0x3fU] : '=');
  }
  return output;
}

std::string base64_encode(std::string_view data) {
  return base64_encode(std::vector<std::uint8_t>(data.begin(), data.end()));
}

bool match_wildcard(std::string_view pattern, std::string_view value) {
  if (pattern == "*") {
    return true;
  }
  std::string expression;
  expression.reserve(pattern.size() * 2);
  for (const char ch : pattern) {
    if (ch == '*') {
      expression += ".*";
    } else if (ch == '?') {
      expression += ".";
    } else if (std::string_view(".^$|(){}+[]\\").find(ch) != std::string_view::npos) {
      expression.push_back('\\');
      expression.push_back(ch);
    } else {
      expression.push_back(ch);
    }
  }
  try {
    return std::regex_match(value.begin(), value.end(), std::regex("^" + expression + "$"));
  } catch (const std::regex_error&) {
    return false;
  }
}

bool glob_match(std::string_view pattern, std::string_view value) {
  std::string expression;
  for (std::size_t index = 0; index < pattern.size(); ++index) {
    const char ch = pattern[index];
    if (ch == '*' && index + 1 < pattern.size() && pattern[index + 1] == '*') {
      expression += ".*";
      ++index;
      if (index + 1 < pattern.size() && pattern[index + 1] == '/') {
        expression += "\\/?";
        ++index;
      }
    } else if (ch == '*') {
      expression += "[^/]*";
    } else if (ch == '?') {
      expression += "[^/]";
    } else if (std::string_view(".^$|(){}+[]\\").find(ch) != std::string_view::npos) {
      expression.push_back('\\');
      expression.push_back(ch);
    } else {
      expression.push_back(ch);
    }
  }
  try {
    return std::regex_match(value.begin(), value.end(), std::regex("^" + expression + "$"));
  } catch (const std::regex_error&) {
    return false;
  }
}

std::optional<ParsedUrl> parse_http_url(std::string_view url) {
  static const std::regex pattern(R"(^(https?)://([^/:]+)(?::([0-9]+))?(/.*)?$)",
                                  std::regex::icase);
  std::cmatch match;
  const std::string text(url);
  if (!std::regex_match(text.c_str(), match, pattern)) {
    return std::nullopt;
  }
  ParsedUrl parsed;
  parsed.scheme = lower_ascii(match[1].str());
  parsed.host = match[2].str();
  parsed.port = match[3].matched ? std::stoi(match[3].str()) : (parsed.scheme == "https" ? 443 : 80);
  parsed.base_path = match[4].matched ? match[4].str() : "";
  while (parsed.base_path.size() > 1 && parsed.base_path.back() == '/') {
    parsed.base_path.pop_back();
  }
  return parsed;
}

std::string join_url_path(std::string_view base, std::string_view path) {
  std::string result(base);
  while (!result.empty() && result.back() == '/') {
    result.pop_back();
  }
  if (!path.empty() && path.front() != '/') {
    result.push_back('/');
  }
  std::string suffix(path);
  while (!suffix.empty() && suffix.front() == '/') {
    suffix.erase(suffix.begin());
  }
  if (!suffix.empty()) {
    if (result.empty() || result.back() != '/') {
      result.push_back('/');
    }
    result += suffix;
  }
  return result;
}

std::string percent_encode(std::string_view value) {
  static constexpr char digits[] = "0123456789ABCDEF";
  std::string output;
  for (const unsigned char ch : value) {
    if (std::isalnum(ch) != 0 || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
      output.push_back(static_cast<char>(ch));
    } else {
      output.push_back('%');
      output.push_back(digits[(ch >> 4U) & 0x0fU]);
      output.push_back(digits[ch & 0x0fU]);
    }
  }
  return output;
}

std::string percent_decode(std::string_view value) {
  std::string output;
  for (std::size_t index = 0; index < value.size(); ++index) {
    if (value[index] == '%' && index + 2 < value.size()) {
      const auto hex = std::string(value.substr(index + 1, 2));
      const auto decoded = std::strtol(hex.c_str(), nullptr, 16);
      output.push_back(static_cast<char>(decoded));
      index += 2;
    } else {
      output.push_back(value[index]);
    }
  }
  return output;
}

double json_number(const Json& value, std::string_view key, double fallback) {
  const auto iterator = value.find(std::string(key));
  return iterator != value.end() && iterator->is_number() ? iterator->get<double>() : fallback;
}

std::string json_string(const Json& value, std::string_view key, std::string fallback) {
  const auto iterator = value.find(std::string(key));
  return iterator != value.end() && iterator->is_string() ? iterator->get<std::string>() : std::move(fallback);
}

bool json_bool(const Json& value, std::string_view key, bool fallback) {
  const auto iterator = value.find(std::string(key));
  return iterator != value.end() && iterator->is_boolean() ? iterator->get<bool>() : fallback;
}

}  // namespace koda
