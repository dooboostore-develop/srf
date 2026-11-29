# srf_ros2_bridge — SRF ↔ ROS 2

> **한 줄 요약**: SRF 토픽·서비스·액션을 ROS 2 와 잇는 브리지. SRF 엔진은 ROS 를 모르고, ROS 2 라이브러리는 이 패키지를 링크한 프로그램에만 들어갑니다.

## 언제 쓰나

- SRF 로봇을 **rviz2 · rosbag2 · `ros2 topic`** 같은 ROS 2 도구로 보고 싶을 때
- rviz2 의 **2D Goal Pose** 로 SRF 내비게이션을 움직이고 싶을 때 (액션 브리지)
- ROS 2 노드(nav2 등)와 SRF 노드를 섞어 쓸 때

ROS 2 가 없어도 되는 일(보기·녹화·조작)은 SRF 자체 도구로 됩니다: [viz](../viz/README.md), [srf 명령](../tools/srf-cli.md).

## 그림

```mermaid
flowchart LR
  subgraph A["① 앱 안에서 (한 프로세스)"]
    direction LR
    N1["SRF 노드들"] -- "토픽 (복사 1번)" --> X1["Ros2Bridge<br/>(srf::Extension)"]
  end
  subgraph B["② 독립 프로세스 (PC)"]
    direction LR
    X2["srf_ros2_bridge_node<br/>= App + Ros2Bridge"]
  end
  ROBOT["로봇 SRF 앱<br/>(ROS 없음, --port 9000)"] -- "PeerNetwork (TCP)" --> X2
  X1 -- "rclcpp / DDS" --> ROS["ROS 2<br/>rviz2 · nav2 · ros2 CLI"]
  X2 -- "rclcpp / DDS" --> ROS
```

| 방식 | 언제 | 비용 |
|---|---|---|
| **앱 안에서** `srf::App(..., srf::extensions(std::make_unique<Ros2Bridge>()))` | 한 프로세스로 충분할 때 | 직렬화·TCP 없음, 메시지 변환 복사 1번 |
| **독립 프로세스** `srf_ros2_bridge_node --robot HOST:PORT` | 로봇은 ROS 없이 두고 PC 에서만 잇고 싶을 때 | PeerNetwork 를 한 번 더 거침 (loopback ~0.1 ms) |

## 빌드

ROS 2(Lyrical 기준)가 있는 환경에서 **이 디렉터리만** 빌드합니다. srf 최상위 빌드(`cmake -S srf`)에는 들어가지 않습니다 (`ament_cmake` 가 필요하기 때문).

```bash
source /opt/ros/lyrical/setup.bash
cmake -S srf/bridges/ros2 -B build/srf_ros2_bridge -DBUILD_TESTING=ON
cmake --build build/srf_ros2_bridge -j
./build/srf_ros2_bridge/srf_ros2_bridge_test        # 같은 프로세스 안에서 SRF↔ROS 왕복 확인
```

- colcon 워크스페이스에 넣어도 됩니다 (`package.xml`, 패키지 이름 `srf_ros2_bridge`). SRF 엔진은 CMake 변수 `SRF_ROOT`(기본 `../..`)에서 가져옵니다.
- `nav2_msgs` 가 있으면 `NavigateToPose` 액션 브리지가 같이 빌드됩니다 (`apt install ros-<distro>-nav2-msgs`). 없으면 액션 없이 빌드되고 CMake 가 그렇게 알려 줍니다.

## 사용법

### ① 앱 안에서

```cpp
#include "srf/app.hpp"
#include "srf/bridges/ros2/ros2_bridge.hpp"

srf::ros2::Ros2BridgeOptions bridge;
bridge.ros_namespace = "/pak";          // ROS 쪽 이름: /pak/scan, /pak/odom ...

srf::App app(create_nodes, options, srf::extensions(std::make_unique<srf::ros2::Ros2Bridge>(bridge)));
```

```cmake
target_link_libraries(my_app PRIVATE srf::ros2_bridge)   # add_subdirectory(srf/bridges/ros2) 또는 colcon
```

- 브리지는 노드보다 먼저 시작하므로, 노드가 생성 중에 내는 latched 토픽(`map`, `tf_static`)도 ROS 로 갑니다.
- `rclcpp` 가 초기화되어 있지 않으면 브리지가 초기화하고(시그널 핸들러는 설치하지 않음) 끝낼 때 정리합니다. 종료는 `App` 이 맡습니다.

### ② 독립 프로세스

```bash
srf_ros2_bridge_node --robot 192.168.0.10:9000 --namespace /pak
ros2 topic echo /pak/scan --qos-reliability best_effort
```

| 옵션 | 뜻 |
|---|---|
| `--robot HOST:PORT` | **필수.** SRF 앱의 PeerNetwork 주소 |
| `--namespace NS` | ROS 2 쪽 토픽 접두어 (`/pak` → `/pak/scan`) |
| `--name NODE` | ROS 2 노드 이름 (기본 `srf_bridge`) |
| `--token TOKEN` | 로봇이 토큰 인증을 걸었을 때 |
| `-h`, `--help` | 사용법 |

- 독립 프로세스는 **기본 토픽 목록**(아래 표)만 잇습니다. 서비스·액션·토픽 추가는 옵션이 없으니 ① 방식(코드)으로 씁니다.
- 이 실행 파일은 `srf` 명령과 달리 `SRF_ROBOT` / `SRF_TOKEN` 환경 변수를 읽지 않습니다.

### 기본 토픽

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

