#include "koda_server.h"
#include "tools/builtin.h"

int main() {
  return koda_server::start(koda_server::configure_builtin_tools);
}
