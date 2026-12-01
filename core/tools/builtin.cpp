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

std::vector<std::unique_ptr<Tool>> create_file_tools() {
  std::vector<std::unique_ptr<Tool>> tools;
  tools.push_back(read_tool());
  tools.push_back(glob_tool());
  tools.push_back(grep_tool());
  tools.push_back(edit_tool());
  tools.push_back(write_tool());
  return tools;
}

std::vector<std::unique_ptr<Tool>> create_builtin_tools() {
  auto tools = create_file_tools();
  tools.push_back(bash_tool());
  tools.push_back(question_tool());
  tools.push_back(todo_write_tool());
  return tools;
}

}  // namespace koda
