#pragma once

#include "image_service.h"

#include <map>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <string>

namespace koda {

class ImageServiceRegistry {
 public:
  explicit ImageServiceRegistry(std::string default_platform);

  void add(std::unique_ptr<ImageService> service);
  Json platforms() const;
  Json prepare(
      const std::optional<std::string>& platform,
      const std::string& path,
      const std::optional<ModelConfig>& model_config) const;

 private:
  std::shared_ptr<const ImageService> find(std::string_view platform) const;

  const std::string default_platform_;
  mutable std::shared_mutex mutex_;
  std::map<std::string, std::shared_ptr<const ImageService>> services_;
};

}  // namespace koda
