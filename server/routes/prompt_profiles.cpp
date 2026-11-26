#include "prompt_profiles.h"

#include "http/http_response.h"
#include "route_utils.h"

namespace koda_server {
namespace {

constexpr const char* kPromptPattern = R"(/api/prompt-profiles/([A-Za-z0-9_-]+))";

koda::PromptProfileDraft parse_prompt(const koda::Json& body) {
  koda::PromptProfileDraft draft;
  draft.name = koda::json_string(body, "name");
  if (body.contains("description") && body["description"].is_string()) {
    draft.description = body["description"].get<std::string>();
  }
  draft.system_prompt = koda::json_string(body, "systemPrompt");
  draft.compaction_system_prompt = koda::json_string(body, "compactionSystemPrompt");
  if (!body.contains("compactionHeadings") || !body["compactionHeadings"].is_array()) {
    throw koda::ValidationError("compactionHeadings 必须是数组");
  }
  for (const auto& heading : body["compactionHeadings"]) {
    if (!heading.is_string()) throw koda::ValidationError("摘要标题必须是字符串");
    draft.compaction_headings.push_back(heading.get<std::string>());
  }
  return draft;
}

}  // namespace

void register_prompt_profile_routes(httplib::Server& server, koda::Core& core) {
  server.Get("/api/prompt-profiles", [&core](const httplib::Request&, httplib::Response& response) {
    koda::Json profiles = koda::Json::array();
    for (const auto& profile : core.prompt_profiles().list()) {
      profiles.push_back(koda::PromptProfileStore::summary(profile));
    }
    send_json(response, 200, success_json(profiles));
  });

  server.Post("/api/prompt-profiles", [&core](const httplib::Request& request, httplib::Response& response) {
    const auto profile = core.prompt_profiles().create(parse_prompt(parse_json_body(request)));
    send_json(response, 201, success_json(koda::PromptProfileStore::detail(profile)));
  });

  server.Get(kPromptPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto profile = core.prompt_profiles().require(decoded_match(request.matches, 1));
    send_json(response, 200, success_json(koda::PromptProfileStore::detail(profile)));
  });

  server.Patch(kPromptPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    const auto profile = core.prompt_profiles().update(
        decoded_match(request.matches, 1),
        parse_prompt(parse_json_body(request)));
    send_json(response, 200, success_json(koda::PromptProfileStore::detail(profile)));
  });

  server.Delete(kPromptPattern, [&core](const httplib::Request& request, httplib::Response& response) {
    core.prompt_profiles().remove(decoded_match(request.matches, 1));
    send_json(response, 200, success_json());
  });
}

}  // namespace koda_server
