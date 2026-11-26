#pragma once

#include "types.h"

#include <cstdint>

namespace koda {

Json create_task_state(
    const std::string& input,
    std::int64_t timestamp,
    int checkpoint_steps,
    int hard_steps = 0);
Json amend_task(const Json& task, const std::string& input);
Json resume_task(const Json& task);
Json move_task_phase(const Json& task, const std::string& phase);
Json finish_task(
    const Json& task,
    const std::string& status,
    const std::string& summary,
    const std::vector<std::string>& remaining,
    std::int64_t timestamp);

}  // namespace koda
