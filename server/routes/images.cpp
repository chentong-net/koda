#include "images.h"

#include "http/http_response.h"

namespace koda_server {

void register_image_routes(httplib::Server& server, koda::Core& core) {
  server.Get("/api/images/platforms", [&core](const httplib::Request&, httplib::Response& response) {
    send_json(response, 200, success_json(core.images().platforms()));
  });

  server.Post("/api/images/prepare", [&core](const httplib::Request& request, httplib::Response& response) {
    const auto body = parse_json_body(request);
    const auto path = koda::json_string(body, "path");
    if (koda::trim(path).empty()) throw koda::ValidationError("图片路径不能为空");
    const auto platform = body.contains("platform") && body["platform"].is_string()
                              ? std::optional<std::string>(body["platform"].get<std::string>())
                              : std::nullopt;
    std::optional<koda::ModelConfig> model;
    const auto model_id = koda::json_string(body, "modelConfigID");
    if (!model_id.empty()) model = core.model_configs().require(model_id);
    send_json(response, 200, success_json(core.images().prepare(platform, path, model)));
  });
}

}  // namespace koda_server
