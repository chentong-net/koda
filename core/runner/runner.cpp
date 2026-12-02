#include "runner.h"

#include "../common/errors.h"
#include "../common/log.h"
#include "../llm/error.h"
#include "../session/compaction.h"
#include "../session/history.h"
#include "../session/task.h"

#include <algorithm>
#include <set>
#include <thread>
#include <utility>

namespace koda {
namespace {

auto logger = create_logger("runner");

const char* kTitlePrompt =
    "你负责为 Coding Agent 对话生成短标题。只输出一个中文标题，不要解释、Markdown 或引号。"
    "标题应描述具体工程任务，长度 2 到 20 个汉字。";

const char* kSoftStepsPrompt =
    "任务已经接近步数软上限。请立即评估当前进度，优先完成关键步骤，避免无目的重复读取。"
    "如果已经收集足够信息，请进入收尾。";

const char* kStopPrompt =
    "用户已经选择停止继续执行或已达到安全步数上限。工具已经禁用。"
    "请根据当前状态输出文本总结，明确已完成工作、未完成事项和用户下一步行动。";

std::string message_text(const Json& message) {
  if (!message.contains("parts") || !message["parts"].is_array()) return "";
  std::string result;
  for (const auto& part : message["parts"]) {
    if (json_string(part, "type") == "text") result += json_string(part, "text");
  }
  return trim(result);
}

Json tool_settlement_event(
    const std::string& call_id,
    const ToolSettlement& settlement) {
  Json event = {
      {"type", "tool.settled"},
      {"timestamp", now_ms()},
      {"callID", call_id},
      {"status", settlement.status},
  };
  if (!settlement.output.is_null()) event["output"] = settlement.output;
  if (!settlement.content.empty()) event["content"] = settlement.content;
  if (!settlement.output_paths.empty()) event["outputPaths"] = settlement.output_paths;
  if (!settlement.error.empty()) event["error"] = settlement.error;
  if (!settlement.metadata.empty()) event["metadata"] = settlement.metadata;
  return event;
}

std::string stable_tool_signature(const std::string& name, const Json& input) {
  return name + ":" + input.dump();
}

}  // namespace

Runner::Runner(
    SessionManager& sessions,
    ModelConfigStore& model_configs,
    PromptProfileStore& prompt_profiles,
    PermissionService& permissions,
    QuestionService& questions,
    EventHub& event_hub,
    AppPaths paths,
    ToolRegistryFactory tool_factory,
    LLMClientFactory llm_factory,
    HttpClientFactory http_client_factory)
    : sessions_(sessions),
      model_configs_(model_configs),
      prompt_profiles_(prompt_profiles),
      permissions_(permissions),
      questions_(questions),
      event_hub_(event_hub),
      paths_(std::move(paths)),
      tool_factory_(std::move(tool_factory)),
      llm_factory_(std::move(llm_factory)),
      http_client_factory_(
          normalize_http_client_factory(
              std::move(http_client_factory))) {
  if (!llm_factory_) {
    const auto http_client_factory = http_client_factory_;
    llm_factory_ = [http_client_factory](
                       const ModelConfig& config) -> std::unique_ptr<LLMClient> {
      return std::make_unique<LLMClient>(
          LLMClientConfig{
              config.base_url,
              config.api_key,
              config.headers,
          },
          http_client_factory);
    };
  }
}

void Runner::wake(const std::string& session_id) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_) return;
    auto& control = controls_[session_id];
    if (control.running) {
      control.pending = true;
      return;
    }
    control.running = true;
    control.pending = false;
    control.cancelled = std::make_shared<std::atomic<bool>>(false);
  }
  start(session_id);
}

void Runner::start(const std::string& session_id) {
  std::shared_ptr<std::atomic<bool>> cancelled;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto iterator = controls_.find(session_id);
    if (iterator == controls_.end() || !iterator->second.running) return;
    cancelled = iterator->second.cancelled;
    ++active_threads_;
  }
  std::thread([this, session_id, cancelled] {
    try {
      drain(session_id, cancelled);
    } catch (const std::exception& error) {
      logger.error("回合执行异常终止", {{"sessionID", session_id}, {"error", error.what()}});
      try {
        auto handle = sessions_.handle(session_id);
        handle->append({
            {"type", "session.failed"},
            {"timestamp", now_ms()},
            {"message", error.what()},
        });
      } catch (const std::exception&) {
      }
    }
    finish_control(session_id, cancelled->load(std::memory_order_acquire));
  }).detach();
}

