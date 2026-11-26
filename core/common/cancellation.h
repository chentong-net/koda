#pragma once

#include <atomic>
#include <memory>

namespace koda {

class CancellationSource {
 public:
  CancellationSource();

  void cancel() noexcept;
  bool cancelled() const noexcept;
  std::shared_ptr<std::atomic<bool>> token() const;

 private:
  std::shared_ptr<std::atomic<bool>> cancelled_;
};

}  // namespace koda
