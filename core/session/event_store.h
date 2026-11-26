#pragma once

#include "../config/paths.h"
#include "types.h"

#include <cstdint>
#include <optional>

namespace koda {

struct PersistedContext {
  std::int64_t epoch = 0;
  std::string baseline;
  Json last_seen = Json::object();
  std::int64_t baseline_seq = 0;
};

class EventStore {
 public:
  explicit EventStore(AppPaths paths);

  void initialize();
  std::vector<Session> list_sessions() const;
  std::optional<Session> read_session(const std::string& session_id) const;
  void write_session(const Session& session) const;
  void delete_session(const std::string& session_id) const;

  Json append_event(
      const std::string& session_id,
      std::int64_t seq,
      const Json& event) const;
  std::vector<Json> read_events(
      const std::string& session_id,
      std::int64_t after = 0) const;

  std::optional<PersistedContext> read_context(const std::string& session_id) const;
  void write_context(const std::string& session_id, const PersistedContext& context) const;

  std::string save_tool_output(std::string_view content) const;
  void cleanup_tool_output(std::int64_t maximum_age_ms) const;

  const AppPaths& paths() const;

 private:
  Session rebuild_session(const std::string& session_id, const std::vector<Json>& events) const;
  fs::path session_directory_or_throw(const std::string& session_id) const;

  AppPaths paths_;
};

}  // namespace koda