void Runner::finish_control(const std::string& session_id, bool aborted) {
  bool restart = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto iterator = controls_.find(session_id);
    if (iterator != controls_.end()) {
      // The wake may have been consumed by the run that is ending. Restart
      // only when at least one admitted input is still awaiting promotion.
      const bool wake_requested =
          !stopping_ && iterator->second.pending && !aborted;
      bool has_pending_inputs = false;
      if (wake_requested) {
        try {
          has_pending_inputs = sessions_.handle(session_id)->has_pending_inputs();
        } catch (const std::exception& error) {
          logger.warn("无法检查待处理输入", {
              {"sessionID", session_id},
              {"error", error.what()},
          });
        }
      }
      restart = wake_requested && has_pending_inputs;
      iterator->second.running = restart;
      iterator->second.pending = false;
      iterator->second.cancelled = restart
                                       ? std::make_shared<std::atomic<bool>>(false)
                                       : nullptr;
    }
    --active_threads_;
    condition_.notify_all();
  }
  if (restart) start(session_id);
}

void Runner::interrupt(const std::string& session_id) {
  std::shared_ptr<std::atomic<bool>> cancelled;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto iterator = controls_.find(session_id);
    if (iterator == controls_.end() || !iterator->second.running) return;
    iterator->second.pending = false;
    cancelled = iterator->second.cancelled;
  }
  try {
    sessions_.handle(session_id)->append({
        {"type", "run.interrupted"},
        {"timestamp", now_ms()},
    });
  } catch (const std::exception&) {
  }
  cancelled->store(true, std::memory_order_release);
  std::unique_lock<std::mutex> lock(mutex_);
  condition_.wait_for(lock, std::chrono::seconds(30), [&] {
    const auto iterator = controls_.find(session_id);
    return iterator == controls_.end() || !iterator->second.running;
  });
}

bool Runner::is_running(const std::string& session_id) const {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto iterator = controls_.find(session_id);
  return iterator != controls_.end() && iterator->second.running;
}

void Runner::shutdown() {
  std::unique_lock<std::mutex> lock(mutex_);
  stopping_ = true;
  for (auto& [id, control] : controls_) {
    (void)id;
    control.pending = false;
    if (control.cancelled) control.cancelled->store(true, std::memory_order_release);
  }
  condition_.wait(lock, [&] { return active_threads_ == 0; });
}

void Runner::drain(
    const std::string& session_id,
    std::shared_ptr<std::atomic<bool>> cancelled) {
  const auto handle = sessions_.handle(session_id);
  auto state = handle->snapshot();
  const auto* resolved_agent = find_agent(state.session.agent);
  const Agent& agent = resolved_agent != nullptr ? *resolved_agent : default_agent();
  std::optional<std::string> promotion;
  if (has_pending_input(state, "steer")) promotion = "steer";
  else if (has_pending_input(state, "queue")) promotion = "queue";
  handle->append({{"type", "run.started"}, {"timestamp", now_ms()}});
  logger.info("开始执行回合", {{"sessionID", session_id}, {"pending", state.pending_inputs.size()}});

  try {
    while (!cancelled->load(std::memory_order_acquire)) {
      int step = 1;
      int total_steps = 1;
      bool force_final = false;
      bool needs_continuation = true;
      while (needs_continuation && !cancelled->load(std::memory_order_acquire)) {
        const auto current = handle->snapshot();
        if (step > agent.checkpoint_steps && !has_pending_input(current, "steer")) {
          const auto decision = checkpoint(handle, agent, total_steps, cancelled);
          if (!decision) break;
          step = 1;
          force_final = !*decision;
        }
        const auto result = run_turn(
            handle,
            agent,
            cancelled,
            step,
            total_steps,
            force_final,
            promotion);
        needs_continuation = result.needs_continuation;
        step = result.step + 1;
        ++total_steps;
        force_final = false;
        promotion = "steer";
        const auto latest = handle->snapshot();
        if (!needs_continuation && has_pending_input(latest, "steer")) {
          needs_continuation = true;
        }
      }
      if (cancelled->load(std::memory_order_acquire)) break;
      const auto latest = handle->snapshot();
      if (!has_pending_input(latest, "queue")) break;
      finalize_task(handle, false);
      promotion = "queue";
    }
  } catch (const std::exception& error) {
    logger.error("回合执行失败", {{"sessionID", session_id}, {"error", error.what()}});
    try {
      handle->append({
          {"type", "session.failed"},
          {"timestamp", now_ms()},
          {"message", error.what()},
      });
      block_task(handle, error.what());
    } catch (const std::exception&) {
    }
  }

  finalize_task(handle, cancelled->load(std::memory_order_acquire));
  if (!cancelled->load(std::memory_order_acquire)) {
    try {
      const auto state = handle->snapshot();
      const auto model = model_configs_.require(state.session.model_config_id);
      generate_title(handle, model, cancelled);
    } catch (const std::exception& error) {
      logger.warn("生成会话标题失败", {{"sessionID", session_id}, {"error", error.what()}});
    }
  }
  handle->append({{"type", "run.idle"}, {"timestamp", now_ms()}});
  logger.info("回合执行结束", {{"sessionID", session_id}});
}

