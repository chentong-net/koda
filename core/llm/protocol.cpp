#include "protocol.h"

#include "error.h"

#include <algorithm>
#include <regex>
#include <set>

namespace koda {
namespace {

std::string content_text(const Json& parts) {
  std::string result;
  if (!parts.is_array()) return result;
  for (const auto& part : parts) {
    if (json_string(part, "type") == "text") {
      if (!result.empty()) result.push_back('\n');
      result += json_string(part, "text");
    } else {
      if (!result.empty()) result.push_back('\n');
      result += "[附件 " + json_string(part, "name", json_string(part, "mime")) + " 已省略]";
    }
  }
  return result;
}

std::string user_content(const Json& content) {
  if (!content.is_array()) return content.is_string() ? content.get<std::string>() : "";
  bool all_text = true;
  for (const auto& part : content) {
    if (json_string(part, "type") != "text") all_text = false;
  }
  if (!all_text) return {};
  std::string result;
  for (const auto& part : content) {
    if (!result.empty()) result += "\n\n";
    result += json_string(part, "text");
  }
  return result;
}

Json tool_message_content(const Json& content) {
  return content_text(content);
}

Usage map_usage(const Json& raw) {
  Usage usage;
  const auto prompt = raw.value("prompt_tokens", std::int64_t{0});
  const auto completion = raw.value("completion_tokens", std::int64_t{0});
  std::int64_t cached = 0;
  if (raw.contains("prompt_tokens_details") && raw["prompt_tokens_details"].is_object()) {
    cached = raw["prompt_tokens_details"].value("cached_tokens", std::int64_t{0});
  }
  std::int64_t reasoning = 0;
  if (raw.contains("completion_tokens_details") && raw["completion_tokens_details"].is_object()) {
    reasoning = raw["completion_tokens_details"].value("reasoning_tokens", std::int64_t{0});
  }
  usage.input = std::max<std::int64_t>(prompt - cached, 0);
  usage.output = completion;
  usage.reasoning = reasoning;
  usage.cache_read = cached;
  return usage;
}

Json parse_arguments(const std::string& raw, std::string& parse_error) {
  const auto text = trim(raw);
  if (text.empty()) return Json::object();
  try {
    return Json::parse(text);
  } catch (const std::exception& error) {
    parse_error = std::string("工具入参不是合法 JSON：") + error.what();
    return Json();
  }
}

std::string decode_xml(std::string value) {
  std::string output;
  for (std::size_t index = 0; index < value.size();) {
    if (value[index] != '&') {
      output.push_back(value[index++]);
      continue;
    }
    const auto end = value.find(';', index + 1);
    if (end == std::string::npos) {
      output.push_back(value[index++]);
      continue;
    }
    const auto entity = value.substr(index + 1, end - index - 1);
    if (entity == "lt") output.push_back('<');
    else if (entity == "gt") output.push_back('>');
    else if (entity == "amp") output.push_back('&');
    else if (entity == "quot") output.push_back('"');
    else if (entity == "apos") output.push_back('\'');
    else if (starts_with(entity, "#x") || starts_with(entity, "#X")) {
      try {
        output.push_back(static_cast<char>(std::stoul(entity.substr(2), nullptr, 16)));
      } catch (const std::exception&) {
        output += value.substr(index, end - index + 1);
      }
    } else if (!entity.empty() && entity.front() == '#') {
      try {
        output.push_back(static_cast<char>(std::stoul(entity.substr(1), nullptr, 10)));
      } catch (const std::exception&) {
        output += value.substr(index, end - index + 1);
      }
    } else {
      output += value.substr(index, end - index + 1);
    }
    index = end + 1;
  }
  return output;
}

const std::vector<std::string>& dsml_openings() {
  static const std::vector<std::string> values = {
      "<｜｜DSML｜｜",
      "<||DSML||",
  };
  return values;
}

const std::vector<std::string>& dsml_closings() {
  static const std::vector<std::string> values = {
      "</｜｜DSML｜｜ calls>",
      "</||DSML|| calls>",
      "</｜｜DSML｜｜>",
      "</||DSML||>",
  };
  return values;
}

std::optional<std::pair<std::size_t, std::string>> find_marker(
    const std::string& text,
    const std::vector<std::string>& markers) {
  std::optional<std::pair<std::size_t, std::string>> found;
  for (const auto& marker : markers) {
    const auto index = text.find(marker);
    if (index == std::string::npos) continue;
    if (!found || index < found->first) found = std::make_pair(index, marker);
  }
  return found;
}

std::string held_opening_suffix(const std::string& text) {
  std::string held;
  for (const auto& marker : dsml_openings()) {
    const auto maximum = std::min(marker.size() - 1, text.size());
    for (std::size_t length = maximum; length > held.size(); --length) {
      if (marker.compare(marker.size() - length, length, text, text.size() - length, length) == 0) {
        held = text.substr(text.size() - length);
        break;
      }
    }
  }
  return held;
}

}  // namespace

std::vector<std::string> SseParser::feed(const char* data, std::size_t size) {
  buffer_.append(data, size);
  std::string normalized;
  normalized.reserve(buffer_.size());
  for (std::size_t index = 0; index < buffer_.size(); ++index) {
    if (buffer_[index] == '\r') {
      if (index + 1 < buffer_.size()) {
        if (buffer_[index + 1] != '\n') normalized.push_back('\n');
      } else {
        normalized.push_back('\r');
      }
    } else {
      normalized.push_back(buffer_[index]);
    }
  }
  buffer_ = std::move(normalized);

  std::vector<std::string> payloads;
  std::size_t boundary = 0;
  while ((boundary = buffer_.find("\n\n")) != std::string::npos) {
    const auto frame = buffer_.substr(0, boundary);
    buffer_.erase(0, boundary + 2);
    if (auto payload = parse_frame(frame)) payloads.push_back(std::move(*payload));
  }
  return payloads;
}

std::optional<std::string> SseParser::finish() {
  if (trim(buffer_).empty()) return std::nullopt;
  const auto frame = buffer_;
  buffer_.clear();
  return parse_frame(frame);
}

std::optional<std::string> SseParser::parse_frame(const std::string& frame) {
  std::vector<std::string> data_lines;
  for (const auto& raw_line : split(frame, '\n')) {
    if (raw_line.empty() || raw_line.front() == ':') continue;
    if (!starts_with(raw_line, "data:")) continue;
    auto data_line = raw_line.substr(5);
    if (!data_line.empty() && data_line.front() == ' ') data_line.erase(data_line.begin());
    data_lines.push_back(std::move(data_line));
  }
  if (data_lines.empty()) return std::nullopt;
  std::string result;
  for (std::size_t index = 0; index < data_lines.size(); ++index) {
    if (index > 0) result.push_back('\n');
    result += data_lines[index];
  }
  return result;
}

Json build_request_body(const LLMRequest& request) {
  Json messages = Json::array();
  std::vector<std::string> system;
  for (const auto& part : request.system) {
    if (!part.empty()) system.push_back(part);
  }
  if (!system.empty()) {
    std::string joined;
    for (std::size_t index = 0; index < system.size(); ++index) {
      if (index > 0) joined += "\n\n";
      joined += system[index];
    }
    messages.push_back({{"role", "system"}, {"content", joined}});
  }
  for (const auto& message : request.messages) messages.push_back(openai_message(message));

  Json body = {
      {"model", request.model},
      {"messages", messages},
      {"stream", true},
      {"stream_options", {{"include_usage", true}}},
  };
  if (!request.tools.empty()) {
    body["tools"] = request.tools;
    body["tool_choice"] = request.tool_choice.value_or("auto");
  } else if (request.tool_choice) {
    body["tool_choice"] = *request.tool_choice;
  }
  if (request.max_output_tokens) body["max_tokens"] = *request.max_output_tokens;
  if (request.temperature) body["temperature"] = *request.temperature;
  if (request.reasoning_effort) body["reasoning_effort"] = *request.reasoning_effort;
  return body;
}

Json openai_message(const Json& message) {
  const auto role = json_string(message, "role");
  if (role == "system") {
    return {{"role", "system"}, {"content", json_string(message, "text")}};
  }
  if (role == "user") {
    const auto& content = message["content"];
    const auto text = user_content(content);
    if (!text.empty()) return {{"role", "user"}, {"content", text}};
    return {{"role", "user"}, {"content", content}};
  }
  if (role == "assistant") {
    const auto text = json_string(message, "text");
    Json result = {{"role", "assistant"}, {"content", text.empty() ? Json(nullptr) : Json(text)}};
    if (message.contains("toolCalls") && message["toolCalls"].is_array() &&
        !message["toolCalls"].empty()) {
      Json calls = Json::array();
      for (const auto& call : message["toolCalls"]) {
        const auto input = call.value("input", Json::object());
        calls.push_back({
            {"id", json_string(call, "callID")},
            {"type", "function"},
            {"function",
             {
                 {"name", json_string(call, "name")},
                 {"arguments", input.is_string() ? input.get<std::string>() : input.dump()},
             }},
        });
      }
      result["tool_calls"] = calls;
    }
    return result;
  }
  if (role == "tool") {
    return {
        {"role", "tool"},
        {"tool_call_id", json_string(message, "callID")},
        {"content", tool_message_content(message.value("content", Json::array()))},
    };
  }
  return {{"role", "user"}, {"content", ""}};
}

std::string response_error_message(const std::string& body) {
  try {
    const auto value = Json::parse(body);
    if (value.contains("error")) {
      if (value["error"].is_string()) return value["error"].get<std::string>();
      if (value["error"].is_object()) {
        const auto message = json_string(value["error"], "message");
        if (!message.empty()) return message;
      }
    }
    const auto message = json_string(value, "message");
    if (!message.empty()) return message;
  } catch (const std::exception&) {
  }
  return truncate_text(single_line(body), 500);
}

bool StreamDecoder::push(
    const std::string& payload,
    const std::function<bool(const LLMEvent&)>& emit) {
  if (trim(payload) == "[DONE]") {
    if (!finished_) {
      if (!finish_events(last_finish_reason_.empty() ? "stop" : last_finish_reason_, emit)) {
        return false;
      }
    }
    return true;
  }
  Json chunk;
  try {
    chunk = Json::parse(payload);
  } catch (const std::exception&) {
    return true;
  }
  if (chunk.contains("error")) {
    const auto& error = chunk["error"];
    throw LLMError(
        "server",
        json_string(error, "message", "模型服务在流式响应中返回错误"));
  }
  if (chunk.contains("usage") && chunk["usage"].is_object()) {
    if (!emit(LLMEvent{"usage", "", "", "", Json(), "", map_usage(chunk["usage"]), ""})) {
      return false;
    }
  }
  if (!chunk.contains("choices") || !chunk["choices"].is_array()) return true;
  for (const auto& choice : chunk["choices"]) {
    if (!choice.contains("delta") || !choice["delta"].is_object()) continue;
    const auto& delta = choice["delta"];
    auto reasoning = json_string(delta, "reasoning_content");
    if (reasoning.empty()) reasoning = json_string(delta, "reasoning");
    if (!reasoning.empty()) {
      if (!emit(LLMEvent{"reasoning.delta", reasoning, "", "", Json(), "", {}, ""})) return false;
    }
    const auto content = json_string(delta, "content");
    if (!content.empty()) {
      if (!handle_content(content, emit)) return false;
    }
    if (delta.contains("tool_calls") && delta["tool_calls"].is_array()) {
      for (const auto& fragment : delta["tool_calls"]) {
        const auto index = fragment.value("index", 0);
        auto& pending = pending_tools_[index];
        if (pending.call_id.empty()) pending.call_id = new_id("call");
        if (fragment.contains("id") && fragment["id"].is_string()) {
          pending.call_id = fragment["id"].get<std::string>();
        }
        if (fragment.contains("function") && fragment["function"].is_object()) {
          const auto& function = fragment["function"];
          const auto name = json_string(function, "name");
          const auto arguments = json_string(function, "arguments");
          if (!name.empty()) pending.name += name;
          if (!arguments.empty()) {
            pending.arguments += arguments;
            if (!emit(LLMEvent{
                    "tool.input.delta", arguments, pending.call_id, "", Json(), "", {}, ""})) {
              return false;
            }
          }
        }
      }
    }
    const auto finish = json_string(choice, "finish_reason");
    if (!finish.empty()) {
      last_finish_reason_ = finish;
      if (!finish_events(finish, emit)) return false;
      finished_ = true;
    }
  }
  return true;
}

void StreamDecoder::finish(const std::function<bool(const LLMEvent&)>& emit) {
  if (!finished_) {
    (void)finish_events(last_finish_reason_.empty() ? "stop" : last_finish_reason_, emit);
    finished_ = true;
  }
}

bool StreamDecoder::finish_events(
    const std::string& reason,
    const std::function<bool(const LLMEvent&)>& emit) {
  if (!flush_content(emit)) return false;
  const auto calls = flush_tool_calls();
  for (const auto& call : calls) {
    if (!emit(call)) return false;
  }
  auto finish_reason = reason;
  if ((!calls.empty() || dsml_calls_detected_) && finish_reason == "stop") {
    finish_reason = "tool_calls";
  }
  return emit(LLMEvent{"finish", "", "", "", Json(), "", {}, finish_reason});
}

std::vector<LLMEvent> StreamDecoder::flush_tool_calls() {
  std::vector<LLMEvent> events;
  for (auto& [index, call] : pending_tools_) {
    (void)index;
    std::string parse_error;
    auto input = parse_arguments(call.arguments, parse_error);
    events.push_back(LLMEvent{
        "tool.call", "", call.call_id, call.name, std::move(input),
        std::move(parse_error), {}, ""});
  }
  pending_tools_.clear();
  return events;
}

bool StreamDecoder::handle_content(
    const std::string& content,
    const std::function<bool(const LLMEvent&)>& emit) {
  std::string combined = text_carry_ + content;
  text_carry_.clear();
  if (in_dsml_) {
    dsml_buffer_ += combined;
    const auto closing = find_marker(dsml_buffer_, dsml_closings());
    if (!closing) return true;
    const auto end = closing->first + closing->second.size();
    const auto block = dsml_buffer_.substr(0, end);
    const auto rest = dsml_buffer_.substr(end);
    dsml_buffer_.clear();
    in_dsml_ = false;
    if (!complete_dsml(block, emit)) return false;
    return rest.empty() || handle_content(rest, emit);
  }

  const auto opening = find_marker(combined, dsml_openings());
  if (opening) {
    const auto prefix = combined.substr(0, opening->first);
    if (!prefix.empty() &&
        !emit(LLMEvent{"text.delta", prefix, "", "", Json(), "", {}, ""})) {
      return false;
    }
    dsml_buffer_ = combined.substr(opening->first);
    in_dsml_ = true;
    const auto closing = find_marker(dsml_buffer_, dsml_closings());
    if (!closing) return true;
    const auto end = closing->first + closing->second.size();
    const auto block = dsml_buffer_.substr(0, end);
    const auto rest = dsml_buffer_.substr(end);
    dsml_buffer_.clear();
    in_dsml_ = false;
    if (!complete_dsml(block, emit)) return false;
    return rest.empty() || handle_content(rest, emit);
  }

  const auto held = held_opening_suffix(combined);
  text_carry_ = held;
  const auto visible = held.empty() ? combined : combined.substr(0, combined.size() - held.size());
  return visible.empty() ||
         emit(LLMEvent{"text.delta", visible, "", "", Json(), "", {}, ""});
}

bool StreamDecoder::flush_content(const std::function<bool(const LLMEvent&)>& emit) {
  if (in_dsml_) {
    const auto block = dsml_buffer_;
    dsml_buffer_.clear();
    in_dsml_ = false;
    if (!complete_dsml(block, emit)) return false;
  }
  if (!text_carry_.empty()) {
    const auto text = text_carry_;
    text_carry_.clear();
    if (!emit(LLMEvent{"text.delta", text, "", "", Json(), "", {}, ""})) return false;
  }
  return true;
}

bool StreamDecoder::complete_dsml(
    const std::string& block,
    const std::function<bool(const LLMEvent&)>& emit) {
  const auto calls = parse_dsml(block);
  if (!calls.empty()) {
    dsml_calls_detected_ = true;
    for (const auto& call : calls) {
      if (!emit(call)) return false;
    }
    return true;
  }
  return block.empty() ||
         emit(LLMEvent{"text.delta", block, "", "", Json(), "", {}, ""});
}

std::vector<LLMEvent> StreamDecoder::parse_dsml(const std::string& block) {
  const auto normalized =
      replace_all(block, "｜", "|");
  const std::regex invoke_pattern(
      R"REGEX(<(\|\|DSML\|\|)\s*invoke\s+name="([^"]+)">([\s\S]*?)</\1\s*invoke>)REGEX",
      std::regex::icase);
  const std::regex parameter_pattern(
      R"REGEX(<(\|\|DSML\|\|)\s*parameter\s+name="([^"]+)"(?:\s+string="(true|false)")?\s*>([\s\S]*?)</\1\s*parameter>)REGEX",
      std::regex::icase);
  std::vector<LLMEvent> events;
  for (std::sregex_iterator iterator(normalized.begin(), normalized.end(), invoke_pattern), end;
       iterator != end;
       ++iterator) {
    const auto name = decode_xml((*iterator)[2].str());
    if (name.empty()) continue;
    Json input = Json::object();
    const auto body = (*iterator)[3].str();
    for (std::sregex_iterator parameter(body.begin(), body.end(), parameter_pattern), parameter_end;
         parameter != parameter_end;
         ++parameter) {
      const auto key = decode_xml((*parameter)[2].str());
      if (key.empty()) continue;
      const auto raw = trim(decode_xml((*parameter)[4].str()));
      if ((*parameter)[3].str() == "true") {
        input[key] = raw;
      } else {
        try {
          input[key] = raw.empty() ? Json("") : Json::parse(raw);
        } catch (const std::exception&) {
          input[key] = raw;
        }
      }
    }
    events.push_back(LLMEvent{
        "tool.call", "", new_id("call"), name, std::move(input), "", {}, ""});
  }
  return events;
}

}  // namespace koda
