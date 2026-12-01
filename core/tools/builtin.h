#pragma once

#include "tool_registry.h"

namespace koda {

std::vector<std::unique_ptr<Tool>> create_file_tools();

}  // namespace koda
