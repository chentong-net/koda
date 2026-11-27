#include "instance_lock.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <string>

namespace koda_server {

InstanceLock::InstanceLock(const std::filesystem::path& file) {
  descriptor_ = ::open(file.c_str(), O_RDWR | O_CREAT, 0600);
  if (descriptor_ < 0) {
    throw std::runtime_error(
        "无法打开 Server 实例锁：" + file.generic_string() + "：" +
        std::strerror(errno));
  }
  if (::flock(descriptor_, LOCK_EX | LOCK_NB) != 0) {
    const auto error = errno;
    ::close(descriptor_);
    descriptor_ = -1;
    if (error == EWOULDBLOCK || error == EAGAIN) {
      throw std::runtime_error(
          "Koda Server 已在运行，数据目录：" + file.parent_path().generic_string());
    }
    throw std::runtime_error(
        "无法锁定 Server 实例：" + file.generic_string() + "：" +
        std::strerror(error));
  }
  if (::fchmod(descriptor_, 0600) != 0) {
    const auto error = errno;
    ::close(descriptor_);
    descriptor_ = -1;
    throw std::runtime_error(
        "无法设置 Server 实例锁权限：" + file.generic_string() + "：" +
        std::strerror(error));
  }
  if (::ftruncate(descriptor_, 0) != 0) {
    const auto error = errno;
    ::close(descriptor_);
    descriptor_ = -1;
    throw std::runtime_error(
        "无法更新 Server 实例锁：" + file.generic_string() + "：" +
        std::strerror(error));
  }
  const auto pid = std::to_string(::getpid()) + "\n";
  if (::pwrite(descriptor_, pid.data(), pid.size(), 0) !=
      static_cast<ssize_t>(pid.size())) {
    const auto error = errno;
    ::close(descriptor_);
    descriptor_ = -1;
    throw std::runtime_error(
        "无法写入 Server 实例锁：" + file.generic_string() + "：" +
        std::strerror(error));
  }
}

InstanceLock::~InstanceLock() {
  if (descriptor_ >= 0) {
    ::close(descriptor_);
  }
}

}  // namespace koda_server
