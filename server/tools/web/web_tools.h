#pragma once

#include "../../../core/config/model_config.h"
#include "../../../core/tools/tool.h"

namespace koda {

std::unique_ptr<Tool> web_search_tool();
std::unique_ptr<Tool> web_fetch_tool();

}  // namespace koda
