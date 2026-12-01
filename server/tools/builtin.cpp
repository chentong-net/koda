#include "builtin.h"

#include "../app.h"
#include "bash.h"
#include "edit.h"
#include "glob.h"
#include "grep.h"
#include "question_tool.h"
#include "read.h"
#include "todowrite.h"
#include "web/web_tools.h"
#include "write.h"

namespace koda_server {

void configure_builtin_tools(KodaServer& server) {
  server.config_tool(koda::read_tool());
  server.config_tool(koda::glob_tool());
  server.config_tool(koda::grep_tool());
  server.config_tool(koda::edit_tool());
  server.config_tool(koda::write_tool());
  server.config_tool(koda::bash_tool());
  server.config_tool(koda::question_tool());
  server.config_tool(koda::todo_write_tool());
  server.config_tool(koda::web_search_tool());
  server.config_tool(koda::web_fetch_tool());
}

}  // namespace koda_server
