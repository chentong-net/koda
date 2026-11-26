#pragma once

#include "../agent/prompt_profile.h"
#include "../config/model_config.h"
#include "../llm/client.h"
#include "runtime.h"

#include <mutex>

namespace koda {

struct CompactionBudget {
  std::int64_t context_window = 0;
  std::int64_t output_tokens = 0;
  std::int64_t safety_margin = 0;
  std::int64_t hard_input_tokens = 0;
  std::int64_t trigger_tokens = 0;
  std::int64_t target_tokens = 0;
  std::int64_t keep_tokens = 0;
  std::int64_t summary_input_tokens = 0;
  std::int64_t summary_output_tokens = 0;
};

struct CompactionFailure {
  std::string kind;
  std::string message;
  std::vector<std::string> missing_headings;
};

struct CompactionResult {
  bool completed = false;
  std::int64_t before_tokens = 0;
  std::int64_t after_tokens = 0;
  std::size_t summarized_messages = 0;
  std::size_t kept_messages = 0;
  std::string checkpoint_message_id;
  CompactionFailure failure;
};

struct CompactionRuntime {
  LLMClient& llm;
  ModelConfig model;
  PromptProfile prompt_profile;
};

struct CompactionInput {
  CompactionRuntime runtime;
  std::string reason;
  std::int64_t baseline_seq = 0;
  std::vector<std::string> system;
  Json tools = Json::array();
  std::shared_ptr<std::atomic<bool>> cancellation;
};

class Compaction {
 public:
  Compaction(std::shared_ptr<SessionHandle> handle, fs::path data_directory);

  CompactionResult compact(const CompactionInput& input);

 private:
  CompactionResult fail(
      const std::string& compaction_id,
      CompactionFailure failure,
      std::int64_t before_tokens);
  static std::size_t message_tokens(const Json& message);
  static std::vector<Json> split_head(
      const std::vector<Json>& history,
      std::int64_t keep_tokens,
      std::vector<Json>& tail);
  static std::string render_transcript(const std::vector<Json>& messages);
  static std::string render_system_prompt(const PromptProfile& profile);
  static CompactionFailure validate_summary(
      const std::string& text,
      const std::string& finish,
      const std::vector<std::string>& headings);
  void write_backup(
      const std::string& compaction_id,
      const CompactionInput& input,
      const std::string& before,
      const Json& metadata) const;

  std::shared_ptr<SessionHandle> handle_;
  fs::path data_directory_;
  std::mutex mutex_;
  bool busy_ = false;
};

CompactionBudget calculate_compaction_budget(const ModelConfig& config);

}  // namespace koda
