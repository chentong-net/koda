#include "tool.h"

namespace koda {

Json tool_definition(const ToolSpec& tool) {
  return {
      {"type", "function"},
      {"function",
       {
           {"name", tool.name},
           {"description", tool.description},
           {"parameters", tool.parameters},
       }},
  };
}

}  // namespace koda
