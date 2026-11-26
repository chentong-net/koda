#include "builtin.h"

#include "edit.h"
#include "glob.h"
#include "grep.h"
#include "read.h"
#include "write.h"

namespace koda {

std::vector<ToolSpec> create_file_tools() {
  return {read_tool(), glob_tool(), grep_tool(), edit_tool(), write_tool()};
}

std::vector<ToolSpec> create_builtin_tools() {
  return create_file_tools();
}

}  // namespace koda
