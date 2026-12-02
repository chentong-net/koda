#include "model_config.h"

#include "../common/errors.h"
#include "../llm/client.h"

#include <toml.hpp>

#include <algorithm>
#include <chrono>
#include <regex>
#include <set>
#include <sstream>

namespace koda {
namespace {

const std::vector<std::string> kReasoningEfforts = {
    "none", "minimal", "low", "medium", "high", "xhigh", "max"};

bool valid_id(const std::string& id) {
  return std::regex_match(id, std::regex(R"(^[A-Za-z0-9_-]{1,100}$)"));
}

std::string toml_escape(std::string_view value) {
  std::string escaped;
  for (const char ch : value) {
    switch (ch) {
      case '\\':
        escaped += "\\\\";
        break;
      case '"':
        escaped += "\\\"";
        break;
      case '\n':
        escaped += "\\n";
        break;
      case '\r':
        escaped += "\\r";
        break;
      case '\t':
        escaped += "\\t";
        break;
      default:
        escaped.push_back(ch);
    }
  }
  return escaped;
}

std::optional<std::string> string_value(const toml::table& table, std::string_view key) {
  const auto view = table[key];
  return view.value<std::string>();
}

std::int64_t integer_value(
    const toml::table& table,
    std::string_view key,
    std::int64_t fallback) {
  const auto view = table[key];
  const auto value = view.value<std::int64_t>();
  return value.value_or(fallback);
}

std::string provider_or_empty(const WebCapability& capability) {
  return capability.provider.value_or("");
}

bool supported_provider(const std::string& provider) {
  return provider.empty() || provider == "deepseek" || provider == "glm" ||
         provider == "tavily";
}

WebCapability read_capability(const toml::table& table, std::string_view key) {
  WebCapability capability;
  const auto node = table[key];
  if (const auto* capability_table = node.as_table()) {
    capability.provider = string_value(*capability_table, "provider");
    capability.api_key = string_value(*capability_table, "api_key").value_or("");
  }
  return capability;
}

void validate(const ModelConfig& config) {
  if (trim(config.name).empty()) throw ValidationError("配置名称不能为空");
  if (!parse_http_url(config.base_url)) throw ValidationError("模型接口地址必须是合法 HTTP/HTTPS URL");
  if (trim(config.model).empty()) throw ValidationError("模型 ID 不能为空");
  if (config.context_window <= 0) throw ValidationError("上下文窗口必须是正整数");
  if (config.max_output_tokens <= 0) throw ValidationError("输出上限必须是正整数");
  if (config.web_timeout_ms <= 0 || config.web_timeout_ms > 120000) {
    throw ValidationError("联网超时必须在 1 到 120000 毫秒之间");
  }
  if (config.web_max_response_bytes <= 0 ||
      config.web_max_response_bytes > 32 * 1024 * 1024) {
    throw ValidationError("联网响应上限必须在 1 到 33554432 字节之间");
  }
  if (!supported_provider(provider_or_empty(config.web_search)) ||
      !supported_provider(provider_or_empty(config.web_fetch))) {
    throw ValidationError("联网服务商不受支持");
  }
  std::set<std::string> seen;
  for (const auto& effort : config.supported_reasoning_efforts) {
    if (!is_reasoning_effort(effort)) throw ValidationError("思考强度不受支持：" + effort);
    if (!seen.insert(effort).second) throw ValidationError("思考强度重复：" + effort);
  }
}

std::string render_array(const std::vector<std::string>& values) {
  std::ostringstream output;
  output << '[';
  for (std::size_t index = 0; index < values.size(); ++index) {
    if (index > 0) output << ", ";
    output << '"' << toml_escape(values[index]) << '"';
  }
  output << ']';
  return output.str();
}

}  // namespace

ModelConfigStore::ModelConfigStore(fs::path directory) : directory_(std::move(directory)) {}

void ModelConfigStore::initialize() {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  ensure_directory(directory_, 0700);
}

std::vector<ModelConfig> ModelConfigStore::list() const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  std::vector<ModelConfig> result;
  std::error_code error;
  for (const auto& entry : fs::directory_iterator(directory_, error)) {
    if (error || !entry.is_regular_file() || entry.path().extension() != ".toml") continue;
    try {
      auto config = read_file(entry.path());
      if (!trim(config.model).empty()) result.push_back(std::move(config));
    } catch (const std::exception&) {
      // Invalid files are not usable model configurations and are skipped.
    }
  }
  std::sort(result.begin(), result.end(), [](const ModelConfig& left, const ModelConfig& right) {
    if (left.created_at != right.created_at) return left.created_at < right.created_at;
    return left.name < right.name;
  });
  return result;
}

std::optional<ModelConfig> ModelConfigStore::get(const std::string& id) const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (!valid_id(id)) return std::nullopt;
  const auto file = file_for(id);
  std::error_code error;
  if (!fs::is_regular_file(file, error) || error) return std::nullopt;
  auto config = read_file(file);
  if (trim(config.model).empty()) return std::nullopt;
  return config;
}

ModelConfig ModelConfigStore::require(const std::string& id) const {
  const auto config = get(id);
  if (!config) throw NotFoundError("当前会话使用的模型配置已不存在");
  return *config;
}

