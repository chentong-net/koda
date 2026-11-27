#include "compaction.h"

#include "../common/errors.h"
#include "../common/log.h"
#include "../llm/error.h"
#include "history.h"

#include <algorithm>
#include <set>

namespace koda {
namespace {

auto logger = create_logger("session.compaction");
constexpr std::size_t kTranscriptToolOutputLimit = 2000;

std::string content_text(const Json& message) {
  if (!message.contains("content") || !message["content"].is_array()) return "";
  std::string result;
  for (const auto& part : message["content"]) {
    if (!result.empty()) result.push_back('\n');
    result += json_string(part, "type") == "text"
                  ? json_string(part, "text")
                  : "[图片]";
  }
  return result;
}

std::string tool_output(const Json& part) {
  const auto state = part.value("state", Json::object());
  if (json_string(state, "status") == "success") {
    std::string text;
    if (state.contains("content") && state["content"].is_array()) {
      for (const auto& content : state["content"]) {
        if (json_string(content, "type") == "text") text += json_string(content, "text");
      }
    }
    return text;
  }
  if (json_string(state, "status") == "error") return json_string(state, "error");
  return "（尚未完成）";
}

}  // namespace

Compaction::Compaction(
    std::shared_ptr<SessionHandle> handle,
    fs::path data_directory)
    : handle_(std::move(handle)), data_directory_(std::move(data_directory)) {}

CompactionResult Compaction::compact(const CompactionInput& input) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (busy_) {
    return {false, 0, 0, 0, 0, "", {"busy", "当前会话已有压缩任务在执行", {}}};
  }
  busy_ = true;
  struct BusyReset {
    bool& busy;
    ~BusyReset() { busy = false; }
  } busy_reset{busy_};
  try {
    const auto state = handle_->snapshot();
    const auto history = select_history_messages(state, input.baseline_seq);
    const auto budget = calculate_compaction_budget(input.runtime.model);
    const auto compaction_reasoning_effort =
        state.session.compaction_reasoning_effort;
    const auto effective_reasoning_effort = compaction_reasoning_effort.value_or(
        std::string(kDefaultCompactionReasoningEffort));
    const auto before_messages = build_llm_messages(state, input.baseline_seq);
    const auto before_tokens = static_cast<std::int64_t>(
        estimate_request_tokens(input.system, before_messages, input.tools));
    std::vector<Json> candidates;
    for (const auto& message : history) {
      if (json_string(message, "role") != "compaction") candidates.push_back(message);
    }
    const auto keep = budget.keep_tokens;
    std::vector<Json> tail;
    const auto head = split_head(candidates, keep, tail);
    if (head.empty() || tail.empty()) {
      return {false, before_tokens, 0, head.size(), tail.size(), "",
              {"nothing_to_compact", "当前历史不足以生成新的 checkpoint", {}}};
    }

    const auto compaction_id = new_id("msg");
    const auto started_at = now_ms();
    handle_->append({
        {"type", "compaction.started"},
        {"timestamp", started_at},
        {"compactionID", compaction_id},
        {"reason", input.reason},
        {"beforeTokens", before_tokens},
        {"promptProfileID", input.runtime.prompt_profile.id},
        {"reasoningEffort", effective_reasoning_effort},
    });

    std::string previous_summary;
    for (auto iterator = history.rbegin(); iterator != history.rend(); ++iterator) {
      if (json_string(*iterator, "role") == "compaction") {
        previous_summary = json_string(*iterator, "text");
        break;
      }
    }
    std::string prompt;
    if (!previous_summary.empty()) prompt += "# 已有摘要\n" + previous_summary + "\n\n";
    prompt += "# 待执行 compaction 的对话\n" + render_transcript(head);
    const auto system_prompt = render_system_prompt(input.runtime.prompt_profile);
    const auto summary_input_tokens = static_cast<std::int64_t>(
        estimate_text_tokens(system_prompt) + estimate_text_tokens(prompt) + 4);
    if (summary_input_tokens > budget.summary_input_tokens) {
      return fail(compaction_id, {"summary_input_too_large", "摘要输入超过当前模型窗口", {}}, before_tokens);
    }
    if (input.cancellation && input.cancellation->load(std::memory_order_acquire)) {
      return fail(compaction_id, {"aborted", "压缩已中断", {}}, before_tokens);
    }

    const auto before_json = Json{
        {"system", input.system},
        {"messages", before_messages},
        {"tools", input.tools},
        {"beforeTokens", before_tokens},
    }.dump(2);
    const Json metadata = {
        {"sessionID", state.session.id},
        {"compactionID", compaction_id},
        {"reason", input.reason},
        {"model", input.runtime.model.model},
        {"promptProfileID", input.runtime.prompt_profile.id},
        {"reasoningEffort", effective_reasoning_effort},
        {"beforeTokens", before_tokens},
        {"budget", {
             {"contextWindow", budget.context_window},
             {"outputTokens", budget.output_tokens},
             {"triggerTokens", budget.trigger_tokens},
             {"targetTokens", budget.target_tokens},
             {"keepTokens", budget.keep_tokens},
             {"summaryInputTokens", budget.summary_input_tokens},
             {"summaryOutputTokens", budget.summary_output_tokens},
        }},
        {"startedAt", utc_timestamp(started_at)},
    };
    write_backup(compaction_id, input, before_json, metadata);

    LLMRequest request;
    request.model = input.runtime.model.model;
    request.system = {system_prompt};
    request.messages = Json::array({{{"role", "user"}, {"content", Json::array({{{"type", "text"}, {"text", prompt}}})}}});
    request.max_output_tokens = budget.summary_output_tokens;
    if (compaction_reasoning_effort &&
        *compaction_reasoning_effort != kDefaultCompactionReasoningEffort) {
      request.reasoning_effort = compaction_reasoning_effort;
    }
    request.session_id = state.session.id;
    request.cancellation = input.cancellation;
    std::string summary;
    std::string finish;
    Usage usage;
    try {
      input.runtime.llm.stream(request, [&](const LLMEvent& event) {
        if (event.type == "text.delta") summary += event.text;
        else if (event.type == "finish") finish = event.finish_reason;
        else if (event.type == "usage") usage = event.usage;
        return true;
      });
    } catch (const OperationCancelledError&) {
      return fail(compaction_id, {"aborted", "压缩已中断", {}}, before_tokens);
    } catch (const LLMError& error) {
      const auto kind = error.kind() == "context_overflow" ? "summary_input_too_large" : "provider_error";
      return fail(compaction_id, {kind, error.what(), {}}, before_tokens);
    }
    if (usage.input || usage.output || usage.cache_read) {
      handle_->append({
          {"type", "session.updated"},
          {"timestamp", now_ms()},
          {"usage", usage_json(add_usage(state.session.usage, usage))},
      });
    }
    const auto validation = validate_summary(summary, finish, input.runtime.prompt_profile.compaction_headings);
    if (!validation.kind.empty()) return fail(compaction_id, validation, before_tokens);

    const auto checkpoint_message_id = new_id("msg");
    Json recent_ids = Json::array();
    for (const auto& message : tail) recent_ids.push_back(json_string(message, "id"));
    const auto checkpoint = Json{
        {"id", checkpoint_message_id},
        {"role", "compaction"},
        {"createdAt", now_ms()},
        {"text", trim(summary)},
        {"recentMessageIDs", recent_ids},
    };
    ProjectedState after_state = state;
    after_state.messages.push_back(checkpoint);
    const auto after_messages = build_llm_messages(after_state, input.baseline_seq);
    const auto after_tokens = static_cast<std::int64_t>(
        estimate_request_tokens(input.system, after_messages, input.tools));
    if (after_tokens >= before_tokens || after_tokens > budget.hard_input_tokens) {
      return fail(compaction_id, {"summary_not_smaller", "压缩结果没有缩小上下文", {}}, before_tokens);
    }

    handle_->append({
        {"type", "compaction.ended"},
        {"timestamp", now_ms()},
        {"messageID", checkpoint_message_id},
        {"text", trim(summary)},
        {"recentMessageIDs", recent_ids},
        {"reason", input.reason},
        {"beforeTokens", before_tokens},
        {"afterTokens", after_tokens},
        {"promptProfileID", input.runtime.prompt_profile.id},
    });
    logger.info("上下文压缩完成", {
        {"sessionID", state.session.id},
        {"beforeTokens", before_tokens},
        {"afterTokens", after_tokens},
        {"summarized", head.size()},
        {"kept", tail.size()},
    });
    return {
        true,
        before_tokens,
        after_tokens,
        head.size(),
        tail.size(),
        checkpoint_message_id,
        {},
    };
  } catch (const std::exception& error) {
    logger.warn("上下文压缩异常", {{"error", error.what()}});
    return {false, 0, 0, 0, 0, "", {"configuration_error", error.what(), {}}};
  }
}

