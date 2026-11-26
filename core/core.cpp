#include "core.h"

#include <nlohmann/json.hpp>
#include <toml.hpp>

namespace koda {

std::string version() {
  const auto document = toml::parse(R"(version = "0.1.0")");
  const auto value = document["version"].value<std::string>().value_or("");
  return nlohmann::json{{"version", value}}.at("version").get<std::string>();
}

}  // namespace koda
