#include "../common.hpp"

namespace srf::cli {

int topic_list(const Args& args) {
  const std::string robot = robot_address(args);
  srf::App app(nullptr, peer_options(robot, "srf_topic"));
  if (!wait_connected(app.context(), robot)) {
    return 1;
  }
  const auto topics = remote_topics(app.context());
  for (const auto& [topic, type] : topics) {
    std::printf("%-32s %s%s\n", topic.c_str(), type.c_str(), srf::net::find_topic_type(type) ? "" : "  (원격 전송 미지원)");
  }
  return 0;
}

}  // namespace srf::cli
