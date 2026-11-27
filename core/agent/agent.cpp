#include "agent.h"

namespace koda {

const Agent& default_agent() {
  static const Agent agent = {
      "build",
      "默认编码助手，可以读写文件、执行命令并管理任务进度",
      30,
      0,
      {
          {"*", "*", "allow"},
          {"websearch", "*", "allow"},
          {"webfetch", "*", "allow"},
          {"external_directory", "*", "ask"},
          {"read", "**/.koda/**", "deny"},
          {"edit", "**/.koda/**", "deny"},
          {"read", "*.env", "ask"},
          {"read", "*.env.*", "ask"},
          {"edit", "*.env", "ask"},
          {"edit", "*.env.*", "ask"},
          {"bash", "*.env*", "ask"},
          {"bash", "*rm -rf*", "ask"},
          {"bash", "*sudo *", "ask"},
      },
  };
  return agent;
}

const Agent* find_agent(const std::string& id) {
  if (id == default_agent().id) return &default_agent();
  return nullptr;
}

const std::vector<Agent>& all_agents() {
  static const std::vector<Agent> agents = {default_agent()};
  return agents;
}

}  // namespace koda
