#pragma once

#include <memory>
#include <string>
#include <vector>

#include "srf/extension.hpp"
#include "srf/qos.hpp"

// 이 헤더는 rclcpp를 포함하지 않는다. ROS 2 라이브러리는 srf::ros2_bridge를 링크할 때만 붙는다.
namespace srf::ros2 {

enum class Direction {
  SrfToRos,  // SRF 발행 → ROS 2 토픽
  RosToSrf,  // ROS 2 발행 → SRF 토픽
  Both,      // 양방향. 브리지가 넘긴 메시지는 되돌려 보내지 않는다
};

// ROS 2 쪽 신뢰성. SRF에는 이 구분이 없다 (프로세스 안은 큐, 프로세스 사이는 TCP).
enum class Reliability { Reliable, BestEffort };

struct TopicRoute {
  std::string topic;  // SRF 토픽 이름 (예: "scan")
  std::string type;   // SRF 메시지 이름 (예: "sensor_msgs/LaserScan")
  Direction direction = Direction::SrfToRos;
  QoS qos = QOS_DEFAULT;  // 양쪽에 같은 기록 깊이(KEEP_LAST/KEEP_ALL)와 durability를 쓴다
  Reliability reliability = Reliability::Reliable;
  std::string ros_topic;  // 비우면 ros_namespace + "/" + topic
};

// 1단계 고정 목록: tf, tf_static(양방향), scan, odom, imu, joint_states, map(SRF→ROS), cmd_vel(ROS→SRF).
[[nodiscard]] std::vector<TopicRoute> default_topics();

// 서비스 잇기. direction:
//   RosToSrf — ROS 클라이언트가 부르면 SRF 서비스(로컬 또는 PeerNetwork 너머)로 넘긴다
//   SrfToRos — SRF 코드가 부르면 ROS 서비스로 넘긴다
// type: "std_srvs/SetBool", "std_srvs/Trigger" (Ros2Bridge::supported_services())
struct ServiceRoute {
  std::string name;  // SRF 서비스 이름
  std::string type;
  Direction direction = Direction::RosToSrf;
  std::string ros_name;  // 비우면 ros_namespace + "/" + name
};

// 액션 잇기 (방향은 서비스와 같다). type: "nav2_msgs/NavigateToPose" — nav2_msgs가 있는 환경에서 빌드했을 때.
//   RosToSrf: rviz2의 2D Goal Pose 같은 ROS 액션 클라이언트 → SRF 내비게이션
//   SrfToRos: SRF가 보내는 goal → ROS nav2
struct ActionRoute {
  std::string name;  // SRF 액션 이름 (예: "navigate_to_pose")
  std::string type;
  Direction direction = Direction::RosToSrf;
  std::string ros_name;
};

struct Ros2BridgeOptions {
  std::string node_name = "srf_bridge";
  std::string ros_namespace;  // 예: "/pak" → "/pak/scan"
  std::vector<TopicRoute> topics = default_topics();
  std::vector<ServiceRoute> services;  // 기본은 없음 (필요한 것만 연다)
  std::vector<ActionRoute> actions;
  double call_timeout = 5.0;  // 서비스 호출 · 액션 응답 대기 (초)
};

// SRF ↔ ROS 2 토픽 브리지.
//   - SRF 앱 안에서: srf::App app(create, options, srf::extensions(std::make_unique<Ros2Bridge>()));
//   - 독립 프로세스: srf_ros2_bridge_node --robot <host>:<port>
// rclcpp가 아직 초기화되지 않았으면 직접 초기화하고(시그널 핸들러는 설치하지 않는다), 끝낼 때 정리한다.
class Ros2Bridge final : public srf::Extension {
 public:
  explicit Ros2Bridge(Ros2BridgeOptions options = {});
  ~Ros2Bridge() override;

  Ros2Bridge(const Ros2Bridge&) = delete;
  Ros2Bridge& operator=(const Ros2Bridge&) = delete;

  void start(Context& context) override;
  void shutdown() override;

  // 변환할 수 있는 SRF 메시지 이름 (TopicRoute::type에 쓸 수 있는 값).
  [[nodiscard]] static std::vector<std::string> supported_types();
  [[nodiscard]] static std::vector<std::string> supported_services();
  [[nodiscard]] static std::vector<std::string> supported_actions();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace srf::ros2
