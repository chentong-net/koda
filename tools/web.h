#pragma once

#include "tools/tool.h"

namespace koda::tools {

std::unique_ptr<Tool> web_search_tool();
std::unique_ptr<Tool> web_fetch_tool();

}  // namespace koda::tools
