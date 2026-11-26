#include "task.h"

#include "../common/util.h"

#include <regex>

namespace koda {
namespace {

std::string infer_task_kind(const std::string& input) {
  const auto text = lower_ascii(input);
  if (std::regex_search(text, std::regex("(修复|bug|报错|失败|错误|fix|repair)"))) return "fix";
  if (std::regex_search(text, std::regex("(调查|分析|定位|查找|研究|investigate|analyze|explore)"))) {
    return "investigate";
  }
  if (std::regex_search(text, std::regex("(解释|说明|回答|是什么|为什么|怎么|how|what|why)"))) {
    return "answer";
  }
  return "implement";
}

std::vector<std::string> acceptance_for(const std::string& kind) {
  if (kind == "answer") return {"直接回答用户问题，并说明仍存在的不确定信息。"};
  if (kind == "investigate") return {"给出有代码或工具结果支撑的调查结论。"};
  if (kind == "fix") return {"定位问题并完成必要修改。"};
  return {"完成用户要求的功能。"};
}

}  // namespace

Json create_task_state(
    const std::string& input,
    std::int64_t timestamp,
    int checkpoint_steps,
    int hard_steps) {
  const auto goal = trim(input);
  const auto kind = infer_task_kind(goal);
  return {
      {"version", 1},
      {"contract",
       {
           {"goal", goal},
           {"kind", kind},
           {"acceptance", acceptance_for(kind)},
           {"constraints", {"只做完成任务所必需的工作，保留用户已有修改。"}},
       }},
      {"phase", "investigate"},
      {"changedPaths", Json::array()},
      {"toolCalls", 0},
      {"repeatedToolCalls", 0},
      {"todoRevision", 0},
      {"lastTodoUpdateToolCall", 0},
      {"budget",
       {
           {"softSteps", std::max(1, static_cast<int>(checkpoint_steps * 0.7))},
           {"hardSteps", hard_steps > 0 ? hard_steps : checkpoint_steps},
           {"checkpointSteps", checkpoint_steps},
           {"totalSteps", 0},
           {"usedSteps", 0},
           {"exhausted", false},
           {"extensions", 0},
       }},
      {"createdAt", timestamp},
      {"updatedAt", timestamp},
  };
}

Json amend_task(const Json& task, const std::string& input) {
  Json result = task;
  auto contract = result["contract"];
  contract["goal"] = json_string(contract, "goal") + "\n\n用户补充：" + trim(input);
  result["contract"] = contract;
  result["phase"] = result["changedPaths"].empty() ? "investigate" : "execute";
  result["repeatedToolCalls"] = 0;
  result.erase("lastToolSignature");
  result["budget"]["totalSteps"] = 0;
  result["budget"]["usedSteps"] = 0;
  result["budget"]["exhausted"] = false;
  result["budget"]["extensions"] = result["budget"].value("extensions", 0) + 1;
  result["updatedAt"] = now_ms();
  return result;
}

Json resume_task(const Json& task) {
  Json result = task;
  result["repeatedToolCalls"] = 0;
  result.erase("lastToolSignature");
  result["budget"]["usedSteps"] = 0;
  result["budget"]["exhausted"] = false;
  result["budget"]["extensions"] = result["budget"].value("extensions", 0) + 1;
  result["updatedAt"] = now_ms();
  return result;
}

Json move_task_phase(const Json& task, const std::string& phase) {
  if (json_string(task, "phase") == phase) return task;
  Json result = task;
  result["phase"] = phase;
  result["updatedAt"] = now_ms();
  return result;
}

Json finish_task(
    const Json& task,
    const std::string& status,
    const std::string& summary,
    const std::vector<std::string>& remaining,
    std::int64_t timestamp) {
  Json result = task;
  Json completed = Json::array();
  if (status == "success") completed.push_back("完成用户请求");
  if (!result["changedPaths"].empty()) {
    completed.push_back("修改 " + std::to_string(result["changedPaths"].size()) + " 个文件");
  }
  result["phase"] = status == "success" ? "finalize" : status == "blocked" ? "blocked" : json_string(result, "phase");
  result["outcome"] = {
      {"status", status},
      {"summary", summary},
      {"completed", completed},
      {"remaining", remaining},
      {"changedPaths", result["changedPaths"]},
      {"timestamp", timestamp},
  };
  result["updatedAt"] = timestamp;
  return result;
}

}  // namespace koda