ModelConfig ModelConfigStore::first() const {
  const auto configs = list();
  if (configs.empty()) throw ValidationError("没有可用的模型配置，请先创建");
  return configs.front();
}

ModelConfig ModelConfigStore::create(const ModelConfigPatch& patch) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  auto config = apply_patch(patch, std::nullopt);
  config.id = random_hex(16);
  validate(config);
  write_file(config);
  return config;
}

ModelConfig ModelConfigStore::update(const std::string& id, const ModelConfigPatch& patch) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  const auto current = require(id);
  auto config = apply_patch(patch, current);
  validate(config);
  write_file(config);
  return config;
}

void ModelConfigStore::remove(const std::string& id) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  (void)require(id);
  std::error_code error;
  fs::remove(file_for(id), error);
  if (error) throw std::runtime_error("删除模型配置失败：" + error.message());
}

Json ModelConfigStore::summary(const ModelConfig& config) {
  return {
      {"id", config.id},
      {"revision", config.revision},
      {"name", config.name},
      {"model", config.model},
      {"contextWindow", config.context_window},
      {"maxOutputTokens", config.max_output_tokens},
      {"supportedReasoningEfforts", config.supported_reasoning_efforts},
      {"hasApiKey", !config.api_key.empty()},
      {"hasExtraHeaders", !config.headers.empty()},
      {"createdAt", config.created_at},
      {"updatedAt", config.updated_at},
  };
}

Json ModelConfigStore::detail(const ModelConfig& config) {
  auto value = summary(config);
  value["baseUrl"] = config.base_url;
  if (config.temperature) value["temperature"] = *config.temperature;
  if (config.web_search.provider) value["webSearchProvider"] = *config.web_search.provider;
  value["hasWebSearchApiKey"] = !config.web_search.api_key.empty();
  if (config.web_fetch.provider) value["webFetchProvider"] = *config.web_fetch.provider;
  value["hasWebFetchApiKey"] = !config.web_fetch.api_key.empty();
  value["webTimeoutMs"] = config.web_timeout_ms;
  value["webMaxResponseBytes"] = config.web_max_response_bytes;
  return value;
}

fs::path ModelConfigStore::file_for(const std::string& id) const {
  if (!valid_id(id)) throw ValidationError("模型配置 ID 不合法");
  return directory_ / (id + ".toml");
}

ModelConfig ModelConfigStore::read_file(const fs::path& file) const {
  toml::table document;
  try {
    document = toml::parse_file(file.string());
  } catch (const std::exception& error) {
    throw ValidationError("无法解析模型配置：" + std::string(error.what()));
  }

  const auto* model = document["model"].as_table();
  if (model == nullptr) throw ValidationError("模型配置缺少 [model]");
  const auto* web = document["web"].as_table();

  ModelConfig config;
  config.id = file.stem().string();
  config.name = string_value(*model, "config_name").value_or("");
  config.base_url = string_value(*model, "base_url").value_or("https://api.openai.com/v1");
  config.api_key = string_value(*model, "api_key").value_or("");
  config.model = string_value(*model, "name").value_or("");
  config.context_window = integer_value(*model, "context_window", 128000);
  config.max_output_tokens = integer_value(*model, "max_output_tokens", 8192);
  if (const auto temperature = model->operator[]("temperature").value<double>()) {
    config.temperature = *temperature;
  }
  if (config.name.empty()) config.name = config.model;

  if (const auto* headers = model->operator[]("headers").as_table()) {
    for (const auto& [key, value] : *headers) {
      if (const auto text = value.value<std::string>()) {
        config.headers[std::string(key.str())] = *text;
      }
    }
  }
  if (const auto* efforts = model->operator[]("supported_reasoning_efforts").as_array()) {
    for (const auto& effort : *efforts) {
      if (const auto text = effort.value<std::string>()) {
        config.supported_reasoning_efforts.push_back(*text);
      }
    }
  }

  const auto* meta = document["meta"].as_table();
  if (meta != nullptr) {
    config.revision = integer_value(*meta, "revision", 1);
    config.created_at = integer_value(*meta, "created_at", 0);
    config.updated_at = integer_value(*meta, "updated_at", 0);
  }

  if (web != nullptr) {
    config.web_timeout_ms = integer_value(*web, "timeout_ms", 30000);
    config.web_max_response_bytes = integer_value(*web, "max_response_bytes", 8 * 1024 * 1024);
    config.web_search = read_capability(*web, "search");
    config.web_fetch = read_capability(*web, "fetch");
  }

  return config;
}