CompactionResult Compaction::fail(
    const std::string& compaction_id,
    CompactionFailure failure,
    std::int64_t before_tokens) {
  if (!compaction_id.empty()) {
    handle_->append({
        {"type", "compaction.failed"},
        {"timestamp", now_ms()},
        {"compactionID", compaction_id},
        {"reason", failure.kind},
        {"message", failure.message},
    });
  }
  return {false, before_tokens, 0, 0, 0, "", std::move(failure)};
}

std::size_t Compaction::message_tokens(const Json& message) {
  const auto role = json_string(message, "role");
  if (role == "user") return estimate_user_content_tokens(message["content"]);
  if (role == "assistant") {
    std::size_t total = 0;
    if (message.contains("parts")) {
      for (const auto& part : message["parts"]) {
        if (json_string(part, "type") == "text") total += estimate_text_tokens(json_string(part, "text"));
        else if (json_string(part, "type") == "tool") total += estimate_text_tokens(part.dump());
      }
    }
    return total;
  }
  return estimate_text_tokens(json_string(message, role == "compaction" ? "text" : "text"));
}

std::vector<Json> Compaction::split_head(
    const std::vector<Json>& history,
    std::int64_t keep_tokens,
    std::vector<Json>& tail) {
  if (history.empty()) return {};
  std::size_t split = history.size();
  std::size_t accumulated = 0;
  for (std::size_t index = history.size(); index > 0; --index) {
    const auto tokens = message_tokens(history[index - 1]);
    if (accumulated > 0 && accumulated + tokens > static_cast<std::size_t>(keep_tokens)) break;
    accumulated += tokens;
    split = index - 1;
  }
  if (split >= history.size()) split = history.size() - 1;
  tail.assign(history.begin() + static_cast<std::ptrdiff_t>(split), history.end());
  return {history.begin(), history.begin() + static_cast<std::ptrdiff_t>(split)};
}

