#include "builtin.h"

#include "bash.h"
#include "edit.h"
#include "glob.h"
#include "grep.h"
#include "question_tool.h"
#include "read.h"
#include "todowrite.h"
#include "write.h"

namespace koda {

std::vector<ToolSpec> create_file_tools() {
  return {read_tool(), glob_tool(), grep_tool(), edit_tool(), write_tool()};
}

std::vector<ToolSpec> create_builtin_tools() {
  auto tools = create_file_tools();
  tools.push_back(bash_tool());
  tools.push_back(question_tool());
  tools.push_back(todo_write_tool());
  return tools;
}

}  // namespace koda
