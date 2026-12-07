#pragma once

#include "agent/prompt_profile.h"
#include "config/model_config.h"
#include "config/paths.h"
#include "events/event_hub.h"
#include "http/http_client.h"
#include "image/image_service_registry.h"
#include "permission/permission_service.h"
#include "question/question_service.h"
#include "runner/runner.h"
#include "session/event_store.h"
#include "session/runtime.h"
#include "workspace/workspace_manager.h"

#include <memory>

namespace koda {

class Tool;

struct CoreOptions {
  HttpClientFactory http_client_factory;
};

class Core {
 public:
  explicit Core(CoreOptions options = {});
  ~Core();

  Core(const Core&) = delete;
  Core& operator=(const Core&) = delete;

  static std::string version();

  void add_tool(std::unique_ptr<Tool> tool);
  void add_image_service(std::unique_ptr<ImageService> service);
  void initialize();
  void shutdown();

  const AppPaths& paths() const;
  EventStore& event_store();
  EventHub& event_hub();
  ModelConfigStore& model_configs();
  PromptProfileStore& prompt_profiles();
  SessionManager& sessions();
  PermissionService& permissions();
  QuestionService& questions();
  ImageServiceRegistry& images();
  WorkspaceManager& workspaces();
  Runner& runner();
  const HttpClientFactory& http_client_factory() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace koda
