#include "question_service.h"

#include "../common/errors.h"

#include <chrono>
#include <set>

namespace koda {

Json QuestionService::ask(
    const std::shared_ptr<SessionHandle>& handle,
    const std::string& source,
    const std::string& title,
    const std::optional<std::string>& call_id,
    const Json& questions,
    std::shared_ptr<std::atomic<bool>> cancellation) {
  if (source != "tool" && source != "checkpoint") {
    throw ValidationError("问题来源不合法");
  }
  validate_questions(questions);
  const auto request_id = new_id("q");
  auto waiter = std::make_shared<Waiter>();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    waiters_[request_id] = waiter;
  }

  try {
    Json event = {
        {"type", "question.asked"},
        {"timestamp", now_ms()},
        {"requestID", request_id},
        {"source", source},
        {"title", title},
        {"questions", questions},
    };
    if (call_id) event["callID"] = *call_id;
    handle->append(event);
  } catch (...) {
    std::lock_guard<std::mutex> lock(mutex_);
    waiters_.erase(request_id);
    throw;
  }

  std::unique_lock<std::mutex> wait_lock(waiter->mutex);
  while (!waiter->done) {
    if (cancellation && cancellation->load(std::memory_order_acquire)) {
      wait_lock.unlock();
      {
        std::lock_guard<std::mutex> lock(mutex_);
        waiters_.erase(request_id);
      }
      handle->append({
          {"type", "question.cancelled"},
          {"timestamp", now_ms()},
          {"requestID", request_id},
          {"reason", "问题已取消"},
      });
      throw OperationCancelledError("问题已取消");
    }
    waiter->condition.wait_for(wait_lock, std::chrono::milliseconds(100));
  }
  return waiter->answers;
}

void QuestionService::reply(
    const std::shared_ptr<SessionHandle>& handle,
    const std::string& request_id,
    const Json& answers) {
  const auto state = handle->snapshot();
  const auto iterator = state.pending_questions.find(request_id);
  if (iterator == state.pending_questions.end()) {
    throw NotFoundError("问题请求不存在或已经处理过了");
  }
  validate_answers(iterator->second["questions"], answers);
  handle->append({
      {"type", "question.replied"},
      {"timestamp", now_ms()},
      {"requestID", request_id},
      {"answers", answers},
  });

  std::shared_ptr<Waiter> waiter;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto waiter_iterator = waiters_.find(request_id);
    if (waiter_iterator != waiters_.end()) {
      waiter = waiter_iterator->second;
      waiters_.erase(waiter_iterator);
    }
  }
  if (waiter) {
    {
      std::lock_guard<std::mutex> lock(waiter->mutex);
      waiter->answers = answers;
      waiter->done = true;
    }
    waiter->condition.notify_all();
  }
}

Json QuestionService::pending(const std::shared_ptr<SessionHandle>& handle) const {
  const auto state = handle->snapshot();
  Json result = Json::array();
  for (const auto& [id, request] : state.pending_questions) {
    (void)id;
    result.push_back(request);
  }
  std::sort(result.begin(), result.end(), [](const Json& left, const Json& right) {
    return left.value("seq", std::int64_t{0}) < right.value("seq", std::int64_t{0});
  });
  return result;
}

void QuestionService::validate_questions(const Json& questions) {
  if (!questions.is_array() || questions.empty()) {
    throw ValidationError("至少需要一个待回答的问题");
  }
  std::set<std::string> ids;
  for (const auto& question : questions) {
    if (!question.is_object()) throw ValidationError("问题结构不合法");
    const auto id = json_string(question, "id");
    if (id.empty() || !ids.insert(id).second) throw ValidationError("问题 ID 为空或重复");
    if (trim(json_string(question, "header")).empty()) throw ValidationError("问题标题不能为空");
    if (trim(json_string(question, "question")).empty()) throw ValidationError("问题正文不能为空");
    if (!question.contains("options") || !question["options"].is_array() ||
        question["options"].empty()) {
      throw ValidationError("问题至少需要一个选项");
    }
    for (const auto& option : question["options"]) {
      if (trim(json_string(option, "label")).empty()) throw ValidationError("问题选项不能为空");
    }
  }
}

void QuestionService::validate_answers(const Json& questions, const Json& answers) {
  if (!answers.is_array()) throw ValidationError("问题回答必须是数组");
  std::map<std::string, Json> expected;
  for (const auto& question : questions) expected[json_string(question, "id")] = question;
  std::set<std::string> seen;

  for (const auto& answer : answers) {
    const auto question_id = json_string(answer, "questionID");
    const auto question_iterator = expected.find(question_id);
    if (question_iterator == expected.end()) throw ValidationError("回答引用了未知问题");
    if (!seen.insert(question_id).second) throw ValidationError("问题被重复回答");
    const auto& question = question_iterator->second;
    if (!answer.contains("selected") || !answer["selected"].is_array()) {
      throw ValidationError("问题回答缺少选项");
    }
    if (!json_bool(question, "multiple", false) && answer["selected"].size() > 1) {
      throw ValidationError("单选题不能选择多个选项");
    }
    std::set<std::string> options;
    for (const auto& option : question["options"]) options.insert(json_string(option, "label"));
    for (const auto& selected : answer["selected"]) {
      if (!selected.is_string() || options.count(selected.get<std::string>()) == 0) {
        throw ValidationError("回答包含不属于该问题的选项");
      }
    }
    const auto custom = json_string(answer, "custom");
    if (!json_bool(answer, "skipped", false) && answer["selected"].empty() &&
        trim(custom).empty()) {
      throw ValidationError("问题尚未回答");
    }
    if (!json_bool(question, "multiple", false) && !trim(custom).empty() &&
        !answer["selected"].empty()) {
      throw ValidationError("单选题的自由输入不能与选项同时提交");
    }
  }
  for (const auto& [id, question] : expected) {
    (void)question;
    if (seen.count(id) == 0) throw ValidationError("缺少问题回答");
  }
}

}  // namespace koda
