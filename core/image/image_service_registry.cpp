#include "image_service_registry.h"

#include "../common/errors.h"
#include "../common/util.h"

#include <mutex>
#include <utility>

namespace koda {

ImageServiceRegistry::ImageServiceRegistry(std::string default_platform)
    : default_platform_(trim(std::move(default_platform))) {
  if (default_platform_.empty()) {
    throw ValidationError("默认图片平台不能为空");
  }
}

void ImageServiceRegistry::add(std::unique_ptr<ImageService> service) {
  if (!service) throw ValidationError("图片服务不能为空");

  auto platform = trim(std::string(service->platform()));
  if (platform.empty()) throw ValidationError("图片平台不能为空");
  if (trim(std::string(service->display_name())).empty()) {
    throw ValidationError("图片平台显示名称不能为空");
  }

  std::shared_ptr<const ImageService> stored(std::move(service));
  std::unique_lock<std::shared_mutex> lock(mutex_);
  const auto [iterator, inserted] = services_.emplace(platform, std::move(stored));
  (void)iterator;
  if (!inserted) throw ValidationError("图片平台重复：" + platform);
}

Json ImageServiceRegistry::platforms() const {
  Json result = Json::array();
  {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    for (const auto& [platform, service] : services_) {
      result.push_back({
          {"platform", platform},
          {"displayName", std::string(service->display_name())},
      });
    }
  }
  return {
      {"defaultPlatform", default_platform_},
      {"platforms", std::move(result)},
  };
}

Json ImageServiceRegistry::prepare(
    const std::optional<std::string>& platform,
    const std::string& path,
    const std::optional<ModelConfig>& model_config) const {
  const auto requested = platform ? trim(*platform) : "";
  auto selected_platform = requested.empty() ? default_platform_ : requested;
  auto service = find(selected_platform);
  if (!service) {
    selected_platform = default_platform_;
    service = find(selected_platform);
  }
  if (!service) throw ValidationError("没有可用的图片服务");

  ImagePrepareContext context;
  context.path = path;
  if (model_config) context.model_config = &*model_config;

  return {
      {"adapter", selected_platform},
      {"requestedPlatform", requested.empty() ? Json(nullptr) : Json(requested)},
      {"fallback", requested != selected_platform},
      {"content", service->prepare(context)},
  };
}

std::shared_ptr<const ImageService> ImageServiceRegistry::find(
    std::string_view platform) const {
  std::shared_lock<std::shared_mutex> lock(mutex_);
  const auto iterator = services_.find(std::string(platform));
  return iterator == services_.end() ? nullptr : iterator->second;
}

}  // namespace koda
