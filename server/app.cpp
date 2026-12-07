#include "app.h"

#include "http/http_response.h"
#include "routes/agents.h"
#include "routes/images.h"
#include "routes/model_configs.h"
#include "routes/prompt_profiles.h"
#include "routes/sessions.h"
#include "routes/workspaces.h"

#include <exception>

namespace koda_server {

KodaServer::KodaServer(koda::Core& core, ServerConfig config)
    : core_(core), config_(std::move(config)), logger_(koda::create_logger("server")) {
  configure_http();
  register_routes();
}

void KodaServer::config_tool(std::unique_ptr<koda::Tool> tool) {
  core_.add_tool(std::move(tool));
}

void KodaServer::config_image_service(std::unique_ptr<koda::ImageService> service) {
  core_.add_image_service(std::move(service));
}

void KodaServer::configure_http() {
  server_.set_socket_options([](socket_t socket) {
    httplib::set_socket_opt(socket, SOL_SOCKET, SO_REUSEADDR, 1);
  });
  server_.set_payload_max_length(64 * 1024 * 1024);
  server_.set_keep_alive_max_count(100);
  server_.set_keep_alive_timeout(30);
  server_.set_read_timeout(60, 0);
  server_.set_write_timeout(60, 0);

  server_.Options(R"(/api/.*)", [](const httplib::Request&, httplib::Response& response) {
    response.status = 204;
    response.set_header("Access-Control-Allow-Methods", "GET,POST,PUT,PATCH,DELETE,OPTIONS");
    response.set_header("Access-Control-Allow-Headers", "Content-Type,Accept");
    response.set_header("Access-Control-Max-Age", "86400");
  });

  server_.set_post_routing_handler([this](const httplib::Request&, httplib::Response& response) {
    response.set_header("Access-Control-Allow-Origin", config_.cors_origin);
    response.set_header("X-Content-Type-Options", "nosniff");
    if (response.status >= 200 && response.status < 300 &&
        !response.has_header("Cache-Control")) {
      response.set_header("Cache-Control", "no-store");
    }
  });

  server_.set_exception_handler(
      [this](const httplib::Request& request, httplib::Response& response, std::exception_ptr pointer) {
        try {
          if (pointer) std::rethrow_exception(pointer);
        } catch (const std::exception& error) {
          const auto status = status_for_exception(error);
          const auto code = code_for_exception(error);
          if (status >= 500) {
            logger_.error("HTTP 请求处理失败", {
                {"method", request.method},
                {"path", request.path},
                {"error", error.what()},
            });
            send_json(response, status, failure_json(code, "服务端内部错误"));
          } else {
            logger_.warn("HTTP 请求被拒绝", {
                {"method", request.method},
                {"path", request.path},
                {"status", status},
                {"message", error.what()},
            });
            send_json(response, status, failure_json(code, error.what()));
          }
          return;
        } catch (...) {
          send_json(response, 500, failure_json("internal_error", "服务端内部错误"));
          return;
        }
      });

  server_.set_error_handler(
      [](const httplib::Request& request, httplib::Response& response) {
        if (!response.body.empty()) return;
        const auto status = response.status;
        std::string code = "http_error";
        std::string message = "请求失败";
        if (status == 404) {
          code = "not_found";
          message = "未知接口：" + request.method + " " + request.path;
        } else if (status == 413) {
          code = "payload_too_large";
          message = "请求体过大";
        } else if (status == 405) {
          code = "method_not_allowed";
          message = "不支持当前 HTTP 方法";
        } else if (status == 400) {
          code = "bad_request";
          message = "请求格式不合法";
        }
        send_json(response, status == 0 ? 500 : status, failure_json(code, message));
      });
}

void KodaServer::register_routes() {
  register_agent_routes(server_);
  register_model_config_routes(server_, core_);
  register_prompt_profile_routes(server_, core_);
  register_workspace_routes(server_, core_);
  register_session_routes(server_, core_);
  register_image_routes(server_, core_);
}

bool KodaServer::bind() {
  if (!server_.bind_to_port(config_.host, config_.port)) {
    logger_.error("无法绑定监听地址", {
        {"host", config_.host},
        {"port", config_.port},
    });
    return false;
  }
  logger_.info("Koda Server 已绑定", {
      {"url", "http://" + config_.host + ":" + std::to_string(config_.port)},
      {"configFile", config_.config_file.generic_string()},
  });
  return true;
}

void KodaServer::run() {
  logger_.info("Koda Server 开始监听");
  if (!server_.listen_after_bind()) {
    logger_.error("Koda Server 监听失败");
  }
}

void KodaServer::stop() {
  server_.stop();
}

}  // namespace koda_server