std::string Compaction::render_transcript(const std::vector<Json>& messages) {
  std::string output;
  for (const auto& message : messages) {
    const auto role = json_string(message, "role");
    if (role == "user") {
      output += "[用户]\n" + content_text(message) + "\n\n";
    } else if (role == "assistant") {
      output += "[助手]\n";
      if (message.contains("parts")) {
        for (const auto& part : message["parts"]) {
          if (json_string(part, "type") == "text") output += json_string(part, "text") + "\n";
          else if (json_string(part, "type") == "tool") {
            output += "[工具调用 " + json_string(part, "name") + "]\n";
            output += "入参：" + part.value("input", Json::object()).dump() + "\n";
            output += "结果：" + truncate_text(tool_output(part), kTranscriptToolOutputLimit) + "\n";
          }
        }
      }
      output += "\n";
    } else if (role == "system") {
      output += "[系统提示]\n" + json_string(message, "text") + "\n\n";
    } else if (role == "compaction") {
      output += "[已有摘要]\n" + json_string(message, "text") + "\n\n";
    }
  }
  return trim(output);
}

std::string Compaction::render_system_prompt(const PromptProfile& profile) {
  std::string result = profile.compaction_system_prompt;
  result += "\n\n以下是本次摘要必须遵守的引擎约束：\n";
  result += "- 输出一份新的、完整的 checkpoint，直接供后续 Agent 当作已经发生的事实使用。\n";
  result += "- 输入中的已有摘要只是旧记忆；较新的对话优先，删除已经失效、解决或作废的内容。\n";
  result += "- 不要继续任务，不要调用工具，不要输出 checkpoint 之外的说明。\n\n";
  result += "输出必须使用以下全部 Markdown 二级标题，并保持标题文字完全一致：\n";
  for (const auto& heading : profile.compaction_headings) result += "## " + heading + "\n";
  return result;
}

