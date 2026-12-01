#pragma once

#include "config/model_config.h"
#include "tools/tool.h"

namespace koda {

std::unique_ptr<Tool> web_search_tool();
std::unique_ptr<Tool> web_fetch_tool();

}  // namespace koda