Runner::TurnResult Runner::run_turn(
    const std::shared_ptr<SessionHandle>& handle,
    const Agent& agent,
    std::shared_ptr<std::atomic<bool>> cancelled,
    int step,
    int total_steps,
    bool force_final,
    const std::optional<std::string>& promotion,
    bool compacted_once) {
  const auto [promoted_count, promoted_texts] = promote_inputs(handle, promotion);
  if (cancelled->load(std::memory_order_acquire)) return {false, step, false};
  const int effective_step = promoted_count > 0 ? 1 : step;
  const bool hard_limit = agent.hard_steps > 0 && total_steps >= agent.hard_steps;
  const bool final_turn = force_final || hard_limit;
  ensure_task(handle, promoted_texts, agent);
  update_task_budget(handle, effective_step, total_steps, agent, final_turn);

  auto runtime = resolve_runtime(handle->snapshot().session);
  SystemContextManager context;
  const auto system_context = context.ensure(handle);
  auto messages = build_llm_messages(handle->snapshot(), system_context.baseline_seq);
  auto tools = final_turn ? Json::array() : runtime.tools.definitions(runtime.model);
  std::vector<std::string> system = {runtime.prompt_profile.system_prompt, system_context.baseline};
  if (final_turn) system.push_back(kStopPrompt);
  else {
    const auto task = handle->snapshot().task;
    const auto budget_json = task ? task->value("budget", Json::object()) : Json::object();
    if (effective_step >= budget_json.value("softSteps", agent.checkpoint_steps)) {
      system.push_back(kSoftStepsPrompt);
    }
  }
  const auto budget = calculate_compaction_budget(runtime.model);
  const auto estimated = static_cast<std::int64_t>(
      estimate_request_tokens(system, messages, tools));
  if (!compacted_once && estimated >= budget.trigger_tokens) {
    Compaction compaction(handle, paths_.compaction);
    const auto result = compaction.compact({
        {*runtime.llm, runtime.model, runtime.prompt_profile},
        "automatic",
        system_context.baseline_seq,
        system,
        tools,
        cancelled,
    });
    if (result.completed) {
      context.replace(handle);
      return run_turn(
          handle,
          agent,
          cancelled,
          effective_step,
          total_steps,
          force_final,
          std::nullopt,
          true);
    }
    const auto reason = "上下文压缩失败：" + result.failure.message;
    handle->append({
        {"type", "session.failed"},
        {"timestamp", now_ms()},
        {"message", reason},
    });
    block_task(handle, reason);
    return {false, effective_step, false};
  }

  LLMRequest request;
  request.model = runtime.model.model;
  request.system = system;
  request.messages = std::move(messages);
  request.tools = std::move(tools);
  request.tool_choice = final_turn ? std::optional<std::string>("none") : std::nullopt;
  request.max_output_tokens = budget.output_tokens;
  request.temperature = runtime.model.temperature;
  request.reasoning_effort = handle->snapshot().session.reasoning_effort;
  request.session_id = handle->id();
  request.cancellation = cancelled;

  auto result = stream_turn(
      handle,
      agent,
      runtime,
      request,
      effective_step,
      final_turn,
      cancelled,
      system,
      system_context.baseline_seq);
  if (!result.overflow) return result;

  Compaction compaction(handle, paths_.compaction);
  const auto compacted = compaction.compact({
      {*runtime.llm, runtime.model, runtime.prompt_profile},
      "overflow",
      system_context.baseline_seq,
      system,
      request.tools,
      cancelled,
  });
  if (!compacted.completed) {
    const auto reason = "上下文超限后压缩失败：" + compacted.failure.message;
    handle->append({
        {"type", "session.failed"},
        {"timestamp", now_ms()},
        {"message", reason},
    });
    block_task(handle, reason);
    return {false, effective_step, false};
  }
  context.replace(handle);
  return run_turn(
      handle,
      agent,
      cancelled,
      effective_step + 1,
      total_steps + 1,
      force_final,
      std::nullopt,
      true);
}

