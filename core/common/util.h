#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace koda {

using Json = nlohmann::json;
namespace fs = std::filesystem;

std::int64_t now_ms();
std::string utc_timestamp(std::int64_t milliseconds = now_ms());
std::string new_id(std::string_view prefix);
std::string random_hex(std::size_t bytes);

std::string trim(std::string_view value);
std::string lower_ascii(std::string value);
bool starts_with(std::string_view value, std::string_view prefix);
bool ends_with(std::string_view value, std::string_view suffix);
std::vector<std::string> split(std::string_view value, char separator);
std::string replace_all(std::string value, std::string_view from, std::string_view to);
std::size_t utf8_prefix_bytes(std::string_view value, std::size_t maximum_bytes);
std::string truncate_text(std::string_view value, std::size_t maximum);
std::string single_line(std::string_view value);
std::string json_compact(const Json& value);

fs::path expand_home(std::string_view value);
fs::path default_home_dir();
bool path_is_within(const fs::path& parent, const fs::path& candidate);
std::string path_for_display(const fs::path& workspace, const fs::path& absolute);

std::string read_text_file(const fs::path& file);
std::vector<std::uint8_t> read_binary_file(const fs::path& file);
void write_text_atomic(const fs::path& file, std::string_view content, unsigned mode = 0600);
void ensure_directory(const fs::path& directory, unsigned mode = 0700);
std::uintmax_t file_size(const fs::path& file);
std::string file_mtime_marker(const fs::path& file);
bool looks_binary(const std::vector<std::uint8_t>& data);

std::string base64_encode(const std::vector<std::uint8_t>& data);
std::string base64_encode(std::string_view data);

bool match_wildcard(std::string_view pattern, std::string_view value);
bool glob_match(std::string_view pattern, std::string_view value);

struct ParsedUrl {
  std::string scheme;
  std::string host;
  int port = 0;
  std::string base_path;
};

std::optional<ParsedUrl> parse_http_url(std::string_view url);
std::string join_url_path(std::string_view base, std::string_view path);
std::string percent_encode(std::string_view value);
std::string percent_decode(std::string_view value);

double json_number(const Json& value, std::string_view key, double fallback = 0.0);
std::string json_string(const Json& value, std::string_view key, std::string fallback = {});
bool json_bool(const Json& value, std::string_view key, bool fallback = false);

}  // namespace koda
