#include "tool_registry.h"

#include "../common/errors.h"
#include "../common/log.h"
#include "output.h"
#include "web/web_tools.h"

namespace koda {
namespace {

auto logger = create_logger("tool");

}  // namespace

ToolRegistry::ToolRegistry(
    std::vector<std::unique_ptr<Tool>> tools,
    std::function<std::string(std::string_view)> save_output)
    : save_output_(std::move(save_output)) {
  for (auto& tool : tools) {
    if (!tool) throw ValidationError("工具不能为空");
    const auto name = std::string(tool->name());
    if (name.empty()) throw ValidationError("工具名称不能为空");
    if (!tool->parameters().is_object()) {
      throw ValidationError("工具参数 Schema 必须是对象：" + name);
    }
    auto inserted = tools_.emplace(
        name,
        std::shared_ptr<const Tool>(std::move(tool)));
    if (!inserted.second) {
      throw ValidationError("工具名称重复：" + name);
    }
  }
}

Json ToolRegistry::definitions() const {
  Json result = Json::array();
  for (const auto& [name, tool] : tools_) {
    (void)name;
    result.push_back(tool_definition(*tool));
  }
  return result;
}

bool ToolRegistry::has(const std::string& name) const {
  return tools_.count(name) != 0;
}

ToolSettlement ToolRegistry::settle(
    const ToolCall& call,
    const ToolContext& context) const {
  const auto iterator = tools_.find(call.name);
  if (iterator == tools_.end()) {
    return {call.name, "error", Json(), Json::array(), {}, "不存在名为 " + call.name + " 的工具",
            {{"failureKind", "not_found"}}};
  }
  if (!call.parse_error.empty()) {
    return {call.name, "error", Json(), Json::array(), {}, call.parse_error,
            {{"failureKind", "invalid_input"}}};
  }

  const auto& tool = iterator->second;
  try {
    auto result = tool->execute(call.input, context);
    std::string text;
    Json files = Json::array();
    if (result.content.is_array()) {
      for (const auto& part : result.content) {
        if (json_string(part, "type") == "text") {
          if (!text.empty()) text.push_back('\n');
          text += json_string(part, "text");
        } else {
          files.push_back(part);
        }
      }
    }
    const auto bounded = bound_text(std::move(text), save_output_);
    Json content = Json::array();
    if (!bounded.text.empty()) content.push_back({{"type", "text"}, {"text", bounded.text}});
    for (const auto& file : files) content.push_back(file);
    if (content.empty()) content.push_back({{"type", "text"}, {"text", "（工具执行完成，没有输出）"}});
    Json metadata = result.metadata;
    if (!metadata.contains("effect")) metadata["effect"] = tool->effect();
    if (result.status == "error" && result.error.empty()) result.error = "工具执行失败";
    logger.debug("工具执行结束", {
        {"name", call.name},
        {"callID", call.call_id},
        {"status", result.status},
        {"truncatedBytes", bounded.saved_paths.empty() ? 0 : 1},
    });
    return {
        tool->name(),
        result.status,
        result.output,
        content,
        bounded.saved_paths,
        result.status == "error" ? result.error : "",
        metadata,
    };
  } catch (const PermissionDeclinedError&) {
    throw;
  } catch (const OperationCancelledError&) {
      return {tool->name(), "error", Json(), Json::array(), {}, "工具调用已取消",
              {{"effect", tool->effect()}, {"failureKind", "aborted"}}};
  } catch (const ToolFailure& error) {
      return {tool->name(), "error", Json(), Json::array(), {}, error.what(),
              {{"effect", tool->effect()}, {"failureKind", error.kind()}, {"retryable", error.retryable()}}};
  } catch (const std::exception& error) {
    logger.error("工具抛出未预期错误", {{"name", call.name}, {"error", error.what()}});
      return {tool->name(), "error", Json(), Json::array(), {}, "工具执行失败：" + std::string(error.what()),
              {{"effect", tool->effect()}, {"failureKind", "internal"}}};
  }
}

ToolRegistry ToolRegistry::with_web_config(const ModelConfig& config) const {
  auto all = create_builtin_tools();
  auto web = create_web_tools(config);
  for (auto& tool : web) all.push_back(std::move(tool));
  return ToolRegistry(std::move(all), save_output_);
}

}  // namespace koda
