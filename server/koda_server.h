#pragma once

#include "app.h"
#include "core.h"

#include <functional>

namespace koda_server {

int start(
    const std::function<void(KodaServer&)>& configure = {},
    koda::CoreOptions core_options = {});

}  // namespace koda_server
