#pragma once

#include <httplib.h>

namespace koda_server {

void register_agent_routes(httplib::Server& server);

}  // namespace koda_server
