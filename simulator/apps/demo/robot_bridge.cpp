#include "robot_bridge.hpp"

#include <utility>

#include "srf/msgs.hpp"
#include "srf/qos.hpp"
#include "srf/tf/tf_ros.hpp"

namespace srf::simulator {

RobotBridge::RobotBridge(srf::Context& context, srf::simulator::TurtleBot& robot)
    : Node(context, "RobotBridge"), robot_(robot) {
  robot_.set_scan_callback(
      [this](const srf::msgs::LaserScan& scan) { publish("scan", scan, srf::QOS_SENSOR_DATA); });
  robot_.set_imu_callback([this](const srf::msgs::Imu& imu) { publish("imu", imu, srf::QOS_SENSOR_DATA); });
  subscribe<srf::msgs::Twist>(
      "cmd_vel", [this](const srf::msgs::Twist& twist) { robot_.set_command(twist); }, srf::QOS_COMMAND);
  joint_states_timer_ = create_timer(0.02, [this] { publish_joint_states(); });
}

void RobotBridge::publish_joint_states() {
  const auto positions = robot_.joint_positions();
  if (positions.empty()) {
    return;
  }
  srf::msgs::JointState state;
  state.header.stamp = now();
  state.name.reserve(positions.size());
  state.position.reserve(positions.size());
  for (const auto& [name, position] : positions) {
    state.name.push_back(name);
    state.position.push_back(position);
  }
  publish(srf::JOINT_STATES_TOPIC_NAME, std::move(state));
}

}  // namespace srf::simulator
