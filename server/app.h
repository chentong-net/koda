#pragma once

#include "config/server_config.h"
#include "common/log.h"
#include "core.h"

#include <httplib.h>

namespace koda_server {

class KodaServer {
 public:
  KodaServer(koda::Core& core, ServerConfig config);

  bool bind();
  void run();
  void stop();

 private:
  void configure_http();
  void register_routes();

  koda::Core& core_;
  ServerConfig config_;
  httplib::Server server_;
  koda::Logger logger_;
};

}  // namespace koda_server
