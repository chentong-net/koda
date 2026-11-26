#pragma once

#include "../common/cancellation.h"
#include "../session/runtime.h"

#include <functional>
#include <map>
#include <memory>
#include <mutex>

namespace koda {

class QuestionService {
 public:
  Json ask(
      const std::shared_ptr<SessionHandle>& handle,
      const std::string& source,
      const std::string& title,
      const std::optional<std::string>& call_id,
      const Json& questions,
      std::shared_ptr<std::atomic<bool>> cancellation = {});
  void reply(
      const std::shared_ptr<SessionHandle>& handle,
      const std::string& request_id,
      const Json& answers);
  Json pending(const std::shared_ptr<SessionHandle>& handle) const;

 private:
  struct Waiter {
    std::mutex mutex;
    std::condition_variable condition;
    bool done = false;
    Json answers;
  };

  static void validate_questions(const Json& questions);
  static void validate_answers(const Json& questions, const Json& answers);

  mutable std::mutex mutex_;
  std::map<std::string, std::shared_ptr<Waiter>> waiters_;
};

}  // namespace koda
