#pragma once

#include "protocol.h"
#include "types.h"

namespace koda {

class LLMClient {
 public:
  explicit LLMClient(LLMClientConfig config);

  void stream(const LLMRequest& request, const LLMEventHandler& handler) const;

 private:
  LLMClientConfig config_;
};

}  // namespace koda
