#pragma once

#include "image_service.h"

#include "../http/http_client.h"

namespace koda {

struct ImageFile;

class DeepSeekFilesImageService final : public ImageService {
 public:
  explicit DeepSeekFilesImageService(HttpClientFactory http_client_factory = {});

  std::string_view platform() const noexcept override;
  std::string_view display_name() const noexcept override;
  Json prepare(const ImagePrepareContext& context) const override;

 private:
  Json upload(const ImageFile& image, const ModelConfig& config) const;

  HttpClientFactory http_client_factory_;
};

}  // namespace koda