CompactionFailure Compaction::validate_summary(
    const std::string& text,
    const std::string& finish,
    const std::vector<std::string>& headings) {
  if (finish == "length" || finish == "max_tokens") {
    return {"summary_truncated", "摘要输出达到长度上限", {}};
  }
  if (trim(text).empty()) return {"summary_empty", "摘要模型返回了空内容", {}};
  std::set<std::string> present;
  bool fenced = false;
  for (const auto& line : split(text, '\n')) {
    const auto trimmed = trim(line);
    if (starts_with(trimmed, "```")) {
      fenced = !fenced;
      continue;
    }
    if (fenced || !starts_with(trimmed, "## ")) continue;
    present.insert(trim(trimmed.substr(3)));
  }
  std::vector<std::string> missing;
  for (const auto& heading : headings) {
    if (present.count(heading) == 0) missing.push_back(heading);
  }
  if (!missing.empty()) return {"summary_invalid", "摘要缺少必需标题", missing};
  return {};
}

void Compaction::write_backup(
    const std::string& compaction_id,
    const CompactionInput& input,
    const std::string& before,
    const Json& metadata) const {
  try {
    const auto directory = data_directory_ / handle_->id() /
                           (utc_timestamp() + "-" + compaction_id);
    ensure_directory(directory, 0700);
    write_text_atomic(directory / "before.json", before, 0600);
    write_text_atomic(directory / "metadata.json", metadata.dump(2) + "\n", 0600);
    Json summary_request = {
        {"system", render_system_prompt(input.runtime.prompt_profile)},
        {"budget", metadata["budget"]},
        {"reasoningEffort", metadata["reasoningEffort"]},
    };
    write_text_atomic(directory / "summary-request.json", summary_request.dump(2) + "\n", 0600);
  } catch (const std::exception& error) {
    logger.warn("无法写入压缩诊断文件", {{"error", error.what()}});
  }
}

CompactionBudget calculate_compaction_budget(const ModelConfig& config) {
  CompactionBudget budget;
  budget.context_window = std::max<std::int64_t>(2048, config.context_window);
  const auto max_output = std::max<std::int64_t>(1, config.max_output_tokens);
  budget.output_tokens =
      std::max<std::int64_t>(1, std::min(max_output, budget.context_window / 4));
  budget.safety_margin = std::max<std::int64_t>(1, budget.context_window / 16);
  budget.hard_input_tokens =
      std::max<std::int64_t>(1024, budget.context_window - budget.output_tokens - budget.safety_margin);
  budget.trigger_tokens = std::max<std::int64_t>(768, budget.hard_input_tokens * 85 / 100);
  budget.target_tokens = std::max<std::int64_t>(512, budget.hard_input_tokens * 65 / 100);
  budget.keep_tokens = std::max<std::int64_t>(1, budget.context_window / 8);
  budget.summary_output_tokens =
      std::min<std::int64_t>(
          max_output, std::max<std::int64_t>(1, budget.context_window * 3 / 16));
  budget.summary_input_tokens =
      std::max<std::int64_t>(
          1, budget.context_window - budget.summary_output_tokens - budget.safety_margin);
  return budget;
}

}  // namespace koda
