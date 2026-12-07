#include "base64_image_service.h"

#include "../common/errors.h"
#include "../common/util.h"
#include "image_file.h"

namespace koda {
namespace {

constexpr std::size_t kMaxBase64ImageBytes = 10 * 1024 * 1024;

}  // namespace

std::string_view Base64ImageService::platform() const noexcept {
  return "base64";
}

std::string_view Base64ImageService::display_name() const noexcept {
  return "Base64";
}

Json Base64ImageService::prepare(const ImagePrepareContext& context) const {
  const auto image = inspect_image_file(context.path);
  if (image.data.size() > kMaxBase64ImageBytes) {
    throw ValidationError("Base64 图片超过 10 MB 上限");
  }
  return {
      {"type", "image_url"},
      {"image_url",
       {{"url", "data:" + image.mime + ";base64," + base64_encode(image.data)}}},
  };
}

}  // namespace koda
