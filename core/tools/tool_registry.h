#pragma once

#include "../permission/permission_service.h"
#include "tool.h"

#include <functional>
#include <map>
#include <memory>

namespace koda {

struct ToolCall {
  std::string call_id;
  std::string name;
  Json input;
  std::string parse_error;
};

struct ToolSettlement {
  std::string name;
  std::string status;
  Json output = Json();
  Json content = Json::array();
  std::vector<std::string> output_paths;
  std::string error;
  Json metadata = Json::object();
};

class ToolRegistry {
 public:
  ToolRegistry(
      std::vector<std::unique_ptr<Tool>> tools,
      std::function<std::string(std::string_view)> save_output);

  Json definitions() const;
  bool has(const std::string& name) const;
  ToolSettlement settle(const ToolCall& call, const ToolContext& context) const;
  ToolRegistry with_web_config(const ModelConfig& config) const;

 private:
  std::map<std::string, std::shared_ptr<const Tool>> tools_;
  std::function<std::string(std::string_view)> save_output_;
};

std::vector<std::unique_ptr<Tool>> create_builtin_tools();

}  // namespace koda
