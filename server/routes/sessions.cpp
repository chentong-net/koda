#include "sessions.h"

#include "http/http_response.h"
#include "http/sse.h"
#include "route_utils.h"

namespace koda_server {
namespace {

constexpr const char* kSessionPattern = R"(/api/sessions/([A-Za-z0-9_-]+))";
constexpr const char* kMessagesPattern = R"(/api/sessions/([A-Za-z0-9_-]+)/messages)";
constexpr const char* kTaskPattern = R"(/api/sessions/([A-Za-z0-9_-]+)/task)";
constexpr const char* kConfigurationPattern = R"(/api/sessions/([A-Za-z0-9_-]+)/configuration)";
constexpr const char* kPromptsPattern = R"(/api/sessions/([A-Za-z0-9_-]+)/prompts)";
constexpr const char* kRunPattern = R"(/api/sessions/([A-Za-z0-9_-]+)/run)";
constexpr const char* kEventsPattern = R"(/api/sessions/([A-Za-z0-9_-]+)/events)";
constexpr const char* kPermissionPattern = R"(/api/sessions/([A-Za-z0-9_-]+)/permissions)";
constexpr const char* kPermissionReplyPattern =
    R"(/api/sessions/([A-Za-z0-9_-]+)/permissions/([A-Za-z0-9_-]+))";
constexpr const char* kQuestionPattern = R"(/api/sessions/([A-Za-z0-9_-]+)/questions)";
constexpr const char* kQuestionReplyPattern =
    R"(/api/sessions/([A-Za-z0-9_-]+)/questions/([A-Za-z0-9_-]+))";

std::optional<std::string> optional_string(const koda::Json& body, const std::string& key) {
  if (!body.contains(key) || body[key].is_null()) return std::nullopt;
  if (!body[key].is_string()) throw koda::ValidationError(key + " 必须是字符串");
  return body[key].get<std::string>();
}

}  // namespace

void register_session_routes(httplib::Server& server, koda::Core& core) {
  server.Get("/api/sessions", [&core](const httplib::Request&, httplib::Response& response) {
    koda::Json items = koda::Json::array();
    for (const auto& session : core.sessions().list()) {
      items.push_back(koda::session_json(session));
    }
    send_json(response, 200, success_json(items));
  });

  server.Post("/api/sessions", [&core](const httplib::Request& request, httplib::Response& response) {
    const auto body = parse_json_body(request);
    koda::SessionCreateInput input;
    input.directory = koda::json_string(body, "directory");
    input.title = koda::json_string(body, "title");
    input.model_config_id = optional_string(body, "modelConfigID");
    input.prompt_profile_id = optional_string(body, "promptProfileID");
    input.reasoning_effort = optional_string(body, "reasoningEffort");
    input.compaction_reasoning_effort =
        optional_string(body, "compactionReasoningEffort");
    const auto session = core.sessions().create(input);
    send_json(response, 201, success_json(koda::session_json(session)));
  });

  server.Delete("/api/sessions", [&core](const httplib::Request& request, httplib::Response& response) {
    const auto body = parse_json_body(request);
    if (!body.contains("sessionIDs") || !body["sessionIDs"].is_array() ||
        body["sessionIDs"].empty()) {
      throw koda::ValidationError("sessionIDs 必须是非空数组");
    }
    std::vector<std::string> ids;
    for (const auto& id : body["sessionIDs"]) {
      if (!id.is_string()) throw koda::ValidationError("sessionIDs 必须由字符串组成");
      ids.push_back(id.get<std::string>());
    }
    const auto result = core.sessions().remove_many(ids);
    send_json(response, 200, success_json({
                                 {"deleted", result.deleted},
                                 {"failed", result.failed},
                             }));
  });

  server.Get(kSessionPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session = require_session(core, decoded_match(request.matches, 1));
    send_json(response, 200, success_json(koda::session_json(session)));
  });

