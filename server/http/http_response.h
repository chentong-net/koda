#pragma once

#include "common/errors.h"
#include "common/util.h"

#include <httplib.h>

namespace koda_server {

using Json = koda::Json;

Json success_json(Json data = Json(nullptr));
Json failure_json(const std::string& code, const std::string& message);
void send_json(httplib::Response& response, int status, const Json& body);
Json parse_json_body(const httplib::Request& request);
int status_for_exception(const std::exception& error);
std::string code_for_exception(const std::exception& error);

}  // namespace koda_server
