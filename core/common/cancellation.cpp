#include "cancellation.h"

namespace koda {

CancellationSource::CancellationSource()
    : cancelled_(std::make_shared<std::atomic<bool>>(false)) {}

void CancellationSource::cancel() noexcept {
  cancelled_->store(true, std::memory_order_release);
}

bool CancellationSource::cancelled() const noexcept {
  return cancelled_->load(std::memory_order_acquire);
}

std::shared_ptr<std::atomic<bool>> CancellationSource::token() const {
  return cancelled_;
}

}  // namespace koda
