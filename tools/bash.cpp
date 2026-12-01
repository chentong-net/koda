#include "tools/bash.h"

#include "common/errors.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>

namespace koda::tools {
namespace {

constexpr std::int64_t kDefaultTimeoutMs = 120000;
constexpr std::int64_t kMaxTimeoutMs = 600000;
constexpr std::size_t kMaxCaptureBytes = 1024 * 1024;
constexpr std::int64_t kKillEscalationMs = 3000;

void set_nonblocking(int descriptor) {
  const int flags = ::fcntl(descriptor, F_GETFL, 0);
  if (flags >= 0) ::fcntl(descriptor, F_SETFL, flags | O_NONBLOCK);
}

void terminate_group(pid_t pid, int signal_number) {
  if (pid <= 0) return;
  if (::kill(-pid, signal_number) != 0) {
    (void)::kill(pid, signal_number);
  }
}

void read_available(
    int descriptor,
    std::string& target,
    std::size_t& captured,
    bool& truncated) {
  std::array<char, 8192> buffer{};
  while (true) {
    const auto count = ::read(descriptor, buffer.data(), buffer.size());
    if (count > 0) {
      const auto remaining = kMaxCaptureBytes > captured ? kMaxCaptureBytes - captured : 0;
      const auto kept = std::min<std::size_t>(remaining, static_cast<std::size_t>(count));
      target.append(buffer.data(), kept);
      captured += kept;
      if (kept < static_cast<std::size_t>(count)) truncated = true;
      continue;
    }
    if (count == 0) {
      ::close(descriptor);
      return;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) return;
    ::close(descriptor);
    return;
  }
}

}  // namespace

std::unique_ptr<Tool> bash_tool() {
  return std::make_unique<FunctionTool>(
      "bash",
      "在会话工作目录下执行 POSIX shell 命令，返回退出码、标准输出和标准错误。默认超时 120 秒，最长 600 秒。",
      Json{
          {"type", "object"},
          {"properties",
           {
               {"command", {{"type", "string"}, {"description", "要执行的 shell 命令"}}},
               {"description", {{"type", "string"}, {"description", "命令用途简述"}}},
               {"timeout",
                {{"type", "integer"},
                 {"minimum", 1},
                 {"maximum", kMaxTimeoutMs},
                 {"description", "超时毫秒数"}}},
           }},
          {"required", {"command"}},
          {"additionalProperties", false},
      },
      "bash",
      "command",
      [](const Json& input) {
        return std::vector<std::string>{json_string(input, "command")};
      },
      [](const Json& input) {
        return std::vector<std::string>{json_string(input, "command")};
      },
      [](const Json& input, const ToolContext& context) {
        const auto command = json_string(input, "command");
        if (trim(command).empty()) throw ToolFailure("command 不能为空", "invalid_input");
        const auto timeout_ms = std::min(
            input.value("timeout", kDefaultTimeoutMs), kMaxTimeoutMs);
        if (timeout_ms <= 0) throw ToolFailure("timeout 必须是正整数", "invalid_input");
        context.authorize("bash", {command}, {command});

        int stdout_pipe[2];
        int stderr_pipe[2];
        if (::pipe(stdout_pipe) != 0 || ::pipe(stderr_pipe) != 0) {
          throw ToolFailure("无法创建命令管道", "internal");
        }
        const pid_t pid = ::fork();
        if (pid < 0) {
          throw ToolFailure("无法启动命令进程", "internal");
        }
        if (pid == 0) {
          (void)::setpgid(0, 0);
          (void)::dup2(stdout_pipe[1], STDOUT_FILENO);
          (void)::dup2(stderr_pipe[1], STDERR_FILENO);
          ::close(stdout_pipe[0]);
          ::close(stdout_pipe[1]);
          ::close(stderr_pipe[0]);
          ::close(stderr_pipe[1]);
          if (::chdir(context.directory.c_str()) != 0) _exit(126);
          (void)::setenv("KODA_AGENT", "1", 1);
          ::execl("/bin/sh", "sh", "-c", command.c_str(), static_cast<char*>(nullptr));
          _exit(127);
        }

        ::close(stdout_pipe[1]);
        ::close(stderr_pipe[1]);
        (void)::setpgid(pid, pid);
        set_nonblocking(stdout_pipe[0]);
        set_nonblocking(stderr_pipe[0]);

        const auto started = now_ms();
        const auto deadline = started + timeout_ms;
        std::string stdout_text;
        std::string stderr_text;
        std::size_t captured = 0;
        bool capture_truncated = false;
        bool timed_out = false;
        bool aborted = false;
        bool stdout_open = true;
        bool stderr_open = true;
        bool exited = false;
        int status = 0;

        while (true) {
          if (stdout_open) {
            read_available(stdout_pipe[0], stdout_text, captured, capture_truncated);
            if (::fcntl(stdout_pipe[0], F_GETFD) < 0) stdout_open = false;
          }
          if (stderr_open) {
            read_available(stderr_pipe[0], stderr_text, captured, capture_truncated);
            if (::fcntl(stderr_pipe[0], F_GETFD) < 0) stderr_open = false;
          }
          if (!exited) {
            const auto waited = ::waitpid(pid, &status, WNOHANG);
            if (waited == pid || (waited < 0 && errno == ECHILD)) exited = true;
          }
          if (exited && !stdout_open && !stderr_open) break;
          if (context.cancellation &&
              context.cancellation->load(std::memory_order_acquire)) {
            aborted = true;
          } else if (now_ms() >= deadline) {
            timed_out = true;
          }
          if (aborted || timed_out) {
            terminate_group(pid, SIGTERM);
            const auto escalation = now_ms() + kKillEscalationMs;
            while (now_ms() < escalation) {
              const auto waited = ::waitpid(pid, &status, WNOHANG);
              if (waited == pid || (waited < 0 && errno == ECHILD)) {
                exited = true;
                break;
              }
              std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            if (!exited) {
              terminate_group(pid, SIGKILL);
              (void)::waitpid(pid, &status, 0);
              exited = true;
            }
            break;
          }
          pollfd descriptors[2] = {
              {stdout_pipe[0], POLLIN, 0},
              {stderr_pipe[0], POLLIN, 0},
          };
          (void)::poll(descriptors, 2, 100);
        }

        if (stdout_open) {
          read_available(stdout_pipe[0], stdout_text, captured, capture_truncated);
          ::close(stdout_pipe[0]);
        }
        if (stderr_open) {
          read_available(stderr_pipe[0], stderr_text, captured, capture_truncated);
          ::close(stderr_pipe[0]);
        }
        if (aborted) throw OperationCancelledError("命令已被中断");

        std::string text = "$ " + command + "\n";
        bool failed = timed_out;
        int exit_code = -1;
        if (timed_out) {
          text += "命令超时（超过 " + std::to_string(timeout_ms) + "ms）\n";
        } else if (WIFEXITED(status)) {
          exit_code = WEXITSTATUS(status);
          text += "退出码：" + std::to_string(exit_code) + "\n";
          failed = failed || exit_code != 0;
        } else if (WIFSIGNALED(status)) {
          text += "终止信号：" + std::to_string(WTERMSIG(status)) + "\n";
          failed = true;
        }
        if (!stdout_text.empty()) text += "--- 标准输出 ---\n" + trim(stdout_text) + "\n";
        if (!stderr_text.empty()) text += "--- 标准错误 ---\n" + trim(stderr_text) + "\n";
        if (stdout_text.empty() && stderr_text.empty()) text += "（命令没有产生输出）\n";
        if (capture_truncated) text += "（输出超过 1 MB，读取阶段已截断）";

        Json metadata = {{"effect", "command"}};
        if (failed) metadata["failureKind"] = timed_out ? "timeout" : "command_failed";
        return ToolResult{
            failed ? "error" : "success",
            {
                {"command", command},
                {"exitCode", exit_code},
                {"timedOut", timed_out},
                {"stdout", stdout_text},
                {"stderr", stderr_text},
            },
            Json::array({{{"type", "text"}, {"text", trim(text)}}}),
            failed ? (timed_out ? "命令超时" : "命令退出码非零") : "",
            metadata,
        };
      }
  );
}

}  // namespace koda::tools
