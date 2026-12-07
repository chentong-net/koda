#include "image_file.h"

#include "../common/errors.h"
#include "../common/util.h"

#include <filesystem>

namespace koda {
namespace {

constexpr std::uintmax_t kMaxImageBytes = 64 * 1024 * 1024;

std::string image_mime(const fs::path& path) {
  const auto extension = lower_ascii(path.extension().string());
  if (extension == ".png") return "image/png";
  if (extension == ".jpg" || extension == ".jpeg") return "image/jpeg";
  if (extension == ".gif") return "image/gif";
  if (extension == ".webp") return "image/webp";
  if (extension == ".bmp") return "image/bmp";
  throw ValidationError("不支持的图片格式");
}

}  // namespace

ImageFile inspect_image_file(const std::string& path) {
  const auto resolved = fs::absolute(expand_home(path)).lexically_normal();
  std::error_code error;
  if (!fs::is_regular_file(resolved, error) || error) {
    throw NotFoundError("图片路径不存在或不是普通文件");
  }
  const auto size = koda::file_size(resolved);
  if (size > kMaxImageBytes) throw ValidationError("图片超过 64 MB 上限");
  return {
      resolved.filename().generic_string(),
      image_mime(resolved),
      read_binary_file(resolved),
  };
}

}  // namespace koda
