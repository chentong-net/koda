#include "route_utils.h"

namespace koda_server {

std::string decoded_match(const httplib::Match& match, std::size_t index) {
  return koda::percent_decode(match[index].str());
}

koda::Session require_session(koda::Core& core, const std::string& session_id) {
  const auto session = core.sessions().get(session_id);
  if (!session) throw koda::NotFoundError("会话不存在");
  return *session;
}

}  // namespace koda_server
