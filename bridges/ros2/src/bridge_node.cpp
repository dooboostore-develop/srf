// 독립 프로세스 모드: SRF 로봇(PeerNetwork)에 피어로 붙어 기본 토픽을 ROS 2와 잇는다.
//   srf_ros2_bridge_node --robot 192.168.0.10:9000 [--namespace /pak] [--name srf_bridge]
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>

#include "srf/app.hpp"
#include "srf/bridges/ros2/ros2_bridge.hpp"

namespace {

std::atomic<bool> running{true};

void usage(const char* program) {
  std::fprintf(stderr,
               "usage: %s --robot HOST:PORT [--namespace NS] [--name NODE] [--token TOKEN]\n"
               "  --robot      SRF 앱의 PeerNetwork 주소 (예: 192.168.0.10:9000)\n"
               "  --namespace  ROS 2 쪽 토픽 접두어 (예: /pak → /pak/scan)\n"
               "  --name       ROS 2 노드 이름 (기본 srf_bridge)\n",
               program);
}

}  // namespace

int main(int argc, char** argv) {
  std::string robot;
  std::string token;
  srf::ros2::Ros2BridgeOptions bridge_options;
  for (int i = 1; i < argc; ++i) {
    const std::string argument = argv[i];
    const bool has_value = i + 1 < argc;
    if (argument == "--robot" && has_value) {
      robot = argv[++i];
    } else if (argument == "--namespace" && has_value) {
      bridge_options.ros_namespace = argv[++i];
    } else if (argument == "--token" && has_value) {
      token = argv[++i];
    } else if (argument == "--name" && has_value) {
      bridge_options.node_name = argv[++i];
    } else if (argument == "--help" || argument == "-h") {
      usage(argv[0]);
      return 0;
    } else {
      usage(argv[0]);
      return 2;
    }
  }
  if (robot.empty()) {
    usage(argv[0]);
    return 2;
  }

  std::signal(SIGINT, [](int) { running = false; });
  std::signal(SIGTERM, [](int) { running = false; });

  srf::Context::Options options;
  options.name = bridge_options.node_name;
  options.network.name = bridge_options.node_name;
  options.network.servers = {robot};
  options.network.token = token;
  srf::App app(nullptr, std::move(options),
               srf::extensions(std::make_unique<srf::ros2::Ros2Bridge>(bridge_options)));
  std::printf("[srf_ros2_bridge] robot=%s namespace='%s'\n", robot.c_str(), bridge_options.ros_namespace.c_str());
  while (running) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  std::printf("[srf_ros2_bridge] 종료\n");
}
