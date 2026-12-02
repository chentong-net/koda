#pragma once

#include "../agent/agent.h"
#include "../agent/prompt_profile.h"
#include "../config/model_config.h"
#include "../config/paths.h"
#include "../events/event_hub.h"
#include "../http/http_client.h"
#include "../llm/client.h"
#include "../permission/permission_service.h"
#include "../question/question_service.h"
#include "../session/context.h"
#include "../session/runtime.h"
#include "../tools/tool_registry.h"

#include <condition_variable>
#include <memory>
#include <mutex>

namespace koda {

using LLMClientFactory =
    std::function<std::unique_ptr<LLMClient>(const ModelConfig&)>;
using ToolRegistryFactory = std::function<ToolRegistry(const ModelConfig&)>;

class Runner final : public RunDriver {
 public:
  Runner(
      SessionManager& sessions,
      ModelConfigStore& model_configs,
      PromptProfileStore& prompt_profiles,
      PermissionService& permissions,
      QuestionService& questions,
      EventHub& event_hub,
      AppPaths paths,
      ToolRegistryFactory tool_factory,
      LLMClientFactory llm_factory = {},
      HttpClientFactory http_client_factory = {});

  void wake(const std::string& session_id) override;
  void interrupt(const std::string& session_id) override;
  bool is_running(const std::string& session_id) const override;
  void shutdown() override;

 private:
  struct RunControl {
    bool running = false;
    bool pending = false;
    std::shared_ptr<std::atomic<bool>> cancelled;
  };

  struct TurnRuntime {
    ModelConfig model;
    PromptProfile prompt_profile;
    std::unique_ptr<LLMClient> llm;
    ToolRegistry tools;
  };

  struct TurnResult {
    bool needs_continuation = false;
    int step = 1;
    bool overflow = false;
  };

  struct ToolCallRecord {
    std::string call_id;
    std::string name;
    Json input;
    std::string parse_error;
    std::size_t part_index = 0;
  };

  void start(const std::string& session_id);
  void drain(const std::string& session_id, std::shared_ptr<std::atomic<bool>> cancelled);
  TurnResult run_turn(
      const std::shared_ptr<SessionHandle>& handle,
      const Agent& agent,
      std::shared_ptr<std::atomic<bool>> cancelled,
      int step,
      int total_steps,
      bool force_final,
      const std::optional<std::string>& promotion,
      bool compacted_once = false);
  TurnResult stream_turn(
      const std::shared_ptr<SessionHandle>& handle,
      const Agent& agent,
      TurnRuntime& runtime,
      const LLMRequest& request,
      int step,
      bool final_turn,
      std::shared_ptr<std::atomic<bool>> cancelled,
      const std::vector<std::string>& system,
      std::int64_t baseline_seq);
  std::pair<int, std::vector<std::string>> promote_inputs(
      const std::shared_ptr<SessionHandle>& handle,
      const std::optional<std::string>& delivery);
  void ensure_task(
      const std::shared_ptr<SessionHandle>& handle,
      const std::vector<std::string>& inputs,
      const Agent& agent);
  void update_task_budget(
      const std::shared_ptr<SessionHandle>& handle,
      int step,
      int total_steps,
      const Agent& agent,
      bool exhausted);
  void finalize_task(
      const std::shared_ptr<SessionHandle>& handle,
      bool interrupted);
  void block_task(
      const std::shared_ptr<SessionHandle>& handle,
      const std::string& reason);
  void generate_title(
      const std::shared_ptr<SessionHandle>& handle,
      const ModelConfig& model,
      const std::shared_ptr<std::atomic<bool>>& cancelled);
  std::optional<bool> checkpoint(
      const std::shared_ptr<SessionHandle>& handle,
      const Agent& agent,
      int total_steps,
      const std::shared_ptr<std::atomic<bool>>& cancelled);
  TurnRuntime resolve_runtime(const Session& session);
  bool has_pending_input(const ProjectedState& state, const std::string& delivery) const;
  void finish_control(const std::string& session_id, bool aborted);
  static std::string latest_assistant_text(const ProjectedState& state);
  static std::string first_user_text(const ProjectedState& state);
  static std::string first_assistant_text(const ProjectedState& state);
  static std::string normalize_title(const std::string& value);

  SessionManager& sessions_;
  ModelConfigStore& model_configs_;
  PromptProfileStore& prompt_profiles_;
  PermissionService& permissions_;
  QuestionService& questions_;
  EventHub& event_hub_;
  AppPaths paths_;
  ToolRegistryFactory tool_factory_;
  LLMClientFactory llm_factory_;
  HttpClientFactory http_client_factory_;

  mutable std::mutex mutex_;
  std::condition_variable condition_;
  std::map<std::string, RunControl> controls_;
  int active_threads_ = 0;
  bool stopping_ = false;
};

}  // namespace koda
