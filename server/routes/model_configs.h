#pragma once

#include "core.h"

#include <httplib.h>

namespace koda_server {

void register_model_config_routes(httplib::Server& server, koda::Core& core);

}  // namespace koda_server
