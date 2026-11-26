#pragma once

#include "core.h"
#include "http/http_response.h"

#include <httplib.h>

namespace koda_server {

std::string decoded_match(const httplib::Match& match, std::size_t index);
koda::Session require_session(koda::Core& core, const std::string& session_id);

}  // namespace koda_server
