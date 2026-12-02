#pragma once

#include "../config/model_config.h"
#include "../http/http_client.h"

#include <optional>

namespace koda {

class ImageService {
 public:
  explicit ImageService(HttpClientFactory http_client_factory = {});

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
  Json deepseek_content(
      const ImageFile& image,
      const ModelConfig& config) const;

  HttpClientFactory http_client_factory_;
};

}  // namespace koda
