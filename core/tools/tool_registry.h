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
  using SaveOutput = std::function<std::string(std::string_view)>;

  explicit ToolRegistry(SaveOutput save_output);
  ToolRegistry(
      std::vector<std::unique_ptr<Tool>> tools,
      SaveOutput save_output);

  void add_tool(std::unique_ptr<Tool> tool);
  Json definitions(const ModelConfig& config) const;
  bool has(const std::string& name) const;
  ToolSettlement settle(const ToolCall& call, const ToolContext& context) const;

 private:
  std::map<std::string, std::shared_ptr<const Tool>> tools_;
  SaveOutput save_output_;
};

}  // namespace koda
