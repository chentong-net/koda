#pragma once

#include "tools/tool.h"

namespace koda::tools {

struct ResolvedPath {
  fs::path absolute;
  bool external = false;
  std::string display;
};

ResolvedPath resolve_tool_path(const ToolContext& context, const std::string& input);
void ensure_path_authorized(const ResolvedPath& path, const ToolContext& context);

}  // namespace koda::tools
