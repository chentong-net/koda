#include "tool_path.h"

#include "common/errors.h"

namespace koda::tools {

ResolvedPath resolve_tool_path(const ToolContext& context, const std::string& input) {
  if (trim(input).empty()) throw ToolFailure("路径不能为空", "invalid_input");
  const auto expanded = expand_home(input);
  const auto absolute = fs::absolute(
                            expanded.is_absolute() ? expanded : context.directory / expanded)
                            .lexically_normal();
  if (path_is_within(context.protected_state_directory, absolute)) {
    throw ToolFailure("不允许访问 Koda 内部状态目录", "permission");
  }
  std::error_code error;
  const auto canonical = fs::weakly_canonical(absolute, error);
  const auto resolved = error ? absolute : canonical;
  const auto workspace = fs::weakly_canonical(context.directory, error);
  const auto external = error ? !path_is_within(context.directory, resolved)
                              : !path_is_within(workspace, resolved);
  return {
      resolved,
      external,
      path_for_display(context.directory, resolved),
  };
}

void ensure_path_authorized(const ResolvedPath& path, const ToolContext& context) {
  if (!path.external) return;
  context.authorize("external_directory", {path.absolute.generic_string()}, {});
}

}  // namespace koda::tools