void ModelConfigStore::write_file(const ModelConfig& config) const {
  validate(config);
  std::ostringstream output;
  output << "# Koda 模型配置\n\n";
  output << "[model]\n";
  output << "base_url = \"" << toml_escape(config.base_url) << "\"\n";
  output << "api_key = \"" << toml_escape(config.api_key) << "\"\n";
  output << "name = \"" << toml_escape(config.model) << "\"\n";
  output << "context_window = " << config.context_window << "\n";
  output << "max_output_tokens = " << config.max_output_tokens << "\n";
  if (config.temperature) output << "temperature = " << *config.temperature << "\n";
  output << "config_name = \"" << toml_escape(config.name) << "\"\n";
  output << "supported_reasoning_efforts = "
         << render_array(config.supported_reasoning_efforts) << "\n";
  if (!config.headers.empty()) {
    output << "\n[model.headers]\n";
    for (const auto& [name, value] : config.headers) {
      output << '"' << toml_escape(name) << "\" = \"" << toml_escape(value) << "\"\n";
    }
  }

  output << "\n[web]\n";
  output << "timeout_ms = " << config.web_timeout_ms << "\n";
  output << "max_response_bytes = " << config.web_max_response_bytes << "\n";
  if (config.web_search.provider || !config.web_search.api_key.empty()) {
    output << "\n[web.search]\n";
    if (config.web_search.provider) {
      output << "provider = \"" << toml_escape(*config.web_search.provider) << "\"\n";
    }
    output << "api_key = \"" << toml_escape(config.web_search.api_key) << "\"\n";
  }
  if (config.web_fetch.provider || !config.web_fetch.api_key.empty()) {
    output << "\n[web.fetch]\n";
    if (config.web_fetch.provider) {
      output << "provider = \"" << toml_escape(*config.web_fetch.provider) << "\"\n";
    }
    output << "api_key = \"" << toml_escape(config.web_fetch.api_key) << "\"\n";
  }

  output << "\n[meta]\n";
  output << "revision = " << config.revision << "\n";
  output << "created_at = " << config.created_at << "\n";
  output << "updated_at = " << config.updated_at << "\n";
  write_text_atomic(file_for(config.id), output.str(), 0600);
}

ModelConfig ModelConfigStore::apply_patch(
    const ModelConfigPatch& patch,
    const std::optional<ModelConfig>& current) {
  ModelConfig config = current.value_or(ModelConfig{});
  config.name = patch.name;
  config.base_url = patch.base_url;
  config.model = patch.model;
  config.context_window = patch.context_window;
  config.max_output_tokens = patch.max_output_tokens;
  config.supported_reasoning_efforts = patch.supported_reasoning_efforts;
  config.web_timeout_ms = patch.web_timeout_ms;
  config.web_max_response_bytes = patch.web_max_response_bytes;
  config.web_search.provider = patch.web_search_provider.empty()
                                   ? std::nullopt
                                   : std::optional<std::string>(patch.web_search_provider);
  config.web_fetch.provider = patch.web_fetch_provider.empty()
                                  ? std::nullopt
                                  : std::optional<std::string>(patch.web_fetch_provider);

  if (patch.clear_temperature) {
    config.temperature.reset();
  } else if (patch.temperature) {
    config.temperature = patch.temperature;
  }
  if (patch.clear_api_key) {
    config.api_key.clear();
  } else if (patch.api_key) {
    config.api_key = *patch.api_key;
  }
  if (patch.clear_headers) {
    config.headers.clear();
  } else if (patch.headers) {
    config.headers = *patch.headers;
  }
  if (patch.clear_web_search_api_key) {
    config.web_search.api_key.clear();
  } else if (patch.web_search_api_key) {
    config.web_search.api_key = *patch.web_search_api_key;
  }
  if (patch.clear_web_fetch_api_key) {
    config.web_fetch.api_key.clear();
  } else if (patch.web_fetch_api_key) {
    config.web_fetch.api_key = *patch.web_fetch_api_key;
  }

  config.revision = current ? current->revision + 1 : 1;
  config.created_at = current ? current->created_at : now_ms();
  config.updated_at = now_ms();
  return config;
}

bool is_reasoning_effort(std::string_view value) {
  return std::find(kReasoningEfforts.begin(), kReasoningEfforts.end(), value) !=
         kReasoningEfforts.end();
}

const std::vector<std::string>& reasoning_efforts() {
  return kReasoningEfforts;
}

Json test_model_connection(
    const std::string& base_url,
    const std::string& api_key,
    const std::map<std::string, std::string>& headers,
    const std::string& model,
    const HttpClientFactory& http_client_factory) {
  const auto started = std::chrono::steady_clock::now();
  if (trim(model).empty()) {
    return {{"ok", false}, {"latencyMs", 0}, {"model", model}, {"message", "模型 ID 尚未配置"}};
  }
  try {
    LLMClient client(
        {base_url, api_key, headers, 10, 15},
        http_client_factory);
    LLMRequest request;
    request.model = model;
    request.system = {"你是模型连通性测试。收到用户输入后只回复 OK，不要调用工具。"};
    request.messages = Json::array({
        {{"role", "user"},
         {"content", Json::array({{{"type", "text"}, {"text", "ping"}}})}},
    });
    request.max_output_tokens = 16;
    request.session_id = "koda_model_test";
    client.stream(request, [](const LLMEvent&) { return true; });
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    return {{"ok", true}, {"latencyMs", elapsed}, {"model", model}};
  } catch (const std::exception& error) {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    return {
        {"ok", false},
        {"latencyMs", elapsed},
        {"model", model},
        {"message", error.what()},
    };
  }
}

}  // namespace koda
