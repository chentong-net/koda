#pragma once

#include "../config/model_config.h"

#include <optional>

namespace koda {

class ImageService {
 public:
  Json platforms() const;
  Json prepare(
      const std::optional<std::string>& platform,
      const std::string& path,
      const std::optional<ModelConfig>& model_config) const;

 private:
  struct ImageFile {
    std::string name;
    std::string mime;
    std::vector<std::uint8_t> data;
  };

  static ImageFile inspect(const std::string& path);
  static Json base64_content(const ImageFile& image);
  static Json deepseek_content(const ImageFile& image, const ModelConfig& config);
};

}  // namespace koda
