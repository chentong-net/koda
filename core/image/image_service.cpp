#include "image_service.h"

#include "../common/errors.h"

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
#include <httplib.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

#include <algorithm>
#include <filesystem>

namespace koda {
namespace {

constexpr std::uintmax_t kMaxBase64ImageBytes = 10 * 1024 * 1024;
constexpr std::uintmax_t kMaxDeepSeekImageBytes = 64 * 1024 * 1024;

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

Json ImageService::platforms() const {
  return {
      {"defaultPlatform", "base64"},
      {"platforms",
       Json::array({
           {{"platform", "base64"}, {"displayName", "Base64"}},
           {{"platform", "deepseek-files"}, {"displayName", "DeepSeek Files API"}},
       })},
  };
}

Json ImageService::prepare(
    const std::optional<std::string>& platform,
    const std::string& path,
    const std::optional<ModelConfig>& model_config) const {
  const auto requested = platform ? trim(*platform) : "";
  const auto image = inspect(path);
  if (!requested.empty() && requested != "base64" && requested != "deepseek-files") {
    return {
        {"adapter", "base64"},
        {"requestedPlatform", requested},
        {"fallback", true},
        {"content", base64_content(image)},
    };
  }
  if (requested.empty() || requested == "base64") {
    return {
        {"adapter", "base64"},
        {"requestedPlatform", requested.empty() ? Json(nullptr) : Json(requested)},
        {"fallback", requested.empty()},
        {"content", base64_content(image)},
    };
  }
  if (!model_config) throw ValidationError("请选择 DeepSeek 模型配置");
  return {
      {"adapter", "deepseek-files"},
      {"requestedPlatform", "deepseek-files"},
      {"fallback", false},
      {"content", deepseek_content(image, *model_config)},
  };
}

ImageService::ImageFile ImageService::inspect(const std::string& path) {
  const auto resolved = fs::absolute(expand_home(path)).lexically_normal();
  std::error_code error;
  if (!fs::is_regular_file(resolved, error) || error) {
    throw NotFoundError("图片路径不存在或不是普通文件");
  }
  const auto size = koda::file_size(resolved);
  if (size > kMaxDeepSeekImageBytes) throw ValidationError("图片超过 64 MB 上限");
  return {
      resolved.filename().generic_string(),
      image_mime(resolved),
      read_binary_file(resolved),
  };
}

Json ImageService::base64_content(const ImageFile& image) {
  if (image.data.size() > kMaxBase64ImageBytes) {
    throw ValidationError("Base64 图片超过 10 MB 上限");
  }
  return {
      {"type", "image_url"},
      {"image_url",
       {{"url", "data:" + image.mime + ";base64," + base64_encode(image.data)}}},
  };
}

Json ImageService::deepseek_content(const ImageFile& image, const ModelConfig& config) {
  if (config.model != "deepseek-flash") {
    throw ValidationError("DeepSeek 图片输入仅支持 deepseek-flash 模型");
  }
  const auto parsed = parse_http_url(config.base_url);
  if (!parsed || parsed->scheme != "https" || parsed->host != "api.deepseek.com") {
    throw ValidationError("DeepSeek Files 仅支持 https://api.deepseek.com 接口");
  }

  httplib::Client client("https://api.deepseek.com:443");
  client.set_connection_timeout(15, 0);
  client.set_read_timeout(120, 0);
  client.set_write_timeout(120, 0);
  client.enable_server_certificate_verification(true);
  httplib::Headers headers;
  if (!trim(config.api_key).empty()) headers.emplace("Authorization", "Bearer " + config.api_key);
  for (const auto& [name, value] : config.headers) {
    const auto normalized = lower_ascii(name);
    if (normalized == "authorization" || normalized == "content-type" ||
        normalized == "content-length") {
      continue;
    }
    headers.emplace(name, value);
  }
  httplib::UploadFormDataItems form;
  form.push_back({"purpose", "user_data", "", ""});
  form.push_back({
      "file",
      std::string(image.data.begin(), image.data.end()),
      image.name,
      image.mime,
  });
  const auto response = client.Post("/files", headers, form);
  if (!response) {
    throw KodaError("无法连接 DeepSeek Files API", 502, "bad_gateway");
  }
  Json payload;
  try {
    payload = Json::parse(response->body);
  } catch (const std::exception&) {
    throw KodaError("DeepSeek Files API 返回格式不合法", 502, "bad_gateway");
  }
  if (response->status < 200 || response->status >= 300) {
    const auto message = json_string(payload.value("error", Json::object()), "message",
                                     "DeepSeek Files API 返回 HTTP " + std::to_string(response->status));
    throw KodaError(message, response->status >= 400 && response->status < 500 ? 422 : 502, "image_error");
  }
  const auto file_id = json_string(payload, "id");
  if (file_id.empty()) throw KodaError("DeepSeek Files API 响应缺少文件 ID", 502, "bad_gateway");
  return {{"type", "file"}, {"file_id", file_id}};
}

}  // namespace koda
