#pragma once

#include "core.h"

#include <httplib.h>

namespace koda_server {

void stream_session_events(
    koda::Core& core,
    const std::string& session_id,
    std::int64_t after,
    httplib::Response& response);

}  // namespace koda_server
