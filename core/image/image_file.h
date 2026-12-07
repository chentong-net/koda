#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace koda {

struct ImageFile {
  std::string name;
  std::string mime;
  std::vector<std::uint8_t> data;
};

ImageFile inspect_image_file(const std::string& path);

}  // namespace koda
