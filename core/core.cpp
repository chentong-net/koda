#include "core.h"

#include "common/log.h"
#include "image/base64_image_service.h"
#include "image/deepseek_files_image_service.h"
#include "tools/tool_registry.h"

#include <utility>

namespace koda {

struct Core::Impl {
  HttpClientFactory http_client_factory;
  AppPaths paths = AppPaths::fixed();
  EventHub hub;
  EventStore store;
  ModelConfigStore model_configs;
  PromptProfileStore prompt_profiles;
  SessionManager sessions;
  PermissionService permissions;
  QuestionService questions;
  ImageServiceRegistry images;
  ToolRegistry tools;
  Runner runner;
  WorkspaceManager workspaces;
  bool initialized = false;

  explicit Impl(CoreOptions options)
      : http_client_factory(
            normalize_http_client_factory(
                std::move(options.http_client_factory))),
        store(paths),
        model_configs(paths.config),
        prompt_profiles(paths.prompt),
        sessions(store, hub, model_configs, prompt_profiles),
        permissions(paths),
        images("base64"),
        tools([this](std::string_view content) {
          return store.save_tool_output(content);
        }),
        runner(
            sessions,
            model_configs,
            prompt_profiles,
            permissions,
            questions,
            hub,
            paths,
            [this](const ModelConfig&) {
              return tools;
            },
            {},
            http_client_factory),
        workspaces(
            paths,
            paths.home.generic_string(),
            [this] { return sessions.list(); },
            [this](const std::string& directory) {
              int deleted = 0;
              for (const auto& session : sessions.list()) {
                if (session.directory != directory) continue;
                try {
                  sessions.remove(session.id);
                  ++deleted;
                } catch (const std::exception&) {
                }
              }
              return deleted;
            }) {
    images.add(std::make_unique<Base64ImageService>());
    images.add(std::make_unique<DeepSeekFilesImageService>(http_client_factory));
    sessions.set_run_driver(&runner);
  }
};

Core::Core(CoreOptions options)
    : impl_(std::make_unique<Impl>(std::move(options))) {}

Core::~Core() {
  try {
    shutdown();
  } catch (const std::exception&) {
  }
}

std::string Core::version() {
  return "0.1.0";
}

void Core::add_tool(std::unique_ptr<Tool> tool) {
  impl_->tools.add_tool(std::move(tool));
}

void Core::add_image_service(std::unique_ptr<ImageService> service) {
  impl_->images.add(std::move(service));
}

void Core::initialize() {
  if (impl_->initialized) return;
  impl_->store.initialize();
  impl_->model_configs.initialize();
  impl_->prompt_profiles.initialize();
  impl_->workspaces.initialize();
  impl_->initialized = true;
  auto logger = create_logger("core");
  logger.info("Core 初始化完成", {
      {"workspace", impl_->paths.home.generic_string()},
      {"dataDir", impl_->paths.state.generic_string()},
  });
}

void Core::shutdown() {
  if (!impl_ || !impl_->initialized) return;
  impl_->runner.shutdown();
  impl_->initialized = false;
}

const AppPaths& Core::paths() const {
  return impl_->paths;
}

EventStore& Core::event_store() {
  return impl_->store;
}

EventHub& Core::event_hub() {
  return impl_->hub;
}

ModelConfigStore& Core::model_configs() {
  return impl_->model_configs;
}

PromptProfileStore& Core::prompt_profiles() {
  return impl_->prompt_profiles;
}

SessionManager& Core::sessions() {
  return impl_->sessions;
}

PermissionService& Core::permissions() {
  return impl_->permissions;
}

QuestionService& Core::questions() {
  return impl_->questions;
}

ImageServiceRegistry& Core::images() {
  return impl_->images;
}

WorkspaceManager& Core::workspaces() {
  return impl_->workspaces;
}

Runner& Core::runner() {
  return impl_->runner;
}

const HttpClientFactory& Core::http_client_factory() const {
  return impl_->http_client_factory;
}

}  // namespace koda
