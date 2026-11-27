#include "runtime.h"

#include "../agent/agent.h"
#include "../common/errors.h"
#include "../common/log.h"

#include <algorithm>
#include <set>

namespace koda {
namespace {

auto logger = create_logger("session");

bool is_cache_event(const std::string& type) {
  return type == "session.created" || type == "session.updated" ||
         type == "session.todos" || type == "message.ended";
}

bool reasoning_supported(const ModelConfig& config, const std::string& effort) {
  return std::find(
             config.supported_reasoning_efforts.begin(),
             config.supported_reasoning_efforts.end(),
             effort) != config.supported_reasoning_efforts.end();
}

}  // namespace

const std::string kDefaultSessionTitle = "新会话";

SessionHandle::SessionHandle(ProjectedState state, EventStore& store, EventHub& hub)
    : state_(std::move(state)), store_(store), hub_(hub) {}

const std::string& SessionHandle::id() const {
  return state_.session.id;
}

ProjectedState SessionHandle::snapshot() const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return state_;
}

bool SessionHandle::has_pending_inputs() const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return !state_.pending_inputs.empty();
}

Json SessionHandle::append(Json event) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  event["sessionID"] = state_.session.id;
  if (!event.contains("timestamp")) event["timestamp"] = now_ms();
  auto stored = store_.append_event(state_.session.id, state_.last_seq + 1, event);
  apply_event(state_, stored);
  hub_.publish(stored);
  if (is_cache_event(json_string(stored, "type"))) {
    store_.write_session(state_.session);
  }
  return stored;
}

std::optional<PersistedContext> SessionHandle::read_context() const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return store_.read_context(state_.session.id);
}

void SessionHandle::save_context(const PersistedContext& context) const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  store_.write_context(state_.session.id, context);
}

SessionManager::SessionManager(
    EventStore& store,
    EventHub& hub,
    ModelConfigStore& model_configs,
    PromptProfileStore& prompt_profiles)
    : store_(store),
      hub_(hub),
      model_configs_(model_configs),
      prompt_profiles_(prompt_profiles) {}

std::vector<Session> SessionManager::list() const {
  return store_.list_sessions();
}

std::optional<Session> SessionManager::get(const std::string& id) const {
  return store_.read_session(id);
}

Session SessionManager::create(const SessionCreateInput& input) {
  const auto requested = trim(input.directory);
  const auto expanded = requested.empty() ? store_.paths().home : expand_home(requested);
  const auto directory = fs::absolute(expanded).lexically_normal();
  std::error_code error;
  if (requested.empty()) {
    fs::create_directories(directory, error);
    if (error) throw ValidationError("无法创建默认工作目录：" + error.message());
  } else if (!fs::is_directory(directory, error) || error) {
    throw ValidationError("工作目录不存在或不是目录");
  }
  ensure_directory(directory, 0700);

  ModelConfig model = input.model_config_id ? model_configs_.require(*input.model_config_id)
                                            : model_configs_.first();
  const auto prompt_profile_id =
      input.prompt_profile_id.value_or(builtin_prompt_profile_id());
  (void)prompt_profiles_.require(prompt_profile_id);
  if (input.reasoning_effort && !reasoning_supported(model, *input.reasoning_effort)) {
    throw ValidationError("当前模型配置不支持所选思考强度");
  }
  auto compaction_effort = input.compaction_reasoning_effort;
  if (compaction_effort && *compaction_effort == kDefaultCompactionReasoningEffort) {
    compaction_effort.reset();
  }
  if (compaction_effort && !reasoning_supported(model, *compaction_effort)) {
    throw ValidationError("当前模型配置不支持所选压缩思考强度");
  }
  const auto& agent = default_agent();
  const auto timestamp = now_ms();
  Session session{
      new_id("ses"),
      trim(input.title).empty() ? kDefaultSessionTitle : trim(input.title),
      directory.generic_string(),
      agent.id,
      model.id,
      prompt_profile_id,
      input.reasoning_effort,
      compaction_effort,
      model.model,
      timestamp,
      timestamp,
      std::nullopt,
      {},
      {},
  };

  auto handle = std::make_shared<SessionHandle>(
      create_projected_state(session), store_, hub_);
  {
    std::lock_guard<std::mutex> lock(handles_mutex_);
    handles_[session.id] = handle;
  }
  handle->append({
      {"type", "session.created"},
      {"timestamp", timestamp},
      {"session", session_json(session)},
  });
  logger.info("已创建会话", {
      {"sessionID", session.id},
      {"directory", session.directory},
      {"modelConfigID", model.id},
      {"promptProfileID", prompt_profile_id},
  });
  return handle->snapshot().session;
}

std::vector<Json> SessionManager::messages(const std::string& id) {
  return load(id)->snapshot().messages;
}

