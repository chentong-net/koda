#pragma once

#include "core.h"

#include <functional>

namespace koda_server {

class KodaServer;

int start(
    const std::function<void(KodaServer&)>& configure = {},
    koda::CoreOptions core_options = {});

}  // namespace koda_server
