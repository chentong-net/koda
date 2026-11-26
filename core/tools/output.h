#pragma once

#include "../common/util.h"

#include <functional>

namespace koda {

struct BoundedContent {
  std::string text;
  std::vector<std::string> saved_paths;
};

BoundedContent bound_text(
    std::string text,
    const std::function<std::string(std::string_view)>& save,
    std::size_t max_lines = 2000,
    std::size_t max_bytes = 50 * 1024);

}  // namespace koda
