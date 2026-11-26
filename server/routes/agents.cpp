#include "core.h"

#include "http/http_response.h"

namespace koda_server {

void register_agent_routes(httplib::Server& server) {
  server.Get("/api/agents", [](const httplib::Request&, httplib::Response& response) {
    koda::Json agents = koda::Json::array();
    for (const auto& agent : koda::all_agents()) {
      agents.push_back({{"id", agent.id}, {"description", agent.description}});
    }
    send_json(response, 200, success_json(agents));
  });
}

}  // namespace koda_server
