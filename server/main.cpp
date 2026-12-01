#include "app.h"
#include "koda_server.h"

#include "tools/bash.h"
#include "tools/edit.h"
#include "tools/glob.h"
#include "tools/grep.h"
#include "tools/question.h"
#include "tools/read.h"
#include "tools/todo_write.h"
#include "tools/web.h"
#include "tools/write.h"

namespace {

void configure_default_tools(koda_server::KodaServer& server) {
  server.config_tool(koda::tools::read_tool());
  server.config_tool(koda::tools::glob_tool());
  server.config_tool(koda::tools::grep_tool());
  server.config_tool(koda::tools::edit_tool());
  server.config_tool(koda::tools::write_tool());
  server.config_tool(koda::tools::bash_tool());
  server.config_tool(koda::tools::question_tool());
  server.config_tool(koda::tools::todo_write_tool());
  server.config_tool(koda::tools::web_search_tool());
  server.config_tool(koda::tools::web_fetch_tool());
}

}  // namespace

int main() {
  return koda_server::start(configure_default_tools);
}
