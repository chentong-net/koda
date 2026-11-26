#pragma once

#include <string>
#include <vector>

namespace koda {

struct PermissionRule {
  std::string action;
  std::string resource;
  std::string effect;
};

struct Agent {
  std::string id;
  std::string description;
  int checkpoint_steps = 30;
  int hard_steps = 0;
  std::vector<PermissionRule> permissions;
};

const Agent& default_agent();
const Agent* find_agent(const std::string& id);
const std::vector<Agent>& all_agents();

}  // namespace koda
