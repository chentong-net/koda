#include "deepseek_files_image_service.h"

#include "../common/errors.h"
#include "../common/util.h"
#include "image_file.h"

#include <string>
#include <utility>

namespace koda {
namespace {

std::string multipart_filename(std::string name) {
  name = replace_all(std::move(name), "\"", "%22");
  name = replace_all(std::move(name), "\r", "%0D");
  return replace_all(std::move(name), "\n", "%0A");
}

std::pair<std::string, std::string> multipart_body(
    const std::string& name,
    const std::string& mime,
    const std::vector<std::uint8_t>& data) {
  const auto boundary = "KodaBoundary" + random_hex(16);
  std::string body;
  body += "--" + boundary + "\r\n";
  body += "Content-Disposition: form-data; name=\"purpose\"\r\n\r\n";
  body += "user_data\r\n";
  body += "--" + boundary + "\r\n";
  body += "Content-Disposition: form-data; name=\"file\"; filename=\"" +
          multipart_filename(name) + "\"\r\n";
  body += "Content-Type: " + mime + "\r\n\r\n";
  body.append(
      reinterpret_cast<const char*>(data.data()),
      data.size());
  body += "\r\n--" + boundary + "--\r\n";
  return {
      std::move(body),
      "multipart/form-data; boundary=" + boundary,
  };
}

}  // namespace

DeepSeekFilesImageService::DeepSeekFilesImageService(
    HttpClientFactory http_client_factory)
    : http_client_factory_(
          normalize_http_client_factory(std::move(http_client_factory))) {}

std::string_view DeepSeekFilesImageService::platform() const noexcept {
  return "deepseek-files";
}

std::string_view DeepSeekFilesImageService::display_name() const noexcept {
  return "DeepSeek Files API";
}

Json DeepSeekFilesImageService::prepare(const ImagePrepareContext& context) const {
  const auto image = inspect_image_file(context.path);
  if (context.model_config == nullptr) {
    throw ValidationError("请选择 DeepSeek 模型配置");
  }
  return upload(image, *context.model_config);
}

Json DeepSeekFilesImageService::upload(
    const ImageFile& image,
    const ModelConfig& config) const {
  if (config.model != "deepseek-flash") {
    throw ValidationError("DeepSeek 图片输入仅支持 deepseek-flash 模型");
  }
  const auto parsed = parse_http_url(config.base_url);
  if (!parsed || parsed->scheme != "https" || parsed->host != "api.deepseek.com") {
    throw ValidationError("DeepSeek Files 仅支持 https://api.deepseek.com 接口");
  }

  HttpHeaders headers = {
      {"Accept", "application/json"},
      {"User-Agent", "Koda/0.1"},
  };
  if (!trim(config.api_key).empty()) {
    headers["Authorization"] = "Bearer " + config.api_key;
  }
  for (const auto& [name, value] : config.headers) {
    const auto normalized = lower_ascii(name);
    if (normalized == "authorization" || normalized == "content-type" ||
        normalized == "content-length") {
      continue;
    }
    headers.emplace(name, value);
  }

  auto [body, content_type] =
      multipart_body(image.name, image.mime, image.data);
  headers["Content-Type"] = std::move(content_type);

  HttpRequest request;
  request.method = "POST";
  request.url = "https://api.deepseek.com:443/files";
  request.headers = std::move(headers);
  request.body = std::move(body);
  request.connection_timeout = std::chrono::seconds(15);
  request.read_timeout = std::chrono::seconds(120);
  request.write_timeout = std::chrono::seconds(120);
  request.verify_tls = true;

  std::string response_body;
  HttpResponse response;
  try {
    auto client = http_client_factory_();
    if (!client) {
      throw HttpClientError(
          HttpClientErrorKind::other,
          "HTTP 客户端工厂返回空实现");
    }
    response = client->send(
        request,
        [&](std::string_view data) {
          response_body.append(data.data(), data.size());
          return true;
        });
  } catch (const HttpClientError& error) {
    throw KodaError(
        "无法连接 DeepSeek Files API：" + std::string(error.what()),
        502,
        "bad_gateway");
  } catch (const std::exception& error) {
    throw KodaError(
        "无法连接 DeepSeek Files API：" + std::string(error.what()),
        502,
        "bad_gateway");
  }
  Json payload;
  try {
    payload = Json::parse(response_body);
  } catch (const std::exception&) {
    throw KodaError("DeepSeek Files API 返回格式不合法", 502, "bad_gateway");
  }
  if (response.status < 200 || response.status >= 300) {
    const auto message = json_string(payload.value("error", Json::object()), "message",
                                     "DeepSeek Files API 返回 HTTP " +
                                         std::to_string(response.status));
    throw KodaError(
        message,
        response.status >= 400 && response.status < 500 ? 422 : 502,
        "image_error");
  }
  const auto file_id = json_string(payload, "id");
  if (file_id.empty()) throw KodaError("DeepSeek Files API 响应缺少文件 ID", 502, "bad_gateway");
  return {{"type", "file"}, {"file_id", file_id}};
}

}  // namespace koda
