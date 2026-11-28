#pragma once

#include <string>

#include "srf/node.hpp"
#include "srf/simulator/robots/turtlebot/turtlebot.hpp"
#include "srf/time/timer.hpp"

namespace srf::simulator {

// 시뮬레이션 로봇과 srf 토픽을 잇는 접착제 노드 (실제 로봇의 하드웨어 드라이버 자리).
// cmd_vel -> robot.command, 라이다/IMU 측정 -> scan/imu, 바퀴 위치 -> joint_states.
class RobotBridge final : public srf::Node {
 public:
  RobotBridge(srf::Context& context, srf::simulator::TurtleBot& robot);

 private:
  void publish_joint_states();

  srf::simulator::TurtleBot& robot_;
  srf::Timer joint_states_timer_;
};

}  // namespace srf::simulator
