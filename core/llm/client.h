#pragma once

#include "../http/http_client.h"
#include "protocol.h"
#include "types.h"

namespace koda {

class LLMClient {
 public:
  explicit LLMClient(
      LLMClientConfig config,
      HttpClientFactory http_client_factory = {});

  void stream(const LLMRequest& request, const LLMEventHandler& handler) const;

 private:
  LLMClientConfig config_;
  HttpClientFactory http_client_factory_;
};

}  // namespace koda
