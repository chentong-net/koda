#include "koda_server.h"

#include "app.h"
#include "common/util.h"
#include "config/instance_lock.h"
#include "config/server_config.h"
#include "core.h"

#include <signal.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
#include <utility>

namespace koda_server {
namespace {

volatile sig_atomic_t stop_requested = 0;

void request_stop(int) {
  stop_requested = 1;
}

}  // namespace

int start(
    const std::function<void(KodaServer&)>& configure,
    koda::CoreOptions core_options) {
  stop_requested = 0;
  try {
    const auto working_directory = std::filesystem::current_path();
    const auto config = load_server_config(working_directory);
    auto logger = koda::create_logger("server.start");

    const auto paths = koda::AppPaths::fixed();
    koda::ensure_directory(paths.state, 0700);
    InstanceLock instance_lock(paths.state / "server.lock");
    koda::Core core(std::move(core_options));
    core.initialize();
    KodaServer server(core, config);
    if (configure) configure(server);
    if (!server.bind()) {
      core.shutdown();
      return 1;
    }

    struct sigaction action {};
    action.sa_handler = request_stop;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);

    std::atomic<bool> running{true};
    std::thread server_thread([&] {
      server.run();
      running.store(false, std::memory_order_release);
    });

    while (running.load(std::memory_order_acquire)) {
      if (stop_requested != 0) {
        logger.info("收到退出信号");
        server.stop();
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    running.store(false, std::memory_order_release);
    server.stop();
    if (server_thread.joinable()) server_thread.join();
    core.shutdown();
    logger.info("Koda Server 已退出");
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "Koda Server 启动失败：" << error.what() << '\n';
    return 1;
  }
}

}  // namespace koda_server
