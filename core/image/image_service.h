#pragma once

#include "../common/util.h"
#include "../config/model_config.h"

#include <string>
#include <string_view>

namespace koda {

struct ImagePrepareContext {
  std::string path;
  // Points to the request-scoped model configuration and is only valid for the
  // duration of ImageService::prepare.
  const ModelConfig* model_config = nullptr;
};

class ImageService {
 public:
  virtual ~ImageService() = default;

  // The platform identifier is unique within a running Core instance.
  virtual std::string_view platform() const noexcept = 0;
  virtual std::string_view display_name() const noexcept = 0;
  // Implementations may be called concurrently and must not retain context.
  virtual Json prepare(const ImagePrepareContext& context) const = 0;
};

}  // namespace koda
