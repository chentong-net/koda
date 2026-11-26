#include "workspaces.h"

#include "http/http_response.h"
#include "route_utils.h"

namespace koda_server {
namespace {

constexpr const char* kWorkspacePattern = R"(/api/workspaces/([A-Za-z0-9_-]+))";

}  // namespace

void register_workspace_routes(httplib::Server& server, koda::Core& core) {
  server.Get("/api/workspaces", [&core](const httplib::Request&, httplib::Response& response) {
    koda::Json items = koda::Json::array();
    for (const auto& workspace : core.workspaces().list()) {
      items.push_back(koda::workspace_json(workspace));
    }
    send_json(response, 200, success_json(items));
  });

  server.Post("/api/workspaces", [&core](const httplib::Request& request, httplib::Response& response) {
    const auto body = parse_json_body(request);
    const auto workspace = core.workspaces().add(koda::json_string(body, "directory"));
    send_json(response, 201, success_json(koda::workspace_json(workspace)));
  });

  server.Get(kWorkspacePattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto workspace = core.workspaces().get(decoded_match(request.matches, 1));
    if (!workspace) throw koda::NotFoundError("工作区不存在");
    send_json(response, 200, success_json(koda::workspace_json(*workspace)));
  });

  server.Patch(kWorkspacePattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto body = parse_json_body(request);
    const auto id = decoded_match(request.matches, 1);
    if (body.contains("name")) {
      (void)core.workspaces().rename(id, koda::json_string(body, "name"));
    }
    if (body.contains("pinned")) {
      if (!body["pinned"].is_boolean()) throw koda::ValidationError("pinned 必须是布尔值");
      (void)core.workspaces().pin(id, body["pinned"].get<bool>());
    }
    const auto workspace = core.workspaces().get(id);
    if (!workspace) throw koda::NotFoundError("工作区不存在");
    send_json(response, 200, success_json(koda::workspace_json(*workspace)));
  });

  server.Delete(kWorkspacePattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto deleted = core.workspaces().remove(decoded_match(request.matches, 1));
    send_json(response, 200, success_json({{"deletedSessions", deleted}}));
  });

}

}  // namespace koda_server
