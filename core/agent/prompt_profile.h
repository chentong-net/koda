#pragma once

#include "../common/util.h"

#include <cstdint>
#include <optional>
#include <mutex>
#include <string>
#include <vector>

namespace koda {

struct PromptProfileDraft {
  std::string name;
  std::optional<std::string> description;
  std::string system_prompt;
  std::string compaction_system_prompt;
  std::vector<std::string> compaction_headings;
};

struct PromptProfile {
  std::string id;
  std::string name;
  std::optional<std::string> description;
  std::string system_prompt;
  std::string compaction_system_prompt;
  std::vector<std::string> compaction_headings;
  std::int64_t created_at = 0;
  std::int64_t updated_at = 0;
};

class PromptProfileStore {
 public:
  explicit PromptProfileStore(fs::path directory);

  void initialize() const;
  std::vector<PromptProfile> list() const;
  std::optional<PromptProfile> get(const std::string& id) const;
  PromptProfile require(const std::string& id) const;
  PromptProfile create(const PromptProfileDraft& draft) const;
  PromptProfile update(const std::string& id, const PromptProfileDraft& draft) const;
  void remove(const std::string& id) const;

  static Json summary(const PromptProfile& profile);
  static Json detail(const PromptProfile& profile);

 private:
  static const PromptProfile& builtin();
  static void validate(const PromptProfile& profile);
  PromptProfile read_file(const fs::path& file) const;
  void write_file(const PromptProfile& profile) const;

  fs::path directory_;
  mutable std::recursive_mutex mutex_;
};

const std::string& builtin_prompt_profile_id();

}  // namespace koda