std::optional<Json> SessionManager::task(const std::string& id) {
  return load(id)->snapshot().task;
}

Json SessionManager::prompt(
    const std::string& id,
    const std::string& text,
    const Json& content,
    const std::string& delivery) {
  auto handle = load(id);
  const auto state = handle->snapshot();
  validate_configuration(state.session);
  const auto normalized = trim(text);
  if (delivery != "steer" && delivery != "queue") {
    throw ValidationError("输入投递方式不合法");
  }
  Json final_content = Json::array();
  if (!normalized.empty()) final_content.push_back({{"type", "text"}, {"text", normalized}});
  if (content.is_array()) {
    for (const auto& item : content) final_content.push_back(item);
  }
  if (final_content.empty()) throw ValidationError("输入内容不能为空");
  const auto input_id = new_id("in");
  handle->append({
      {"type", "input.admitted"},
      {"timestamp", now_ms()},
      {"inputID", input_id},
      {"text", normalized},
      {"content", final_content},
      {"delivery", delivery},
  });
  if (driver_ != nullptr) driver_->wake(id);
  return {{"inputID", input_id}};
}

void SessionManager::interrupt(const std::string& id) {
  if (driver_ != nullptr) driver_->interrupt(id);
}

Session SessionManager::pin(const std::string& id, bool pinned) {
  auto handle = load(id);
  handle->append({
      {"type", "session.updated"},
      {"timestamp", now_ms()},
      {"pinnedAt", pinned ? Json(now_ms()) : Json(nullptr)},
  });
  return handle->snapshot().session;
}

Session SessionManager::rename(const std::string& id, const std::string& title) {
  const auto normalized = trim(title);
  if (normalized.empty()) throw ValidationError("会话标题不能为空");
  auto handle = load(id);
  handle->append({
      {"type", "session.updated"},
      {"timestamp", now_ms()},
      {"title", normalized},
  });
  return handle->snapshot().session;
}

Session SessionManager::configure(
    const std::string& id,
    const SessionConfigurationInput& input) {
  if (is_running(id)) throw ConflictError("会话正在运行，暂不能更改运行配置");
  auto handle = load(id);
  const auto current = handle->snapshot().session;
  const auto model_id =
      input.model_config_id.value_or(current.model_config_id);
  const auto prompt_id =
      input.prompt_profile_id.value_or(current.prompt_profile_id);
  const auto model = model_configs_.require(model_id);
  (void)prompt_profiles_.require(prompt_id);
  std::optional<std::string> effort = current.reasoning_effort;
  if (input.clear_reasoning_effort) {
    effort.reset();
  } else if (input.reasoning_effort) {
    effort = input.reasoning_effort;
  }
  if (effort && !reasoning_supported(model, *effort)) {
    if (input.model_config_id && !input.reasoning_effort && !input.clear_reasoning_effort) {
      effort.reset();
    } else {
      throw ValidationError("当前模型配置不支持所选思考强度");
    }
  }
  if (model.supported_reasoning_efforts.empty()) effort.reset();

  std::optional<std::string> compaction_effort =
      current.compaction_reasoning_effort;
  if (input.clear_compaction_reasoning_effort ||
      (input.compaction_reasoning_effort &&
       *input.compaction_reasoning_effort == kDefaultCompactionReasoningEffort)) {
    compaction_effort.reset();
  } else if (input.compaction_reasoning_effort) {
    compaction_effort = input.compaction_reasoning_effort;
  }
  if (compaction_effort && !reasoning_supported(model, *compaction_effort)) {
    if (input.model_config_id && !input.compaction_reasoning_effort &&
        !input.clear_compaction_reasoning_effort) {
      compaction_effort.reset();
    } else {
      throw ValidationError("当前模型配置不支持所选压缩思考强度");
    }
  }
  if (model.supported_reasoning_efforts.empty()) compaction_effort.reset();

  handle->append({
      {"type", "session.updated"},
      {"timestamp", now_ms()},
      {"model", model.model},
      {"modelConfigID", model_id},
      {"promptProfileID", prompt_id},
      {"reasoningEffort", effort ? Json(*effort) : Json(nullptr)},
      {"compactionReasoningEffort",
       compaction_effort ? Json(*compaction_effort) : Json(nullptr)},
  });
  return handle->snapshot().session;
}

void SessionManager::remove(const std::string& id) {
  if (!get(id)) throw NotFoundError("会话不存在");
  if (is_running(id)) interrupt(id);
  store_.delete_session(id);
  std::lock_guard<std::mutex> lock(handles_mutex_);
  handles_.erase(id);
}

