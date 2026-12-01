#pragma once

#include <functional>

namespace koda_server {

class KodaServer;

int start(const std::function<void(KodaServer&)>& configure = {});

}  // namespace koda_server
