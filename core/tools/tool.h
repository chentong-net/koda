#pragma once

#include "../common/util.h"
#include "../http/http_client.h"
#include "../session/types.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace koda {

struct ModelConfig;

struct ToolContext {
  std::string session_id;
  fs::path directory;
  fs::path protected_state_directory;
  const ModelConfig* model_config = nullptr;
  std::string call_id;
  std::shared_ptr<std::atomic<bool>> cancellation;
  HttpClientFactory http_client_factory;
  std::function<void(
      const std::string& action,
      const std::vector<std::string>& resources,
      const std::vector<std::string>& save)>
      authorize;
  std::function<Json(const Json& questions)> ask_question;
  std::function<std::vector<Todo>()> get_todos;
  std::function<void(std::vector<Todo>)> set_todos;
};

struct ToolResult {
  std::string status = "success";
  Json output;
  Json content = Json::array();
  std::string error;
  Json metadata = Json::object();
};

inline ToolResult text_result(Json output, std::string text) {
  ToolResult result;
  result.output = std::move(output);
  result.content = Json::array({{{"type", "text"}, {"text", std::move(text)}}});
  return result;
}

class Tool {
 public:
  virtual ~Tool() = default;

  virtual const std::string& name() const noexcept = 0;
  virtual const std::string& description() const noexcept = 0;
  virtual const Json& parameters() const noexcept = 0;
  virtual const std::string& permission() const noexcept = 0;
  virtual const std::string& effect() const noexcept = 0;
  virtual bool available(const ModelConfig&) const {
    return true;
  }
  virtual std::vector<std::string> resources(const Json& input) const = 0;
  virtual std::vector<std::string> save_patterns(const Json& input) const = 0;
  virtual ToolResult execute(
      const Json& input,
      const ToolContext& context) const = 0;
};

class FunctionTool final : public Tool {
 public:
  using ResourceResolver =
      std::function<std::vector<std::string>(const Json&)>;
  using Executor = std::function<ToolResult(const Json&, const ToolContext&)>;
  using Availability = std::function<bool(const ModelConfig&)>;

  FunctionTool(
      std::string name,
      std::string description,
      Json parameters,
      std::string permission,
      std::string effect,
      ResourceResolver resources,
      ResourceResolver save_patterns,
      Executor execute,
      Availability availability = {});

  const std::string& name() const noexcept override;
  const std::string& description() const noexcept override;
  const Json& parameters() const noexcept override;
  const std::string& permission() const noexcept override;
  const std::string& effect() const noexcept override;
  bool available(const ModelConfig& config) const override;
  std::vector<std::string> resources(const Json& input) const override;
  std::vector<std::string> save_patterns(const Json& input) const override;
  ToolResult execute(
      const Json& input,
      const ToolContext& context) const override;

 private:
  std::string name_;
  std::string description_;
  Json parameters_;
  std::string permission_;
  std::string effect_;
  ResourceResolver resources_;
  ResourceResolver save_patterns_;
  Executor execute_;
  Availability availability_;
};

Json tool_definition(const Tool& tool);

}  // namespace koda