Runner::TurnResult Runner::stream_turn(
    const std::shared_ptr<SessionHandle>& handle,
    const Agent& agent,
    TurnRuntime& runtime,
    const LLMRequest& request,
    int step,
    bool final_turn,
    std::shared_ptr<std::atomic<bool>> cancelled,
    const std::vector<std::string>& system,
    std::int64_t baseline_seq) {
  (void)system;
  (void)baseline_seq;
  const auto message_id = new_id("msg");
  const auto started_at = now_ms();
  handle->append({
      {"type", "message.started"},
      {"timestamp", started_at},
      {"messageID", message_id},
      {"model", request.model},
  });

  std::size_t part_index = 0;
  std::optional<std::pair<std::string, std::string>> current_part;
  std::vector<ToolCallRecord> calls;
  std::string finish_reason;
  std::string text_output;
  Usage usage;
  bool produced = false;

  auto publish_live = [&](Json event) {
    event["sessionID"] = handle->id();
    event["timestamp"] = now_ms();
    event_hub_.publish(event);
  };

  auto flush_part = [&] {
    if (!current_part || current_part->second.empty()) {
      current_part.reset();
      return;
    }
    handle->append({
        {"type", current_part->first == "text" ? "part.text" : "part.reasoning"},
        {"timestamp", now_ms()},
        {"messageID", message_id},
        {"index", part_index},
        {"text", current_part->second},
    });
    ++part_index;
    current_part.reset();
  };

  try {
    runtime.llm->stream(request, [&](const LLMEvent& event) {
      if (cancelled->load(std::memory_order_acquire)) return false;
      if (event.type == "text.delta" || event.type == "reasoning.delta") {
        produced = true;
        const auto kind = event.type == "text.delta" ? "text" : "reasoning";
        if (event.type == "text.delta") text_output += event.text;
        if (!current_part || current_part->first != kind) {
          flush_part();
          current_part = std::make_pair(kind, std::string());
        }
        current_part->second += event.text;
        publish_live({
            {"type", event.type},
            {"messageID", message_id},
            {"index", part_index},
            {"text", event.text},
        });
      } else if (event.type == "tool.input.delta") {
        produced = true;
        publish_live({
            {"type", "tool.input.delta"},
            {"callID", event.call_id},
            {"text", event.text},
        });
      } else if (event.type == "tool.call") {
        produced = true;
        flush_part();
        const auto index = part_index++;
        handle->append({
            {"type", "tool.called"},
            {"timestamp", now_ms()},
            {"messageID", message_id},
            {"index", index},
            {"callID", event.call_id},
            {"name", event.name},
            {"input", event.input},
        });
        calls.push_back({event.call_id, event.name, event.input, event.parse_error, index});
      } else if (event.type == "usage") {
        usage = event.usage;
      } else if (event.type == "finish") {
        finish_reason = event.finish_reason;
      }
      return true;
    });
  } catch (const OperationCancelledError&) {
    flush_part();
    handle->append({
        {"type", "message.ended"},
        {"timestamp", now_ms()},
        {"messageID", message_id},
        {"finish", "interrupted"},
        {"error", "回合已被中断"},
    });
    return {false, step, false};
  } catch (const LLMError& error) {
    flush_part();
    handle->append({
        {"type", "message.ended"},
        {"timestamp", now_ms()},
        {"messageID", message_id},
        {"finish", error.kind() == "context_overflow" ? "overflow" : "error"},
        {"error", error.what()},
    });
    if (error.kind() == "context_overflow" && !produced && !final_turn) {
      return {false, step, true};
    }
    handle->append({
        {"type", "session.failed"},
        {"timestamp", now_ms()},
        {"message", error.what()},
    });
    block_task(handle, error.what());
    return {false, step, false};
  }
  flush_part();
  if (cancelled->load(std::memory_order_acquire)) {
    handle->append({
        {"type", "message.ended"},
        {"timestamp", now_ms()},
        {"messageID", message_id},
        {"finish", "interrupted"},
        {"error", "回合已被中断"},
    });
    return {false, step, false};
  }

  bool declined = false;
  if (!calls.empty() && !final_turn) {
    for (std::size_t call_index = 0; call_index < calls.size(); ++call_index) {
      const auto& call = calls[call_index];
      if (declined || cancelled->load(std::memory_order_acquire)) {
        const ToolSettlement rejected{
            call.name, "error", Json(), Json::array(), {},
            cancelled->load() ? "工具调用已取消，未执行" : "用户拒绝权限后剩余工具调用未执行",
            {{"failureKind", "aborted"}},
        };
        handle->append(tool_settlement_event(call.call_id, rejected));
        continue;
      }

      ToolContext context;
      context.session_id = handle->id();
      const auto state = handle->snapshot();
      context.directory = state.session.directory;
      context.protected_state_directory = paths_.state;
      context.model_config = &runtime.model;
      context.call_id = call.call_id;
      context.cancellation = cancelled;
      context.http_client_factory = http_client_factory_;
      context.authorize = [&](const std::string& action,
                              const std::vector<std::string>& resources,
                              const std::vector<std::string>& save) {
        permissions_.assert_permission(
            handle,
            agent,
            call.call_id,
            action,
            resources,
            save,
            cancelled);
      };
      context.ask_question = [&](const Json& questions) {
        return questions_.ask(
            handle,
            "tool",
            "需要你的确认",
            call.call_id,
            questions,
            cancelled);
      };
      context.get_todos = [&] {
        return handle->snapshot().session.todos;
      };
      context.set_todos = [&](std::vector<Todo> todos) {
        Json items = Json::array();
        for (const auto& todo : todos) items.push_back(todo_json(todo));
        handle->append({
            {"type", "session.todos"},
            {"timestamp", now_ms()},
            {"todos", items},
        });
      };

      try {
        const auto settlement = runtime.tools.settle(
            {call.call_id, call.name, call.input, call.parse_error},
            context);
        handle->append(tool_settlement_event(call.call_id, settlement));
        auto task = handle->snapshot().task;
        if (task && !task->contains("outcome")) {
          auto changed_paths = task->value("changedPaths", Json::array());
          std::set<std::string> known;
          for (const auto& path : changed_paths) {
            if (path.is_string()) known.insert(path.get<std::string>());
          }
          if (settlement.metadata.contains("changedPaths")) {
            for (const auto& path : settlement.metadata["changedPaths"]) {
              if (path.is_string() && known.insert(path.get<std::string>()).second) {
                changed_paths.push_back(path);
              }
            }
          }
          const auto signature = stable_tool_signature(call.name, call.input);
          const auto observation = truncate_text(
              settlement.error.empty() ? settlement.output.dump() : settlement.error,
              300);
          const auto previous_signature = task->value("lastToolSignature", "");
          const auto previous_observation = task->value("lastObservation", "");
          const int previous_repeated = task->value("repeatedToolCalls", 0);
          const int repeated = previous_signature == signature &&
                                       previous_observation == observation
                                   ? previous_repeated + 1
                                   : 0;
          const int tool_calls = task->value("toolCalls", 0) + 1;
          const bool todo_changed =
              call.name == "todowrite" && settlement.status == "success" &&
              settlement.output.value("changed", false);
          const int todo_revision =
              task->value("todoRevision", 0) + (todo_changed ? 1 : 0);
          std::string phase = json_string(*task, "phase");
          if (repeated >= 3) phase = "blocked";
          else if (settlement.metadata.value("needsInput", false)) phase = "clarify";
          else if (settlement.metadata.value("effect", "") == "mutation") phase = "execute";
          else if (call.name == "todowrite") phase = "plan";
          (*task)["changedPaths"] = changed_paths;
          (*task)["phase"] = phase;
          (*task)["toolCalls"] = tool_calls;
          (*task)["repeatedToolCalls"] = repeated;
          (*task)["todoRevision"] = todo_revision;
          if (todo_changed) (*task)["lastTodoUpdateToolCall"] = tool_calls;
          (*task)["lastToolSignature"] = signature;
          (*task)["lastObservation"] = observation;
          (*task)["updatedAt"] = now_ms();
          handle->append({
              {"type", "task.updated"},
              {"timestamp", now_ms()},
              {"task", *task},
          });
        }
      } catch (const PermissionDeclinedError& error) {
        const bool interrupted = cancelled->load(std::memory_order_acquire);
        const ToolSettlement denied{
            call.name, "error", Json(), Json::array(), {}, error.what(),
            {{"effect", "state"},
             {"failureKind", interrupted ? "aborted" : "permission"}},
        };
        handle->append(tool_settlement_event(call.call_id, denied));
        if (interrupted) {
          continue;
        }
        declined = true;
        block_task(handle, error.what());
      } catch (const std::exception& error) {
        const ToolSettlement failed{
            call.name, "error", Json(), Json::array(), {},
            "工具执行失败：" + std::string(error.what()),
            {{"effect", "state"}, {"failureKind", "internal"}},
        };
        handle->append(tool_settlement_event(call.call_id, failed));
      }
    }
  } else if (!calls.empty() && final_turn) {
    for (const auto& call : calls) {
      const ToolSettlement rejected{
          call.name, "error", Json(), Json::array(), {},
          "当前回合不允许继续调用工具，该工具调用未执行",
          {{"failureKind", "aborted"}},
      };
      handle->append(tool_settlement_event(call.call_id, rejected));
    }
    calls.clear();
  }

  auto finish = declined ? "declined" : cancelled->load() ? "interrupted" : finish_reason;
  if (finish.empty()) finish = "stop";
  handle->append({
      {"type", "message.ended"},
      {"timestamp", now_ms()},
      {"messageID", message_id},
      {"finish", finish},
      {"usage", usage_json(usage)},
  });
  if (usage.input || usage.output || usage.cache_read) {
    // Message usage is folded into the accumulated session usage by the projector.
  }

  const auto state = handle->snapshot();
  const bool phase_stops =
      state.task && (json_string(*state.task, "phase") == "clarify" ||
                     json_string(*state.task, "phase") == "blocked");
  const bool normal_completion =
      finish == "stop" && calls.empty() && !trim(text_output).empty() && !declined &&
      !cancelled->load(std::memory_order_acquire) && !final_turn && !phase_stops;
  if (normal_completion && !state.session.todos.empty()) {
    Json todos = Json::array();
    bool changed = false;
    for (const auto& todo : state.session.todos) {
      changed = changed || todo.status != "completed";
      todos.push_back({{"content", todo.content}, {"status", "completed"}});
    }
    if (changed) {
      handle->append({
          {"type", "session.todos"},
          {"timestamp", now_ms()},
          {"reason", "run.completed"},
          {"todos", std::move(todos)},
      });
    }
  }
  const bool needs_continuation =
      !declined && !cancelled->load() && !final_turn && !calls.empty() && !phase_stops;
  logger.info("模型回合结束", {
      {"sessionID", handle->id()},
      {"messageID", message_id},
      {"finish", finish},
      {"toolCalls", calls.size()},
      {"needsContinuation", needs_continuation},
  });
  return {needs_continuation, step, false};
}

