#pragma once

#include "../agent/prompt_profile.h"
#include "../config/model_config.h"
#include "../events/event_hub.h"
#include "event_store.h"
#include "projector.h"

#include <functional>
#include <memory>
#include <mutex>

namespace koda {

class SessionHandle {
 public:
  SessionHandle(
      ProjectedState state,
      EventStore& store,
      EventHub& hub);

  const std::string& id() const;
  ProjectedState snapshot() const;
  bool has_pending_inputs() const;
  Json append(Json event);
  std::optional<PersistedContext> read_context() const;
  void save_context(const PersistedContext& context) const;

 private:
  mutable std::recursive_mutex mutex_;
  ProjectedState state_;
  EventStore& store_;
  EventHub& hub_;
};

struct DeleteSessionsResult {
  std::vector<std::string> deleted;
  Json failed = Json::array();
};

struct SessionCreateInput {
  std::string directory;
  std::string title;
  std::optional<std::string> model_config_id;
  std::optional<std::string> prompt_profile_id;
  std::optional<std::string> reasoning_effort;
  std::optional<std::string> compaction_reasoning_effort;
};

struct SessionConfigurationInput {
  std::optional<std::string> model_config_id;
  std::optional<std::string> prompt_profile_id;
  std::optional<std::string> reasoning_effort;
  bool clear_reasoning_effort = false;
  std::optional<std::string> compaction_reasoning_effort;
  bool clear_compaction_reasoning_effort = false;
};

class RunDriver {
 public:
  virtual ~RunDriver() = default;
  virtual void wake(const std::string& session_id) = 0;
  virtual void interrupt(const std::string& session_id) = 0;
  virtual bool is_running(const std::string& session_id) const = 0;
  virtual void shutdown() = 0;
};

class SessionManager {
 public:
  SessionManager(
      EventStore& store,
      EventHub& hub,
      ModelConfigStore& model_configs,
      PromptProfileStore& prompt_profiles);

  std::vector<Session> list() const;
  std::optional<Session> get(const std::string& id) const;
  Session create(const SessionCreateInput& input);
  std::vector<Json> messages(const std::string& id);
  std::optional<Json> task(const std::string& id);
  Json prompt(
      const std::string& id,
      const std::string& text,
      const Json& content,
      const std::string& delivery);
  void interrupt(const std::string& id);
  Session pin(const std::string& id, bool pinned);
  Session rename(const std::string& id, const std::string& title);
  Session configure(const std::string& id, const SessionConfigurationInput& input);
  void remove(const std::string& id);
  DeleteSessionsResult remove_many(const std::vector<std::string>& ids);
  bool is_running(const std::string& id) const;
  std::shared_ptr<SessionHandle> handle(const std::string& id);
  void set_run_driver(RunDriver* driver);
  void shutdown();

 private:
  std::shared_ptr<SessionHandle> load(const std::string& id);
  void recover_interrupted_run(const std::shared_ptr<SessionHandle>& handle);
  void validate_configuration(const Session& session) const;

  mutable std::mutex handles_mutex_;
  std::map<std::string, std::shared_ptr<SessionHandle>> handles_;
  EventStore& store_;
  EventHub& hub_;
  ModelConfigStore& model_configs_;
  PromptProfileStore& prompt_profiles_;
  RunDriver* driver_ = nullptr;
};

extern const std::string kDefaultSessionTitle;

}  // namespace koda
