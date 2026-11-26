#pragma once

#include "runtime.h"

namespace koda {

struct SystemContextResult {
  std::string baseline;
  std::int64_t baseline_seq = 0;
  std::vector<std::string> updates;
};

class SystemContextManager {
 public:
  SystemContextResult ensure(const std::shared_ptr<SessionHandle>& handle) const;
  SystemContextResult replace(const std::shared_ptr<SessionHandle>& handle) const;

 private:
  static Json sample(const Session& session);
  static std::string render(const Json& values);
  static std::string current_date();
};

}  // namespace koda
