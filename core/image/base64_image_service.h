#pragma once

#include "image_service.h"

namespace koda {

class Base64ImageService final : public ImageService {
 public:
  std::string_view platform() const noexcept override;
  std::string_view display_name() const noexcept override;
  Json prepare(const ImagePrepareContext& context) const override;
};

}  // namespace koda