  server.Patch(kSessionPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session_id = decoded_match(request.matches, 1);
    require_session(core, session_id);
    const auto body = parse_json_body(request);
    if (body.contains("title")) {
      (void)core.sessions().rename(session_id, koda::json_string(body, "title"));
    }
    if (body.contains("pinned")) {
      if (!body["pinned"].is_boolean()) throw koda::ValidationError("pinned 必须是布尔值");
      (void)core.sessions().pin(session_id, body["pinned"].get<bool>());
    }
    const auto session = require_session(core, session_id);
    send_json(response, 200, success_json(koda::session_json(session)));
  });

  server.Delete(kSessionPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session_id = decoded_match(request.matches, 1);
    require_session(core, session_id);
    core.sessions().remove(session_id);
    send_json(response, 200, success_json());
  });

  server.Get(kMessagesPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session_id = decoded_match(request.matches, 1);
    require_session(core, session_id);
    send_json(response, 200, success_json(core.sessions().messages(session_id)));
  });

  server.Get(kTaskPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session_id = decoded_match(request.matches, 1);
    require_session(core, session_id);
    const auto task = core.sessions().task(session_id);
    send_json(response, 200, success_json({{"task", task ? *task : koda::Json(nullptr)}}));
  });

  server.Patch(kConfigurationPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session_id = decoded_match(request.matches, 1);
    require_session(core, session_id);
    const auto body = parse_json_body(request);
    koda::SessionConfigurationInput input;
    input.model_config_id = optional_string(body, "modelConfigID");
    input.prompt_profile_id = optional_string(body, "promptProfileID");
    if (body.contains("reasoningEffort")) {
      if (body["reasoningEffort"].is_null()) input.clear_reasoning_effort = true;
      else if (body["reasoningEffort"].is_string()) {
        input.reasoning_effort = body["reasoningEffort"].get<std::string>();
      } else {
        throw koda::ValidationError("reasoningEffort 必须是字符串或 null");
      }
    }
    if (body.contains("compactionReasoningEffort")) {
      if (body["compactionReasoningEffort"].is_null()) {
        input.clear_compaction_reasoning_effort = true;
      } else if (body["compactionReasoningEffort"].is_string()) {
        input.compaction_reasoning_effort =
            body["compactionReasoningEffort"].get<std::string>();
      } else {
        throw koda::ValidationError(
            "compactionReasoningEffort 必须是字符串或 null");
      }
    }
    const auto session = core.sessions().configure(session_id, input);
    send_json(response, 200, success_json(koda::session_json(session)));
  });

  server.Post(kPromptsPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session_id = decoded_match(request.matches, 1);
    require_session(core, session_id);
    const auto body = parse_json_body(request);
    koda::Json content = koda::Json::array();
    if (body.contains("content")) {
      if (!body["content"].is_array()) throw koda::ValidationError("content 必须是数组");
      content = body["content"];
    }
    const auto result = core.sessions().prompt(
        session_id,
        koda::json_string(body, "text"),
        content,
        koda::json_string(body, "delivery", "steer"));
    send_json(response, 202, success_json({{"inputID", result["inputID"]}, {"status", "accepted"}}));
  });

  server.Delete(kRunPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session_id = decoded_match(request.matches, 1);
    require_session(core, session_id);
    core.sessions().interrupt(session_id);
    send_json(response, 200, success_json());
  });

  server.Get(kEventsPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session_id = decoded_match(request.matches, 1);
    require_session(core, session_id);
    std::int64_t after = 0;
    const auto value = request.get_param_value("after");
    if (!value.empty()) {
      try {
        after = std::stoll(value);
      } catch (const std::exception&) {
        throw koda::ValidationError("after 必须是非负整数");
      }
      if (after < 0) throw koda::ValidationError("after 必须是非负整数");
    }
    stream_session_events(core, session_id, after, response);
  });

  server.Get(kPermissionPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session_id = decoded_match(request.matches, 1);
    require_session(core, session_id);
    const auto handle = core.sessions().handle(session_id);
    send_json(response, 200, success_json(core.permissions().pending(handle)));
  });

  server.Patch(kPermissionReplyPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session_id = decoded_match(request.matches, 1);
    require_session(core, session_id);
    const auto handle = core.sessions().handle(session_id);
    const auto body = parse_json_body(request);
    core.permissions().reply(
        handle,
        decoded_match(request.matches, 2),
        koda::json_string(body, "reply"),
        optional_string(body, "feedback"));
    send_json(response, 200, success_json());
  });

  server.Get(kQuestionPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session_id = decoded_match(request.matches, 1);
    require_session(core, session_id);
    const auto handle = core.sessions().handle(session_id);
    send_json(response, 200, success_json(core.questions().pending(handle)));
  });

  server.Patch(kQuestionReplyPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto session_id = decoded_match(request.matches, 1);
    require_session(core, session_id);
    const auto handle = core.sessions().handle(session_id);
    const auto body = parse_json_body(request);
    if (!body.contains("answers") || !body["answers"].is_array()) {
      throw koda::ValidationError("answers 必须是数组");
    }
    core.questions().reply(
        handle,
        decoded_match(request.matches, 2),
        body["answers"]);
    send_json(response, 200, success_json());
  });
}

}  // namespace koda_server