목록은 `Ros2BridgeOptions::topics` 로 바꿉니다. 변환할 수 있는 타입은 `Ros2Bridge::supported_types()` 입니다 (위 타입 + `nav_msgs/Path`, `geometry_msgs/PoseStamped`, `geometry_msgs/PoseWithCovarianceStamped`, `std_msgs/String`, `std_msgs/Bool`). 없는 타입을 쓰면 `start()` 에서 바로 예외가 납니다.

```cpp
bridge.topics.push_back({"goal_pose", "geometry_msgs/PoseStamped", srf::ros2::Direction::RosToSrf, srf::QOS_DEFAULT});
```

`TopicRoute` 필드: `topic`(SRF 이름) · `type` · `direction`(`SrfToRos` / `RosToSrf` / `Both`) · `qos` · `reliability`(`Reliable` / `BestEffort`) · `ros_topic`(비우면 `ros_namespace + "/" + topic`).

### 서비스 · 액션

```cpp
srf::ros2::Ros2BridgeOptions bridge;
bridge.services = {
    {"enable", "std_srvs/SetBool", srf::ros2::Direction::RosToSrf},   // ROS 가 부르면 SRF 서비스로
    {"reset_map", "std_srvs/Trigger", srf::ros2::Direction::SrfToRos}, // SRF 가 부르면 ROS 서비스로
};
bridge.actions = {
    {"navigate_to_pose", "nav2_msgs/NavigateToPose", srf::ros2::Direction::RosToSrf},  // rviz2 2D Goal Pose → SRF 내비게이션
};
```

- 서비스: `std_srvs/SetBool`, `std_srvs/Trigger` (`Ros2Bridge::supported_services()`). SRF 서비스가 다른 기기에 있으면 PeerNetwork RPC 까지 이어집니다.
- 액션: `nav2_msgs/NavigateToPose` (`supported_actions()`) — nav2_msgs 가 있는 환경에서 빌드했을 때만. 피드백·결과·취소를 양방향으로 옮깁니다.
- 서비스·액션 콜백은 다른 쪽 응답을 기다리므로 브리지의 ROS 실행기는 스레드 4개(MultiThreadedExecutor)로 돕니다. 응답 대기는 `call_timeout`(기본 5초).

```mermaid
sequenceDiagram
  participant RV as rviz2 (2D Goal Pose)
  participant BR as Ros2Bridge
  participant NAV as SRF navigate_to_pose
  RV->>BR: goal (nav2_msgs/NavigateToPose)
  BR->>NAV: SRF 액션 goal
  NAV-->>BR: feedback …
  BR-->>RV: feedback …
  RV->>BR: cancel (선택)
  BR->>NAV: cancel
  NAV-->>BR: result
  BR-->>RV: result
```

## 구조 · 동작 원리

- **QoS**: SRF 의 기록 깊이(KEEP_LAST N / KEEP_ALL)와 durability(TransientLocal)를 ROS 쪽에 그대로 씁니다. 신뢰성(reliable/best effort)은 SRF 에 없는 개념이라 경로마다 정합니다.
- **되돌림 방지 (양방향 토픽)**: ROS 에서 받아 SRF 에 넣은 메시지는 SRF 쪽에서 다시 ROS 로 보내지 않고(같은 객체인지 확인), SRF 에서 받아 ROS 로 낸 메시지는 발행자 GID 로 걸러 SRF 로 되돌리지 않습니다. 같은 프로세스의 다른 ROS 노드가 낸 메시지는 정상으로 전달됩니다.
- **시간**: SRF `double` 초 ↔ ROS `builtin_interfaces/Time`.
- **이름**: SRF `scan` → ROS `<namespace>/scan`. 경로마다 `ros_topic` / `ros_name` 으로 따로 정할 수 있습니다.
- **헤더 분리**: `ros2_bridge.hpp` 는 rclcpp 를 포함하지 않습니다. 앱 코드는 ROS 헤더 없이 컴파일되고, 링크할 때만 ROS 라이브러리가 붙습니다.

## 확장하기

- 새 메시지 타입: `src/ros2_bridge.cpp` 의 `table()` 에 `entry<SRF타입, ROS타입>()` 한 줄 + `src/convert.hpp` 에 변환 함수.
- 새 서비스·액션 타입: 같은 파일의 `service_table()` / `action_table()`.

## 주의 · 한계

- 토픽 QoS 를 ROS 발행자에서 읽어 오지 않습니다 (경로마다 직접 지정).
- 구독자가 없어도 경로를 항상 잇습니다.
- 서비스는 `SetBool` / `Trigger`, 액션은 `NavigateToPose` 만 있습니다.
- 다음 단계 후보: QoS 자동, 구독자가 있을 때만 잇기, 지도 저장/불러오기·FollowJointTrajectory 타입, 양쪽 그래프를 보고 자동으로 잇는 발견 모드.

## 관련 문서

- [브리지 목록](README.md)
- [피어 네트워크](../peer-network.md) — 독립 프로세스 모드가 로봇에 붙는 방법
- [엔진 개념](../engine/README.md) — Extension, QoS

## 소스 위치

- `bridges/ros2/include/srf/bridges/ros2/ros2_bridge.hpp` — 옵션·경로 정의 (rclcpp 없음)
- `bridges/ros2/src/ros2_bridge.cpp` — 변환 표, 토픽·서비스·액션 잇기
- `bridges/ros2/src/convert.hpp` — SRF ↔ ROS 메시지 변환
- `bridges/ros2/src/bridge_node.cpp` — `srf_ros2_bridge_node`
- `bridges/ros2/test/test_ros2_bridge.cpp` — 왕복 테스트
