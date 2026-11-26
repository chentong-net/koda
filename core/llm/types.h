#pragma once

#include "../common/util.h"
#include "../session/types.h"

#include <functional>
#include <map>
#include <optional>
#include <string>

namespace koda {

struct LLMRequest {
  std::string model;
  std::vector<std::string> system;
  Json messages = Json::array();
  Json tools = Json::array();
  std::optional<std::string> tool_choice;
  std::optional<std::int64_t> max_output_tokens;
  std::optional<double> temperature;
  std::optional<std::string> reasoning_effort;
  std::string session_id;
  std::shared_ptr<std::atomic<bool>> cancellation;
};

struct LLMEvent {
  std::string type;
  std::string text;
  std::string call_id;
  std::string name;
  Json input;
  std::string parse_error;
  Usage usage;
  std::string finish_reason;
};

using LLMEventHandler = std::function<bool(const LLMEvent&)>;

struct LLMClientConfig {
  std::string base_url;
  std::string api_key;
  std::map<std::string, std::string> headers;
  int connection_timeout_seconds = 15;
  int read_timeout_seconds = 600;
};

}  // namespace koda
