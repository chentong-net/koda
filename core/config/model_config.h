#pragma once

#include "../common/util.h"
#include "../http/http_client.h"

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace koda {

struct WebCapability {
  std::optional<std::string> provider;
  std::string api_key;
};

struct ModelConfig {
  std::string id;
  std::string name;
  std::string base_url;
  std::string api_key;
  std::string model;
  std::int64_t context_window = 128000;
  std::int64_t max_output_tokens = 8192;
  std::optional<double> temperature;
  std::map<std::string, std::string> headers;
  std::vector<std::string> supported_reasoning_efforts;
  std::int64_t revision = 1;
  std::int64_t created_at = 0;
  std::int64_t updated_at = 0;
  std::int64_t web_timeout_ms = 30000;
  std::int64_t web_max_response_bytes = 8 * 1024 * 1024;
  WebCapability web_search;
  WebCapability web_fetch;
};

struct ModelConfigPatch {
  std::string name;
  std::string base_url;
  std::string model;
  std::int64_t context_window = 0;
  std::int64_t max_output_tokens = 0;
  std::optional<double> temperature;
  bool clear_temperature = false;
  std::optional<std::string> api_key;
  bool clear_api_key = false;
  std::optional<std::map<std::string, std::string>> headers;
  bool clear_headers = false;
  std::vector<std::string> supported_reasoning_efforts;
  std::string web_search_provider;
  std::optional<std::string> web_search_api_key;
  bool clear_web_search_api_key = false;
  std::string web_fetch_provider;
  std::optional<std::string> web_fetch_api_key;
  bool clear_web_fetch_api_key = false;
  std::int64_t web_timeout_ms = 30000;
  std::int64_t web_max_response_bytes = 8 * 1024 * 1024;
};

class ModelConfigStore {
 public:
  explicit ModelConfigStore(fs::path directory);

  void initialize();
  std::vector<ModelConfig> list() const;
  std::optional<ModelConfig> get(const std::string& id) const;
  ModelConfig require(const std::string& id) const;
  ModelConfig first() const;
  ModelConfig create(const ModelConfigPatch& patch);
  ModelConfig update(const std::string& id, const ModelConfigPatch& patch);
  void remove(const std::string& id);

  static Json summary(const ModelConfig& config);
  static Json detail(const ModelConfig& config);

 private:
  fs::path file_for(const std::string& id) const;
  ModelConfig read_file(const fs::path& file) const;
  void write_file(const ModelConfig& config) const;
  static ModelConfig apply_patch(
      const ModelConfigPatch& patch,
      const std::optional<ModelConfig>& current);

  fs::path directory_;
  mutable std::recursive_mutex mutex_;
};

bool is_reasoning_effort(std::string_view value);
const std::vector<std::string>& reasoning_efforts();
Json test_model_connection(
    const std::string& base_url,
    const std::string& api_key,
    const std::map<std::string, std::string>& headers,
    const std::string& model,
    const HttpClientFactory& http_client_factory = {});

}  // namespace koda
