#include "event_store.h"

#include "../common/errors.h"
#include "../common/log.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <sstream>

namespace koda {
namespace {

auto logger = create_logger("session.store");

void append_all(int descriptor, std::string_view data, const fs::path& file) {
  std::size_t offset = 0;
  while (offset < data.size()) {
    const auto written = ::write(descriptor, data.data() + offset, data.size() - offset);
    if (written < 0) {
      throw std::runtime_error("写入事件日志失败：" + file.generic_string() + "：" + std::strerror(errno));
    }
    offset += static_cast<std::size_t>(written);
  }
}

void apply_session_update(Session& session, const Json& event) {
  if (event.contains("title") && event["title"].is_string()) {
    session.title = event["title"].get<std::string>();
  }
  if (event.contains("model") && event["model"].is_string()) {
    session.model = event["model"].get<std::string>();
  }
  if (event.contains("modelConfigID") && event["modelConfigID"].is_string()) {
    session.model_config_id = event["modelConfigID"].get<std::string>();
  }
  if (event.contains("promptProfileID") && event["promptProfileID"].is_string()) {
    session.prompt_profile_id = event["promptProfileID"].get<std::string>();
  }
  if (event.contains("reasoningEffort")) {
    if (event["reasoningEffort"].is_null()) {
      session.reasoning_effort.reset();
    } else if (event["reasoningEffort"].is_string()) {
      session.reasoning_effort = event["reasoningEffort"].get<std::string>();
    }
  }
  if (event.contains("compactionReasoningEffort")) {
    if (event["compactionReasoningEffort"].is_null()) {
      session.compaction_reasoning_effort.reset();
    } else if (event["compactionReasoningEffort"].is_string()) {
      const auto effort = event["compactionReasoningEffort"].get<std::string>();
      if (effort == kDefaultCompactionReasoningEffort) {
        session.compaction_reasoning_effort.reset();
      } else {
        session.compaction_reasoning_effort = effort;
      }
    }
  }
  if (event.contains("usage")) session.usage = usage_from_json(event["usage"]);
  if (event.contains("pinnedAt")) {
    if (event["pinnedAt"].is_null()) {
      session.pinned_at.reset();
    } else if (event["pinnedAt"].is_number()) {
      session.pinned_at = event["pinnedAt"].get<std::int64_t>();
    }
  }
  if (event.contains("timestamp") && event["timestamp"].is_number()) {
    session.updated_at = event["timestamp"].get<std::int64_t>();
  }
}

bool compare_sessions(const Session& left, const Session& right) {
  if (left.pinned_at || right.pinned_at) {
    if (!left.pinned_at) return false;
    if (!right.pinned_at) return true;
    if (*left.pinned_at != *right.pinned_at) return *left.pinned_at > *right.pinned_at;
  }
  return left.updated_at > right.updated_at;
}

}  // namespace

EventStore::EventStore(AppPaths paths) : paths_(std::move(paths)) {}

void EventStore::initialize() {
  ensure_directory(paths_.state, 0700);
  ensure_directory(paths_.config, 0700);
  ensure_directory(paths_.sessions, 0700);
  ensure_directory(paths_.tool_output, 0700);
  ensure_directory(paths_.prompt, 0700);
  ensure_directory(paths_.compaction, 0700);
  ensure_directory(paths_.home, 0700);
}

std::vector<Session> EventStore::list_sessions() const {
  std::vector<Session> result;
  std::error_code error;
  for (const auto& entry : fs::directory_iterator(paths_.sessions, error)) {
    if (error || !entry.is_directory()) continue;
    try {
      const auto session = read_session(entry.path().filename().string());
      if (session) result.push_back(*session);
    } catch (const std::exception& exception) {
      logger.warn("跳过无法恢复的会话", {
          {"sessionID", entry.path().filename().string()},
          {"error", exception.what()},
      });
    }
  }
  std::sort(result.begin(), result.end(), compare_sessions);
  return result;
}

std::optional<Session> EventStore::read_session(const std::string& session_id) const {
  std::error_code error;
  const auto directory = paths_.session_directory(session_id);
  if (!fs::is_directory(directory, error) || error) return std::nullopt;
  const auto file = directory / "session.json";
  if (fs::is_regular_file(file, error) && !error) {
    try {
      return session_from_json(Json::parse(read_text_file(file)));
    } catch (const std::exception& exception) {
      logger.warn("会话缓存无效，正在从事件日志恢复", {
          {"sessionID", session_id},
          {"error", exception.what()},
      });
    }
  }
  const auto events = read_events(session_id);
  if (events.empty()) return std::nullopt;
  auto session = rebuild_session(session_id, events);
  write_session(session);
  return session;
}

void EventStore::write_session(const Session& session) const {
  const auto directory = session_directory_or_throw(session.id);
  ensure_directory(directory, 0700);
  write_text_atomic(directory / "session.json", session_json(session).dump(2) + "\n", 0600);
}

void EventStore::delete_session(const std::string& session_id) const {
  const auto directory = session_directory_or_throw(session_id);
  std::error_code error;
  fs::remove_all(directory, error);
  if (error) throw std::runtime_error("删除会话失败：" + error.message());
}

Json EventStore::append_event(
    const std::string& session_id,
    std::int64_t seq,
    const Json& event) const {
  const auto directory = session_directory_or_throw(session_id);
  ensure_directory(directory, 0700);
  const auto file = directory / "events.jsonl";
  Json stored = event;
  stored["seq"] = seq;
  const auto line = stored.dump() + "\n";
  const int descriptor = ::open(file.c_str(), O_RDWR | O_CREAT | O_APPEND, 0600);
  if (descriptor < 0) {
    throw std::runtime_error("无法打开事件日志：" + file.generic_string());
  }
  try {
    struct stat metadata {};
    if (::fstat(descriptor, &metadata) != 0) {
      throw std::runtime_error("读取事件日志状态失败：" + file.generic_string());
    }
    if (metadata.st_size > 0) {
      char last = '\0';
      const auto read_size =
          ::pread(descriptor, &last, 1, metadata.st_size - 1);
      if (read_size != 1) {
        throw std::runtime_error("读取事件日志尾行失败：" + file.generic_string());
      }
      if (last != '\n') {
        append_all(descriptor, "\n", file);
        logger.warn("事件日志尾行不完整，已隔离", {
            {"file", file.generic_string()},
        });
      }
    }
    append_all(descriptor, line, file);
    if (::fsync(descriptor) != 0) {
      throw std::runtime_error("同步事件日志失败：" + file.generic_string());
    }
    ::close(descriptor);
  } catch (...) {
    ::close(descriptor);
    throw;
  }
  return stored;
}

std::vector<Json> EventStore::read_events(
    const std::string& session_id,
    std::int64_t after) const {
  const auto file = paths_.session_directory(session_id) / "events.jsonl";
  std::ifstream stream(file);
  if (!stream) return {};
  std::vector<Json> events;
  std::string line;
  while (std::getline(stream, line)) {
    if (trim(line).empty()) continue;
    try {
      auto event = Json::parse(line);
      const auto seq = event.value("seq", std::int64_t{0});
      if (seq > after) events.push_back(std::move(event));
    } catch (const std::exception&) {
      // A truncated final line is ignored; complete prior events remain usable.
    }
  }
  return events;
}

std::optional<PersistedContext> EventStore::read_context(const std::string& session_id) const {
  const auto file = paths_.session_directory(session_id) / "context.json";
  std::error_code error;
  if (!fs::is_regular_file(file, error) || error) return std::nullopt;
  try {
    const auto value = Json::parse(read_text_file(file));
    PersistedContext context;
    context.epoch = value.value("epoch", std::int64_t{0});
    context.baseline = json_string(value, "baseline");
    context.baseline_seq = value.value("baselineSeq", std::int64_t{0});
    if (value.contains("lastSeen") && value["lastSeen"].is_object()) context.last_seen = value["lastSeen"];
    if (context.epoch <= 0 || context.baseline.empty()) return std::nullopt;
    return context;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

void EventStore::write_context(
    const std::string& session_id,
    const PersistedContext& context) const {
  const auto directory = session_directory_or_throw(session_id);
  ensure_directory(directory, 0700);
  const Json value = {
      {"epoch", context.epoch},
      {"baseline", context.baseline},
      {"lastSeen", context.last_seen},
      {"baselineSeq", context.baseline_seq},
  };
  write_text_atomic(directory / "context.json", value.dump(2) + "\n", 0600);
}

std::string EventStore::save_tool_output(std::string_view content) const {
  ensure_directory(paths_.tool_output, 0700);
  const auto file = paths_.tool_output /
                    ("tool_" + std::to_string(now_ms()) + "_" + random_hex(6) + ".txt");
  write_text_atomic(file, content, 0600);
  return file.generic_string();
}

void EventStore::cleanup_tool_output(std::int64_t maximum_age_ms) const {
  std::error_code error;
  const auto cutoff = fs::file_time_type::clock::now() -
                      std::chrono::milliseconds(maximum_age_ms);
  for (const auto& entry : fs::directory_iterator(paths_.tool_output, error)) {
    if (error || !entry.is_regular_file()) continue;
    const auto modified = fs::last_write_time(entry.path(), error);
    if (!error && modified < cutoff) fs::remove(entry.path(), error);
  }
}

const AppPaths& EventStore::paths() const {
  return paths_;
}

Session EventStore::rebuild_session(
    const std::string& session_id,
    const std::vector<Json>& events) const {
  Session session;
  bool found = false;
  for (const auto& event : events) {
    const auto type = json_string(event, "type");
    if (type == "session.created" && event.contains("session")) {
      session = session_from_json(event["session"]);
      found = true;
    } else if (found && type == "session.updated") {
      apply_session_update(session, event);
    } else if (found && type == "session.todos" && event.contains("todos")) {
      session.todos.clear();
      for (const auto& item : event["todos"]) session.todos.push_back(todo_from_json(item));
      session.updated_at = event.value("timestamp", session.updated_at);
    }
  }
  if (!found || session.id != session_id) {
    throw std::runtime_error("会话事件日志缺少有效创建事件");
  }
  return session;
}

fs::path EventStore::session_directory_or_throw(const std::string& session_id) const {
  return paths_.session_directory(session_id);
}

}  // namespace koda