DeleteSessionsResult SessionManager::remove_many(const std::vector<std::string>& ids) {
  DeleteSessionsResult result;
  std::set<std::string> seen;
  for (const auto& id : ids) {
    if (!seen.insert(id).second) continue;
    try {
      remove(id);
      result.deleted.push_back(id);
    } catch (const std::exception& error) {
      result.failed.push_back({{"sessionID", id}, {"error", error.what()}});
    }
  }
  return result;
}

bool SessionManager::is_running(const std::string& id) const {
  return driver_ != nullptr && driver_->is_running(id);
}

std::shared_ptr<SessionHandle> SessionManager::handle(const std::string& id) {
  return load(id);
}

void SessionManager::set_run_driver(RunDriver* driver) {
  driver_ = driver;
}

void SessionManager::shutdown() {
  if (driver_ != nullptr) driver_->shutdown();
}

std::shared_ptr<SessionHandle> SessionManager::load(const std::string& id) {
  {
    std::lock_guard<std::mutex> lock(handles_mutex_);
    const auto iterator = handles_.find(id);
    if (iterator != handles_.end()) return iterator->second;
  }
  const auto session = store_.read_session(id);
  if (!session) throw NotFoundError("会话不存在");
  const auto events = store_.read_events(id);
  auto handle = std::make_shared<SessionHandle>(
      project_events(*session, events), store_, hub_);
  {
    std::lock_guard<std::mutex> lock(handles_mutex_);
    handles_[id] = handle;
  }
  recover_interrupted_run(handle);
  return handle;
}

void SessionManager::recover_interrupted_run(
    const std::shared_ptr<SessionHandle>& handle) {
  const auto state = handle->snapshot();
  const auto timestamp = now_ms();
  if (state.active_compaction_id) {
    handle->append({
        {"type", "compaction.failed"},
        {"timestamp", timestamp},
        {"compactionID", *state.active_compaction_id},
        {"reason", "error"},
        {"message", "进程重启，压缩任务已失效"},
    });
  }
  for (const auto& [id, request] : state.pending_permissions) {
    (void)request;
    handle->append({
        {"type", "permission.replied"},
        {"timestamp", timestamp},
        {"requestID", id},
        {"reply", "reject"},
        {"feedback", "进程重启，该审批请求已失效"},
    });
  }
  for (const auto& [id, request] : state.pending_questions) {
    (void)request;
    handle->append({
        {"type", "question.cancelled"},
        {"timestamp", timestamp},
        {"requestID", id},
        {"reason", "进程重启，该问题已失效"},
    });
  }

  for (const auto& message : state.messages) {
    if (json_string(message, "role") != "assistant") continue;
    if (message.contains("parts") && message["parts"].is_array()) {
      for (const auto& part : message["parts"]) {
        if (json_string(part, "type") != "tool") continue;
        if (json_string(part.value("state", Json::object()), "status") != "pending") continue;
        handle->append({
            {"type", "tool.settled"},
            {"timestamp", timestamp},
            {"callID", json_string(part, "callID")},
            {"status", "error"},
            {"error", "工具执行被进程重启打断，未产生结果"},
            {"metadata", {{"failureKind", "aborted"}}},
        });
      }
    }
    if (!message.contains("completedAt")) {
      handle->append({
          {"type", "message.ended"},
          {"timestamp", timestamp},
          {"messageID", json_string(message, "id")},
          {"finish", "interrupted"},
          {"error", "该消息未正常结束"},
      });
    }
  }
  if (state.running) {
    auto task = state.task;
    if (task && !task->contains("outcome")) {
      (*task)["phase"] = "blocked";
      (*task)["outcome"] = {
          {"status", "blocked"},
          {"summary", "进程在任务执行期间退出，任务未能正常完成。"},
          {"completed", Json::array()},
          {"remaining", {"重新发送任务或根据已有结果继续处理。"}},
          {"changedPaths", task->value("changedPaths", Json::array())},
          {"timestamp", timestamp},
      };
      handle->append({
          {"type", "task.updated"},
          {"timestamp", timestamp},
          {"task", *task},
      });
    }
    handle->append({{"type", "run.idle"}, {"timestamp", timestamp}});
  }
}

void SessionManager::validate_configuration(const Session& session) const {
  const auto model = model_configs_.require(session.model_config_id);
  (void)prompt_profiles_.require(session.prompt_profile_id);
  if (session.reasoning_effort) {
    if (!reasoning_supported(model, *session.reasoning_effort)) {
      throw ValidationError("当前会话使用的思考强度不受模型配置支持");
    }
  }
  if (session.compaction_reasoning_effort &&
      !reasoning_supported(model, *session.compaction_reasoning_effort)) {
    throw ValidationError("当前会话使用的压缩思考强度不受模型配置支持");
  }
}

}  // namespace koda