std::pair<int, std::vector<std::string>> Runner::promote_inputs(
    const std::shared_ptr<SessionHandle>& handle,
    const std::optional<std::string>& delivery) {
  if (!delivery) return {0, {}};
  auto inputs = pending_input_list(handle->snapshot());
  std::vector<Json> selected;
  for (const auto& input : inputs) {
    if (json_string(input, "delivery") == "steer") selected.push_back(input);
  }
  if (*delivery == "queue") {
    for (const auto& input : inputs) {
      if (json_string(input, "delivery") == "queue") {
        if (!selected.empty() && json_string(selected.front(), "delivery") == "queue") break;
        selected.insert(selected.begin(), input);
        break;
      }
    }
  }
  std::vector<std::string> texts;
  for (const auto& input : selected) {
    handle->append({
        {"type", "input.promoted"},
        {"timestamp", now_ms()},
        {"inputID", json_string(input, "inputID")},
        {"messageID", new_id("msg")},
    });
    const auto text = json_string(input, "text");
    texts.push_back(text.empty() ? "用户上传了一张图片" : text);
  }
  return {static_cast<int>(selected.size()), texts};
}

void Runner::ensure_task(
    const std::shared_ptr<SessionHandle>& handle,
    const std::vector<std::string>& inputs,
    const Agent& agent) {
  if (inputs.empty()) return;
  const auto state = handle->snapshot();
  if (!state.task || state.task->contains("outcome")) {
    handle->append({
        {"type", "task.updated"},
        {"timestamp", now_ms()},
        {"task", create_task_state(inputs.front(), now_ms(), agent.checkpoint_steps, agent.hard_steps)},
    });
    return;
  }
  auto task = *state.task;
  for (const auto& input : inputs) task = amend_task(task, input);
  handle->append({
      {"type", "task.updated"},
      {"timestamp", now_ms()},
      {"task", task},
  });
}

