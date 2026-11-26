#include "sse.h"

#include "common/log.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>

namespace koda_server {
namespace {

struct SseState {
  explicit SseState(std::int64_t after_seq) : last_seq(after_seq) {}

  std::mutex mutex;
  std::condition_variable condition;
  std::deque<std::string> frames;
  std::vector<koda::Json> replay_buffer;
  bool replaying = true;
  bool closed = false;
  std::int64_t last_seq = 0;
  std::chrono::steady_clock::time_point last_write = std::chrono::steady_clock::now();
};

std::string frame(const koda::Json& event) {
  return "event: " + koda::json_string(event, "type") + "\ndata: " + event.dump() + "\n\n";
}

void enqueue_locked(
    const std::shared_ptr<SseState>& state,
    const koda::Json& event) {
  if (event.contains("seq") && event["seq"].is_number()) {
    const auto sequence = event["seq"].get<std::int64_t>();
    if (sequence <= state->last_seq) return;
    state->last_seq = sequence;
  }
  state->frames.push_back(frame(event));
}

}  // namespace

void stream_session_events(
    koda::Core& core,
    const std::string& session_id,
    std::int64_t after,
    httplib::Response& response) {
  auto state = std::make_shared<SseState>(after);
  state->frames.push_back(": connected\n\n");
  const auto subscription = core.event_hub().subscribe(
      session_id,
      [state](const koda::Json& event) {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->closed) return;
        if (state->replaying) {
          state->replay_buffer.push_back(event);
        } else {
          enqueue_locked(state, event);
        }
        state->condition.notify_all();
      });

  try {
    const auto history = core.event_store().read_events(session_id, after);
    std::map<std::int64_t, koda::Json> durable;
    std::vector<koda::Json> live;
    for (const auto& event : history) {
      if (event.contains("seq")) durable[event["seq"].get<std::int64_t>()] = event;
    }
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      for (const auto& event : state->replay_buffer) {
        if (event.contains("seq")) {
          durable[event["seq"].get<std::int64_t>()] = event;
        } else {
          live.push_back(event);
        }
      }
      state->replay_buffer.clear();
      for (const auto& [sequence, event] : durable) {
        (void)sequence;
        enqueue_locked(state, event);
      }
      for (const auto& event : live) enqueue_locked(state, event);
      state->replaying = false;
    }
  } catch (const std::exception& error) {
    koda::create_logger("server.sse").warn("无法补发历史事件", {
        {"sessionID", session_id},
        {"error", error.what()},
    });
    std::lock_guard<std::mutex> lock(state->mutex);
    state->replaying = false;
    state->closed = true;
    core.event_hub().unsubscribe(session_id, subscription);
    response.status = 500;
    response.set_content(
        koda::Json{{"code", -1}, {"message", "无法建立事件流"}}.dump(),
        "application/json; charset=utf-8");
    return;
  }

  response.set_header("Cache-Control", "no-cache, no-transform");
  response.set_header("X-Accel-Buffering", "no");
  response.set_chunked_content_provider(
      "text/event-stream; charset=utf-8",
      [state](std::size_t, httplib::DataSink& sink) {
        std::unique_lock<std::mutex> lock(state->mutex);
        state->condition.wait_for(lock, std::chrono::seconds(15), [&] {
          return state->closed || !state->frames.empty();
        });
        if (state->closed) return false;

        if (state->frames.empty()) {
          const auto now = std::chrono::steady_clock::now();
          if (now - state->last_write >= std::chrono::seconds(15)) {
            const auto ping = ": ping " + std::to_string(koda::now_ms()) + "\n\n";
            state->last_write = now;
            lock.unlock();
            return sink.write(ping.data(), ping.size());
          }
          return true;
        }

        std::deque<std::string> frames;
        frames.swap(state->frames);
        state->last_write = std::chrono::steady_clock::now();
        lock.unlock();
        for (const auto& value : frames) {
          if (!sink.write(value.data(), value.size())) {
            std::lock_guard<std::mutex> close_lock(state->mutex);
            state->closed = true;
            return false;
          }
        }
        return true;
      },
      [state, subscription, &core, session_id](bool) {
        {
          std::lock_guard<std::mutex> lock(state->mutex);
          state->closed = true;
          state->condition.notify_all();
        }
        core.event_hub().unsubscribe(session_id, subscription);
      });
}

}  // namespace koda_server
