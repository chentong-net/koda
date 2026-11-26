#pragma once

#include "projector.h"

namespace koda {

std::size_t estimate_text_tokens(std::string_view text);
std::size_t estimate_user_content_tokens(const Json& content);
std::size_t estimate_request_tokens(
    const std::vector<std::string>& system,
    const Json& messages,
    const Json& tools);
std::vector<Json> select_history_messages(
    const ProjectedState& state,
    std::int64_t baseline_seq);
Json build_llm_messages(const ProjectedState& state, std::int64_t baseline_seq);

}  // namespace koda
