#include <QApplication>
#include <QTimer>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "srf/util/args.hpp"
#include "srf/app.hpp"
#include "srf/msgs.hpp"
#include "srf/nodes/diff_drive_odometry.hpp"
#include "srf/nodes/ekf.hpp"
#include "srf/nodes/robot_state_publisher.hpp"
#include "srf/qos.hpp"
#include "srf/simulator/robots/turtlebot/turtlebot.hpp"
#include "srf/simulator/simulator.hpp"
#include "srf/simulator/simulator_window.hpp"
#include "srf/simulator/worlds/maze_world.hpp"
#include "srf/time/time.hpp"
#include "srf/viz/viz_window.hpp"

// 데모 앱 로컬 ROS 접착제 (코어/에셋 라이브러리에 넣지 않는다).
#include "map_publisher.hpp"
#include "robot_bridge.hpp"

#ifndef SRF_SIMULATOR_URDF
#define SRF_SIMULATOR_URDF "robots/turtlebot/turtlebot.urdf"
#endif

namespace {

std::string read_text(const std::string& path) {
  std::ifstream stream(path);
  if (!stream) {
    return {};
  }
  std::ostringstream buffer;
  buffer << stream.rdbuf();
  return buffer.str();
}

std::vector<bool> ekf_config(std::initializer_list<int> enabled) {
  std::vector<bool> config(15, false);
  for (const int index : enabled) {
    if (index >= 0 && index < 15) {
      config[static_cast<std::size_t>(index)] = true;
    }
  }
  return config;
}

}  // namespace

int main(int argc, char** argv) {
  QApplication application(argc, argv);

  const srf::Args args(argc, argv);
  if (args.help()) {
    std::cout << "usage: srf_simulator [--screenshot PATH] [--screenshot-sim PATH]\n"
                 "                       [--duration SEC] [--headless] [--no-noise]\n"
                 "                       [--pucks N] [--seed N] [--zoom DIST] [--server PORT]\n";
    return 0;
  }
  const bool headless = args.flag("--headless");
  const bool noisy = !args.flag("--no-noise");
  const int pucks = args.get("--pucks", 10);
  const std::uint32_t seed = args.get("--seed", std::uint32_t{42});
  double duration = args.get("--duration", 0.0);
  const double zoom = args.get("--zoom", 0.0);
  const int peer_port = args.get("--server", 0);
  const std::string screenshot = args.get("--screenshot", "");
  const std::string screenshot_sim = args.get("--screenshot-sim", "");
  if (duration <= 0.0) {
    duration = (screenshot.empty() && screenshot_sim.empty() && !headless) ? -1.0 : 4.0;
  }

  auto time_source = std::make_shared<srf::SimulatedTimeSource>();
  srf::Context::Options options;
  options.time_source = time_source;
  options.name = "srf_simulator";
  if (peer_port > 0) {
    options.network.name = "srf_simulator";
    options.network.host = "0.0.0.0";
    options.network.port = static_cast<std::uint16_t>(peer_port);
  }
  srf::App app(nullptr, options);
  if (const auto* peer = app.context().peer_network()) {
    std::printf("[srf] peer listen: 0.0.0.0:%d\n", static_cast<int>(peer->port()));
  }

  auto world = std::make_unique<srf::simulator::MazeWorld>(pucks, seed);
  auto robot_holder = std::make_unique<srf::simulator::TurtleBot>(noisy, seed);
  auto* robot = static_cast<srf::simulator::TurtleBot*>(
      world->add(std::move(robot_holder)));

  const std::string urdf = read_text(SRF_SIMULATOR_URDF);
  if (urdf.empty()) {
    std::cerr << "URDF를 읽지 못했다: " << SRF_SIMULATOR_URDF << "\n";
    return 1;
  }
  srf::simulator::MapPublisher map_publisher(app.context(), world->walls());
  srf::simulator::RobotBridge bridge(app.context(), *robot);
  srf::nodes::RobotStatePublisher robot_state(
      app.context(), "robot_state_publisher",
      std::map<std::string, srf::ParamValue>{{"robot_description", urdf}});
  srf::nodes::DiffDriveOdometry odometry(
      app.context(), "diff_drive_odometry",
      std::map<std::string, srf::ParamValue>{
          {"publish_tf", false},
          {"wheel_radius", srf::simulator::TurtleBot::kWheelRadius},
          {"wheel_separation", srf::simulator::TurtleBot::kWheelSeparation}});
  srf::nodes::Ekf ekf(
      app.context(), "ekf_filter_node",
      std::map<std::string, srf::ParamValue>{
          {"odom0", std::string("odom")},
          {"odom0_config", ekf_config({6, 11})},
          {"imu0", std::string("imu")},
          {"imu0_config", ekf_config({11})},
          {"publish_tf", true}});

  srf::simulator::Simulator simulator(app.context(), *world, *robot);
  srf::simulator::SimulatorWindow sim_window(world->walls(), simulator.snapshots(), bridge);
  srf::viz::VizWindow window(app.context());
  window.set_fixed_frame("map");
  if (zoom > 0.0) {
    window.scene().set_camera_distance(zoom);
    sim_window.view().set_camera_distance(zoom);
  }
  sim_window.resize(740, 860);
  sim_window.move(20, 20);
  window.resize(1100, 860);
  window.move(780, 20);
  sim_window.show();
  window.show();
  bridge.logger().info("Simulator: noisy=%s, pucks=%zu, nodes=%zu",
                       noisy ? "true" : "false", world->pucks().size(),
                       app.context().node_names().size());

  const auto send_twist = [&bridge](double linear, double angular) {
    bridge.publish("cmd_vel",
                   srf::msgs::Twist{{linear, 0.0, 0.0}, {0.0, 0.0, angular}},
                   srf::QOS_COMMAND);
  };
  if (screenshot.empty() && duration <= 0.0) {
    send_twist(0.0, 0.0);
  } else {
    send_twist(0.16, 0.28);
  }
  simulator.start();

  if (!screenshot.empty() || !screenshot_sim.empty()) {
    for (const auto& path_text : {screenshot, screenshot_sim}) {
      if (!path_text.empty()) {
        const std::filesystem::path path(path_text);
        if (path.has_parent_path()) {
          std::filesystem::create_directories(path.parent_path());
        }
      }
    }
    QTimer::singleShot(static_cast<int>(duration * 1000.0), &window, [&] {
      bool saved = true;
      if (!screenshot.empty()) {
        const bool ok = window.save_screenshot(QString::fromStdString(screenshot));
        std::cout << (ok ? "screenshot saved: " : "screenshot failed: ") << screenshot << "\n";
        saved = saved && ok;
      }
      if (!screenshot_sim.empty()) {
        const bool ok = sim_window.save_screenshot(QString::fromStdString(screenshot_sim));
        std::cout << (ok ? "sim screenshot saved: " : "sim screenshot failed: ")
                  << screenshot_sim << "\n";
        saved = saved && ok;
      }
      application.exit(saved ? 0 : 2);
    });
  } else if (duration > 0.0) {
    QTimer::singleShot(static_cast<int>(duration * 1000.0), &application,
                       [&] { application.quit(); });
  }

  const int result = application.exec();
  simulator.stop();
  return result;
}
