#pragma once

#include "types.h"

#include <map>
#include <string>

namespace koda {

class SseParser {
 public:
  std::vector<std::string> feed(const char* data, std::size_t size);
  std::optional<std::string> finish();

 private:
  static std::optional<std::string> parse_frame(const std::string& frame);
  std::string buffer_;
};

Json build_request_body(const LLMRequest& request);
Json openai_message(const Json& message);
std::string response_error_message(const std::string& body);

class StreamDecoder {
 public:
  bool push(
      const std::string& payload,
      const std::function<bool(const LLMEvent&)>& emit);
  void finish(const std::function<bool(const LLMEvent&)>& emit);

 private:
  bool finish_events(const std::string& reason, const std::function<bool(const LLMEvent&)>& emit);
  std::vector<LLMEvent> flush_tool_calls();
  bool handle_content(
      const std::string& content,
      const std::function<bool(const LLMEvent&)>& emit);
  bool flush_content(const std::function<bool(const LLMEvent&)>& emit);
  bool complete_dsml(
      const std::string& block,
      const std::function<bool(const LLMEvent&)>& emit);
  static std::vector<LLMEvent> parse_dsml(const std::string& block);

  struct PendingToolCall {
    std::string call_id;
    std::string name;
    std::string arguments;
  };

  std::map<int, PendingToolCall> pending_tools_;
  bool finished_ = false;
  std::string last_finish_reason_;
  std::string text_carry_;
  std::string dsml_buffer_;
  bool in_dsml_ = false;
  bool dsml_calls_detected_ = false;
};

}  // namespace koda