void Runner::update_task_budget(
    const std::shared_ptr<SessionHandle>& handle,
    int step,
    int total_steps,
    const Agent& agent,
    bool exhausted) {
  const auto state = handle->snapshot();
  if (!state.task || state.task->contains("outcome")) return;
  auto task = *state.task;
  auto budget = task["budget"];
  const bool changed =
      budget.value("usedSteps", 0) != step ||
      budget.value("totalSteps", 0) != total_steps ||
      budget.value("checkpointSteps", 0) != agent.checkpoint_steps ||
      budget.value("hardSteps", 0) != (agent.hard_steps > 0 ? agent.hard_steps : agent.checkpoint_steps) ||
      budget.value("exhausted", false) != exhausted;
  if (!changed) return;
  budget["softSteps"] = std::max(1, static_cast<int>(agent.checkpoint_steps * 0.7));
  budget["hardSteps"] = agent.hard_steps > 0 ? agent.hard_steps : agent.checkpoint_steps;
  budget["checkpointSteps"] = agent.checkpoint_steps;
  budget["usedSteps"] = step;
  budget["totalSteps"] = total_steps;
  budget["exhausted"] = exhausted;
  task["budget"] = budget;
  task["updatedAt"] = now_ms();
  handle->append({
      {"type", "task.updated"},
      {"timestamp", now_ms()},
      {"task", task},
  });
}

