#include "context.h"

#include "../common/log.h"

#include <ctime>

namespace koda {
namespace {

auto logger = create_logger("session.context");

}  // namespace

SystemContextResult SystemContextManager::ensure(
    const std::shared_ptr<SessionHandle>& handle) const {
  const auto state = handle->snapshot();
  const auto values = sample(state.session);
  const auto existing = handle->read_context();
  if (!existing) {
    PersistedContext context;
    context.epoch = 1;
    context.baseline = render(values);
    context.last_seen = values;
    context.baseline_seq = state.last_seq;
    handle->save_context(context);
    logger.info("已建立上下文周期", {
        {"sessionID", state.session.id},
        {"epoch", context.epoch},
        {"baselineSeq", context.baseline_seq},
    });
    return {context.baseline, context.baseline_seq, {}};
  }

  PersistedContext updated = *existing;
  std::vector<std::string> updates;
  for (const auto& [key, value] : values.items()) {
    if (updated.last_seen.contains(key) && updated.last_seen[key] == value) continue;
    std::string text = "[上下文更新] 以下信息已发生变化，请以本节内容为准，忽略此前同一主题的旧值。\n\n";
    if (key == "environment") {
      text += render({{"environment", value}, {"date", values["date"]}});
    } else if (key == "date") {
      text += "## 当前日期\n今天是 " + value.get<std::string>() + "。";
    }
    handle->append({
        {"type", "context.updated"},
        {"timestamp", now_ms()},
        {"messageID", new_id("msg")},
        {"text", text},
    });
    updated.last_seen[key] = value;
    updates.push_back(std::move(text));
  }
  if (!updates.empty()) handle->save_context(updated);
  return {updated.baseline, updated.baseline_seq, updates};
}

SystemContextResult SystemContextManager::replace(
    const std::shared_ptr<SessionHandle>& handle) const {
  const auto state = handle->snapshot();
  const auto previous = handle->read_context();
  const auto values = sample(state.session);
  PersistedContext context;
  context.epoch = previous ? previous->epoch + 1 : 1;
  context.baseline = render(values);
  context.last_seen = values;
  context.baseline_seq = state.last_seq;
  handle->save_context(context);
  logger.info("已重建上下文周期", {
      {"sessionID", state.session.id},
      {"epoch", context.epoch},
      {"baselineSeq", context.baseline_seq},
  });
  return {context.baseline, context.baseline_seq, {}};
}

Json SystemContextManager::sample(const Session& session) {
  return {
      {"environment",
       {
           {"directory", session.directory},
           {"platform", "macOS/POSIX"},
           {"architecture", sizeof(void*) == 8 ? "64-bit" : "32-bit"},
           {"home", default_home_dir().generic_string()},
       }},
      {"date", current_date()},
  };
}

std::string SystemContextManager::render(const Json& values) {
  const auto& environment = values["environment"];
  return "# 当前场景\n\n" + std::string("## 运行环境\n") +
         "工作目录：" + json_string(environment, "directory") + "\n" +
         "操作系统：" + json_string(environment, "platform") + " (" +
         json_string(environment, "architecture") + ")\n" +
         "用户主目录：" + json_string(environment, "home") + "\n" +
         "所有工具的相对路径都以工作目录为基准。\n\n" +
         "## 当前日期\n今天是 " + json_string(values, "date") + "。";
}

std::string SystemContextManager::current_date() {
  const auto now = std::time(nullptr);
  std::tm tm{};
  localtime_r(&now, &tm);
  char buffer[16];
  std::strftime(buffer, sizeof(buffer), "%Y-%m-%d", &tm);
  return buffer;
}

}  // namespace koda
