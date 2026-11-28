# srf_ros2_bridge — SRF ↔ ROS 2

SRF 토픽과 ROS 2 토픽을 잇는 브리지입니다. SRF 엔진은 ROS를 모릅니다. ROS 2 라이브러리는 이 패키지를 링크한 프로그램에만 들어갑니다.

```
 SRF 앱 ── srf::Extension ── Ros2Bridge ── rclcpp ── ROS 2 노드 (rviz2, nav2, ...)
```

두 가지로 씁니다.

| 방식 | 언제 | 비용 |
|---|---|---|
| **앱 안에서** `srf::App(..., srf::extensions(std::make_unique<Ros2Bridge>()))` | 한 프로세스로 충분할 때 | 직렬화·TCP 없음, 메시지 변환 복사 1번 |
| **독립 프로세스** `srf_ros2_bridge_node --robot HOST:PORT` | 로봇은 ROS 없이 두고 PC에서만 잇고 싶을 때 | PeerNetwork 한 번 더 거침 (loopback ~0.1 ms) |

## 빌드

ROS 2(Lyrical 기준)가 있는 환경에서 이 디렉터리만 빌드합니다. srf 최상위 빌드에는 들어가지 않습니다.

```bash
source /opt/ros/lyrical/setup.bash
cmake -S srf/bridges/ros2 -B build/srf_ros2_bridge -DBUILD_TESTING=ON
cmake --build build/srf_ros2_bridge -j
./build/srf_ros2_bridge/srf_ros2_bridge_test        # 같은 프로세스 안에서 SRF↔ROS 왕복 확인
```

colcon 워크스페이스에 넣어도 됩니다 (`package.xml`이 있습니다). SRF 엔진은 `SRF_ROOT`(기본 `../..`)에서 가져옵니다.

## 앱 안에서

```cpp
#include "srf/app.hpp"
#include "srf/bridges/ros2/ros2_bridge.hpp"

srf::ros2::Ros2BridgeOptions bridge;
bridge.ros_namespace = "/pak";          // ROS 쪽 이름: /pak/scan, /pak/odom ...

srf::App app(create_nodes, options, srf::extensions(std::make_unique<srf::ros2::Ros2Bridge>(bridge)));
```

- 브리지는 노드보다 먼저 시작하므로, 노드가 생성 중에 내는 latched 토픽(`map`, `tf_static`)도 ROS로 갑니다.
- `rclcpp`가 초기화되어 있지 않으면 브리지가 초기화하고(시그널 핸들러는 설치하지 않음) 끝낼 때 정리합니다. 종료는 `App`이 맡습니다.
- CMake: `target_link_libraries(my_app PRIVATE srf::ros2_bridge)` (`add_subdirectory(srf/bridges/ros2)` 또는 colcon).

## 독립 프로세스

```bash
srf_ros2_bridge_node --robot 192.168.0.10:9000 --namespace /pak
ros2 topic echo /pak/scan --qos-reliability best_effort
```

## 기본 토픽 (1단계)

| SRF 토픽 | 타입 | 방향 | QoS (ROS 쪽) |
|---|---|---|---|
| `tf` | `tf2_msgs/TFMessage` | 양방향 | KEEP_LAST 100, reliable |
| `tf_static` | `tf2_msgs/TFMessage` | 양방향 | KEEP_LAST 100, reliable, transient local |
| `scan` | `sensor_msgs/LaserScan` | SRF → ROS | KEEP_LAST 5, best effort |
| `odom` | `nav_msgs/Odometry` | SRF → ROS | KEEP_LAST 10, reliable |
| `imu` | `sensor_msgs/Imu` | SRF → ROS | KEEP_LAST 5, best effort |
| `joint_states` | `sensor_msgs/JointState` | SRF → ROS | KEEP_LAST 10, reliable |
| `map` | `nav_msgs/OccupancyGrid` | SRF → ROS | KEEP_LAST 1, reliable, transient local |
| `cmd_vel` | `geometry_msgs/Twist` | ROS → SRF | KEEP_LAST 1, best effort (어떤 발행자와도 맞음) |

목록은 `Ros2BridgeOptions::topics`로 바꿉니다. 변환할 수 있는 타입은 `Ros2Bridge::supported_types()`입니다 (위 타입 + `nav_msgs/Path`, `geometry_msgs/PoseStamped`, `geometry_msgs/PoseWithCovarianceStamped`, `std_msgs/String`, `std_msgs/Bool`). 없는 타입을 쓰면 `start()`에서 바로 예외가 납니다.

```cpp
bridge.topics.push_back({"goal_pose", "geometry_msgs/PoseStamped", srf::ros2::Direction::RosToSrf, srf::QOS_DEFAULT});
```

## 서비스 · 액션

```cpp
srf::ros2::Ros2BridgeOptions bridge;
bridge.services = {
    {"enable", "std_srvs/SetBool", srf::ros2::Direction::RosToSrf},   // ROS가 부르면 SRF 서비스로
    {"reset_map", "std_srvs/Trigger", srf::ros2::Direction::SrfToRos}, // SRF가 부르면 ROS 서비스로
};
bridge.actions = {
    {"navigate_to_pose", "nav2_msgs/NavigateToPose", srf::ros2::Direction::RosToSrf},  // rviz2 2D Goal Pose → SRF 내비게이션
};
```

- 서비스: `std_srvs/SetBool`, `std_srvs/Trigger` (`Ros2Bridge::supported_services()`). SRF 서비스가 다른 기기에 있으면 PeerNetwork RPC까지 이어집니다.
- 액션: `nav2_msgs/NavigateToPose` — nav2_msgs가 있는 환경에서 빌드했을 때만 (`apt install ros-<distro>-nav2-msgs`). 피드백·결과·취소를 양방향으로 옮깁니다.
- 서비스·액션 콜백은 다른 쪽 응답을 기다리므로 브리지의 ROS 실행기는 스레드 4개(MultiThreadedExecutor)로 돕니다. 응답 대기는 `call_timeout`(기본 5초).

## 동작

- **QoS**: SRF의 기록 깊이(KEEP_LAST N / KEEP_ALL)와 durability(TransientLocal)를 ROS 쪽에 그대로 씁니다. 신뢰성은 SRF에 없는 개념이라 경로마다 정합니다.
- **되돌림 방지 (양방향 토픽)**: ROS에서 받아 SRF에 넣은 메시지는 SRF 쪽에서 다시 ROS로 보내지 않고(같은 객체인지 확인), SRF에서 받아 ROS로 낸 메시지는 발행자 GID로 걸러 SRF로 되돌리지 않습니다. 같은 프로세스의 다른 ROS 노드가 낸 메시지는 정상으로 전달됩니다.
- **시간**: SRF `double` 초 ↔ ROS `builtin_interfaces/Time`.
- **이름**: SRF `scan` → ROS `<namespace>/scan`. 경로마다 `ros_topic`으로 따로 정할 수 있습니다.

## 다음 단계

- QoS 자동 (ROS 발행자 QoS 읽기), 구독자가 있을 때만 잇기
- 서비스·액션 타입 더하기 (지도 저장/불러오기, FollowJointTrajectory)
- 양쪽 그래프를 보고 자동으로 잇는 발견 모드