void Runner::finalize_task(
    const std::shared_ptr<SessionHandle>& handle,
    bool interrupted) {
  const auto state = handle->snapshot();
  if (!state.task || state.task->contains("outcome")) return;
  if (json_string(*state.task, "phase") == "clarify" && !interrupted) return;
  auto task = *state.task;
  std::string status = interrupted ? "cancelled" : "success";
  std::vector<std::string> remaining;
  if (!interrupted && json_string(task, "phase") == "blocked") {
    status = "blocked";
    remaining.push_back(task.value("lastObservation", "任务因执行错误而停止。"));
  } else if (!interrupted && task["budget"].value("exhausted", false)) {
    status = "partial";
    remaining.push_back("Agent 已达到步数上限，剩余工作未继续执行。");
  }
  const auto open = std::count_if(state.session.todos.begin(), state.session.todos.end(), [](const Todo& todo) {
    return todo.status != "completed";
  });
  if (open > 0) {
    if (status == "success") status = "partial";
    remaining.push_back("仍有 " + std::to_string(open) + " 个待办未完成。");
  }
  const auto summary = latest_assistant_text(state);
  handle->append({
      {"type", "task.updated"},
      {"timestamp", now_ms()},
      {"task", finish_task(
                   task,
                   status,
                   truncate_text(summary.empty() ? "本轮已结束，没有生成可总结的回复。" : summary, 800),
                   remaining,
                   now_ms())},
  });
  (void)handle;
}

void Runner::block_task(
    const std::shared_ptr<SessionHandle>& handle,
    const std::string& reason) {
  const auto state = handle->snapshot();
  if (!state.task || state.task->contains("outcome")) return;
  auto task = move_task_phase(*state.task, "blocked");
  task["lastObservation"] = truncate_text(single_line(reason), 300);
  task["updatedAt"] = now_ms();
  handle->append({
      {"type", "task.updated"},
      {"timestamp", now_ms()},
      {"task", task},
  });
}

void Runner::generate_title(
    const std::shared_ptr<SessionHandle>& handle,
    const ModelConfig& model,
    const std::shared_ptr<std::atomic<bool>>& cancelled) {
  const auto state = handle->snapshot();
  if (state.session.title != koda::kDefaultSessionTitle) return;
  const auto user = first_user_text(state);
  const auto assistant = first_assistant_text(state);
  if (user.empty() || assistant.empty()) return;
  auto llm = llm_factory_(model);
  LLMRequest request;
  request.model = model.model;
  request.system = {kTitlePrompt};
  request.messages = Json::array({
      {{"role", "user"},
       {"content",
        Json::array({{{"type", "text"},
                      {"text", "用户请求：\n" + truncate_text(user, 6000) + "\n\n助手回答：\n" +
                                   truncate_text(assistant, 6000)}}})}},
  });
  request.max_output_tokens = 64;
  request.session_id = handle->id() + "_title";
  request.cancellation = cancelled;
  std::string generated;
  Usage usage;
  try {
    llm->stream(request, [&](const LLMEvent& event) {
      if (event.type == "text.delta") generated += event.text;
      else if (event.type == "usage") usage = event.usage;
      return !cancelled->load(std::memory_order_acquire);
    });
  } catch (const std::exception&) {
    return;
  }
  if (cancelled->load(std::memory_order_acquire)) return;
  auto title = normalize_title(generated);
  if (title.empty()) title = normalize_title(user);
  if (title.empty()) return;
  Json event = {
      {"type", "session.updated"},
      {"timestamp", now_ms()},
      {"title", title},
  };
  if (usage.input || usage.output) {
    event["usage"] = usage_json(add_usage(state.session.usage, usage));
  }
  handle->append(std::move(event));
}

