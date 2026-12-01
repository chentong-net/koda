#include "tool.h"

#include <stdexcept>
#include <utility>

namespace koda {

FunctionTool::FunctionTool(
    std::string name,
    std::string description,
    Json parameters,
    std::string permission,
    std::string effect,
    ResourceResolver resources,
    ResourceResolver save_patterns,
    Executor execute,
    Availability availability)
    : name_(std::move(name)),
      description_(std::move(description)),
      parameters_(std::move(parameters)),
      permission_(std::move(permission)),
      effect_(std::move(effect)),
      resources_(std::move(resources)),
      save_patterns_(std::move(save_patterns)),
      execute_(std::move(execute)),
      availability_(std::move(availability)) {}

const std::string& FunctionTool::name() const noexcept {
  return name_;
}

const std::string& FunctionTool::description() const noexcept {
  return description_;
}

const Json& FunctionTool::parameters() const noexcept {
  return parameters_;
}

const std::string& FunctionTool::permission() const noexcept {
  return permission_;
}

const std::string& FunctionTool::effect() const noexcept {
  return effect_;
}

bool FunctionTool::available(const ModelConfig& config) const {
  return !availability_ || availability_(config);
}

std::vector<std::string> FunctionTool::resources(const Json& input) const {
  return resources_ ? resources_(input) : std::vector<std::string>{};
}

std::vector<std::string> FunctionTool::save_patterns(const Json& input) const {
  return save_patterns_ ? save_patterns_(input) : std::vector<std::string>{};
}

ToolResult FunctionTool::execute(
    const Json& input,
    const ToolContext& context) const {
  if (!execute_) {
    throw std::runtime_error("工具没有执行函数");
  }
  return execute_(input, context);
}

Json tool_definition(const Tool& tool) {
  return {
      {"type", "function"},
      {"function",
       {
           {"name", tool.name()},
           {"description", tool.description()},
           {"parameters", tool.parameters()},
       }},
  };
}

}  // namespace koda
