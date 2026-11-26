#pragma once

#include "../../config/model_config.h"
#include "../tool.h"

namespace koda {

std::vector<ToolSpec> create_web_tools(const ModelConfig& config);

}  // namespace koda