std::optional<bool> Runner::checkpoint(
    const std::shared_ptr<SessionHandle>& handle,
    const Agent& agent,
    int total_steps,
    const std::shared_ptr<std::atomic<bool>>& cancelled) {
  const auto questions_json = Json::array({{
      {"id", "continue"},
      {"header", "是否继续"},
      {"question", "当前步骤窗口为 " + std::to_string(agent.checkpoint_steps) + " 步。是否继续执行剩余工作？"},
      {"options",
       Json::array({
           {{"label", "继续执行（推荐）"}, {"description", "开启新的步骤窗口"}},
           {{"label", "停止并总结"}, {"description", "停止工具调用并生成当前进度总结"}},
       })},
  }});
  Json answers;
  try {
    answers = questions_.ask(
        handle, "checkpoint", "需要你的确认", std::nullopt, questions_json, cancelled);
  } catch (const OperationCancelledError&) {
    return std::nullopt;
  }
  std::string text = "继续执行（推荐）";
  bool stop = false;
  if (!answers.empty()) {
    const auto selected = answers[0].value("selected", Json::array());
    if (!selected.empty() && selected[0].is_string()) text = selected[0].get<std::string>();
    const auto custom = json_string(answers[0], "custom");
    if (!custom.empty()) text = custom;
    stop = json_bool(answers[0], "skipped", false) || text == "停止并总结";
  }
  const auto input_id = new_id("in");
  handle->append({
      {"type", "input.admitted"},
      {"timestamp", now_ms()},
      {"inputID", input_id},
      {"text", text},
      {"content", Json::array({{{"type", "text"}, {"text", text}}})},
      {"delivery", "steer"},
  });
  handle->append({
      {"type", "input.promoted"},
      {"timestamp", now_ms()},
      {"inputID", input_id},
      {"messageID", new_id("msg")},
  });
  const auto state = handle->snapshot();
  if (state.task && !state.task->contains("outcome")) {
    if (stop) {
      handle->append({
          {"type", "task.updated"},
          {"timestamp", now_ms()},
          {"task", finish_task(
                       *state.task,
                       "partial",
                       "用户在第 " + std::to_string(total_steps) + " 个模型步骤后选择停止。",
                       {"用户选择停止，剩余工作未继续执行。"},
                       now_ms())},
      });
    } else {
      handle->append({
          {"type", "task.updated"},
          {"timestamp", now_ms()},
          {"task", resume_task(*state.task)},
      });
    }
  }
  return !stop;
}

Runner::TurnRuntime Runner::resolve_runtime(const Session& session) {
  TurnRuntime runtime{
      model_configs_.require(session.model_config_id),
      prompt_profiles_.require(session.prompt_profile_id),
      nullptr,
      ToolRegistry([](std::string_view) { return std::string(); }),
  };
  if (session.reasoning_effort &&
      std::find(runtime.model.supported_reasoning_efforts.begin(),
                runtime.model.supported_reasoning_efforts.end(),
                *session.reasoning_effort) ==
          runtime.model.supported_reasoning_efforts.end()) {
    throw ValidationError("当前会话使用的思考强度不受模型配置支持");
  }
  runtime.llm = llm_factory_(runtime.model);
  runtime.tools = tool_factory_(runtime.model);
  return runtime;
}

bool Runner::has_pending_input(const ProjectedState& state, const std::string& delivery) const {
  for (const auto& [id, input] : state.pending_inputs) {
    (void)id;
    if (json_string(input, "delivery") == delivery) return true;
  }
  return false;
}

std::string Runner::latest_assistant_text(const ProjectedState& state) {
  for (auto iterator = state.messages.rbegin(); iterator != state.messages.rend(); ++iterator) {
    if (json_string(*iterator, "role") == "assistant") {
      const auto text = message_text(*iterator);
      if (!text.empty()) return text;
    }
  }
  return "";
}

std::string Runner::first_user_text(const ProjectedState& state) {
  for (const auto& message : state.messages) {
    if (json_string(message, "role") != "user") continue;
    for (const auto& part : message["content"]) {
      if (json_string(part, "type") == "text" && !json_string(part, "text").empty()) {
        return json_string(part, "text");
      }
    }
    if (!message["content"].empty()) return "用户上传了一张图片";
  }
  return "";
}

std::string Runner::first_assistant_text(const ProjectedState& state) {
  for (const auto& message : state.messages) {
    if (json_string(message, "role") == "assistant") {
      const auto text = message_text(message);
      if (!text.empty()) return text;
    }
  }
  return "";
}

std::string Runner::normalize_title(const std::string& value) {
  auto line = single_line(value);
  if (line.empty()) return "";
  if (starts_with(line, "标题：") || starts_with(line, "会话标题：")) {
    line = trim(line.substr(line.find(':') == std::string::npos ? std::string("标题：").size()
                                                               : line.find(':') + 1));
  }
  while (!line.empty() && (line.front() == '#' || line.front() == '"' || line.front() == '\'')) {
    line.erase(line.begin());
  }
  while (!line.empty() &&
         (line.back() == '"' || line.back() == '\'' || ends_with(line, "。") ||
          ends_with(line, "！") || ends_with(line, "？"))) {
    if (line.back() == '"' || line.back() == '\'') {
      line.pop_back();
    } else {
      for (const auto* suffix : {"。", "！", "？"}) {
        if (ends_with(line, suffix)) {
          line.resize(line.size() - std::string(suffix).size());
          break;
        }
      }
    }
  }
  if (line.size() > 30) {
    line = truncate_text(line, 29);
  }
  return line;
}

}  // namespace koda
