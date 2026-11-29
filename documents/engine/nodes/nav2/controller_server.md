# controller_server — 경로 추종 (속도 내기)

> **한 줄 요약**: `follow_path` 액션으로 경로를 받아 `controller_frequency` 마다 지역 제어기 플러그인으로 속도를 계산해 `cmd_vel` 을 내고, 목표에 닿았는지 · 멈춰 버렸는지를 판정합니다.

## 언제 쓰나

- 계획된 경로를 **실제 바퀴 속도로 바꿔 따라가야** 할 때 (bt_navigator 가 부릅니다).
- 지역 제어기(Pure Pursuit · DWB · MPPI · Rotation Shim 또는 직접 만든 것)를 바꿔 끼우고 싶을 때.

## 동작 그림

```mermaid
flowchart TD
  T["tick (controller_frequency) 대기<br/>최대 200 ms"] --> X{"취소?"}
  X -- 예 --> XS["cmd_vel 0 · NONE '취소'"]
  X -- 아니오 --> PR{"새 goal 도착?"}
  PR -- 예 --> PRS["NONE '새 경로로 바뀌었다'<br/>(정지 명령 없음)"]
  PR -- 아니오 --> C{"local costmap ·<br/>로봇 TF 있나?"}
  C -- 아니오 --> W{"시작 후 startup_wait 이내?"}
  W -- 예 --> T
  W -- 아니오 --> F1["TF_ERROR"]
  C -- 예 --> TP["경로를 costmap 프레임으로 변환<br/>(TF 가 바뀔 때만 다시 계산)"]
  TP --> G{"끝점까지 ≤ xy_goal_tolerance<br/>그리고 |yaw 오차| ≤ yaw_goal_tolerance?"}
  G -- 예 --> OK["cmd_vel 0 · NONE (도착)"]
  G -- 아니오 --> R{"xy 는 안 · yaw 만 밖?"}
  R -- 예 --> ROT["제자리 회전<br/>w = clamp(gain·오차, ±final_rotation_speed)"]
  R -- 아니오 --> PC{"progress_checker 통과?"}
  PC -- 아니오 --> F2["FAILED_TO_MAKE_PROGRESS"]
  PC -- 예 --> PL["plugin.compute_velocity_commands()"]
  PL -- "ControllerError" --> F3["플러그인 코드<br/>(보통 NO_VALID_CONTROL)"]
  PL --> NEAR["끝점 0.6 m 안 · 전진 중이면<br/>v, w 를 max(0.2, d/0.6) 배로"]
  NEAR --> PUB["publish_command"]
  ROT --> PUB
  PUB --> T
```

`publish_command` 안에서 차례로:

```mermaid
flowchart LR
  A["(v, w)"] --> B["속도 제한<br/>speed_limit > 0 이면<br/>절대값: |v| ≤ limit<br/>퍼센트: v × min(1, limit/100)"]
  B --> C["가속 제한<br/>max_*_accel > 0 이면<br/>직전 명령 ± accel·주기"]
  C --> D["cmd_vel 발행"]
  D --> E["local_plan (2 tick 마다)<br/>feedback (4 tick 마다)"]
```

## 동작 원리

1. **플러그인 준비**: `controller_plugins` 의 각 id 마다 `<id>.plugin` 으로 플러그인을 만들고, 서버 레지스트리를 넘긴 뒤(`set_registry`, Rotation Shim 이 primary 를 만들 때 씀) `configure(*this, id)` 합니다.
2. **goal 시작**: `controller_id` 가 비면 `controller_plugins` 의 **첫 번째**를 씁니다. 빈 경로 → `INVALID_PATH`, 경로 프레임을 costmap 프레임으로 바꿀 수 없으면 → `TF_ERROR`.
3. **주기**: 서버 타이머가 `1/controller_frequency` 마다 tick 을 올리고, 실행 루프는 tick 을 기다렸다가 한 번 계산합니다.
4. **로봇 위치 · 속도**: 위치는 local costmap 의 `get_robot_pose()` (costmap 프레임 → `robot_base_frame` TF), 속도는 `odom` 토픽의 `twist`(선속도 x, 각속도 z) 입니다.
5. **도착 판정**: 경로 마지막 점과 로봇의 거리 · yaw 차이로 판정합니다 (goal checker 를 서버에 내장).
6. **최종 회전**: 위치는 들어왔는데 방향만 다르면 플러그인을 부르지 않고 직접 P 제어로 돕니다.
7. **진행 감시 (progress checker)**: 기준 자세에서 `required_movement_radius` 이상 움직이거나 `required_angle` 이상 돌면 기준을 새로 잡습니다. 기준을 잡은 뒤 `movement_time_allowance` 초가 지나도록 그러지 못하면 실패입니다.
8. **속도 제한**: `speed_limit` 토픽(costmap 의 `speed_filter` 가 냄)을 따릅니다. 선속도에만 적용됩니다.

## 인터페이스

### 액션 (서버)

| 이름 | 타입 | goal 수락 |
|---|---|---|
| `follow_path` | `nav2_msgs/FollowPath` | 항상 수락. 수락 순간 진행 중인 goal 은 물러남 |

| goal 필드 | 사용 |
|---|---|
| `path` | 따라갈 경로 (`header.frame_id` 가 비면 costmap 프레임으로 봄) |
| `controller_id` | 플러그인 id (빈 값 = 첫 번째) |
| `goal_checker_id` | **무시** (goal checker 는 하나뿐) |

피드백: `distance_to_goal`(끝점까지 직선 거리), `speed`(낸 선속도).

결과 오류 코드 (`FollowPathResult`): `NONE`=0, `UNKNOWN`=100, `INVALID_CONTROLLER`=101, `TF_ERROR`=102, `INVALID_PATH`=103, `PATIENCE_EXCEEDED`=104(안 씀), `FAILED_TO_MAKE_PROGRESS`=105, `NO_VALID_CONTROL`=106. 실패 시 서버가 `cmd_vel` 0 을 한 번 냅니다.

### 토픽

| 방향 | 이름 (파라미터) | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 | `odom` (`odom_topic`) | `nav_msgs/Odometry` | `QOS_SENSOR_DATA` | 지금 속도 |
| 입력 | `speed_limit` (`speed_limit_topic`) | `nav2_msgs/SpeedLimit` | `QOS_LATCHED` | 0 = 제한 없음 |
| 출력 | `cmd_vel` (`cmd_vel_topic`) | `geometry_msgs/Twist` | `QOS_COMMAND` | 속도 명령 |
| 출력 | `local_plan` (`local_plan_topic`) | `nav_msgs/Path` | `QOS_DEFAULT` | 플러그인이 본 짧은 예상 궤적 |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `controller_plugins` | string[] | `["FollowPath"]` | 비면 안 됨 | 플러그인 id 목록 |
| `<id>.plugin` | string | `"nav2_regulated_pure_pursuit_controller::RegulatedPurePursuitController"` | 레지스트리에 있어야 함 | → [controllers.md](controllers.md) |
| `controller_frequency` | double | `20.0` | > 0 | 계산 주기 (Hz) |
| `odom_topic` | string | `"odom"` | | |
| `cmd_vel_topic` | string | `"cmd_vel"` | | mux 를 쓰면 `cmd_vel_nav` |
| `local_plan_topic` | string | `"local_plan"` | | |
| `speed_limit_topic` | string | `"speed_limit"` | | |
| `final_rotation_gain` | double | `1.5` | > 0 | 최종 회전 P 이득 |
| `final_rotation_speed` | double | `0.8` | > 0 | 최종 회전 최대 각속도 (rad/s) |
| `max_linear_accel` | double | `0.0` | ≥ 0 | 0 = 가속 제한 없음 (m/s²) |
| `max_angular_accel` | double | `0.0` | ≥ 0 | 0 = 가속 제한 없음 (rad/s²) |
| `general_goal_checker.xy_goal_tolerance` | double | `0.25` | > 0 | 도착 거리 (m) |
| `general_goal_checker.yaw_goal_tolerance` | double | `0.25` | > 0 | 도착 각도 (rad) |
| `progress_checker.required_movement_radius` | double | `0.5` | > 0 | 이만큼 움직이면 "진행" (m) |
| `progress_checker.movement_time_allowance` | double | `10.0` | > 0 | 진행 없이 버틸 시간 (s) |
| `progress_checker.required_angle` | double | `0.5` | > 0 | 이만큼 돌아도 "진행" (rad) |
| `startup_wait` | double | `1.0` | ≥ 0 | goal 시작 후 costmap · TF 를 기다려 주는 시간 (s) |

## 사용 예

```cpp
#include "srf/nodes/nav2/controller_server.hpp"

auto controller = std::make_unique<srf::nodes::nav2::ControllerServer>(
    context, *local_costmap, "controller_server",
    std::map<std::string, srf::ParamValue>{
        {"controller_plugins", std::vector<std::string>{"FollowPath"}},
        {"FollowPath.plugin", std::string("nav2_regulated_pure_pursuit_controller::RegulatedPurePursuitController")},
        {"FollowPath.desired_linear_vel", 0.20},
        {"FollowPath.lookahead_dist", 0.35},
        {"cmd_vel_topic", std::string("cmd_vel_nav")},
        {"controller_frequency", 50.0},
        {"general_goal_checker.xy_goal_tolerance", 0.20},
        {"general_goal_checker.yaw_goal_tolerance", 0.35}});
```

액션 없이 같은 스레드에서 끝까지 따라가려면 `controller->follow_path(goal)` (블로킹) 을 부릅니다.

## ROS 2 Nav2 와 같은 점 · 다른 점

- **같다**: 액션 · 오류 코드, `controller_plugins` + `<id>.plugin`, `progress_checker.*` · `general_goal_checker.*` 이름, SpeedLimit 규약(0 = 없음, `percentage`).
- **다르다**:
  - goal checker · progress checker 는 플러그인이 아니라 **서버 안에 하나씩 고정**입니다.
  - 위치는 맞고 각도만 틀릴 때 **서버가 직접 제자리 회전**합니다 (Nav2 는 플러그인이 처리).
  - 끝점 0.6 m 안에서 속도를 줄이는 규칙이 서버에 들어 있습니다 (값 고정).
  - 퍼센트 속도 제한은 "최대 속도의 %"가 아니라 **계산된 선속도의 %** 로 줄입니다. 각속도에는 제한을 걸지 않습니다.
  - 가속 제한(`max_*_accel`)을 서버에서 걸 수 있습니다 (velocity_smoother 를 쓰면 0 으로 둡니다).

## 주의 · 한계

- 새 goal 로 물러날 때는 `cmd_vel` 0 을 내지 않습니다 (곧 새 goal 이 속도를 이어서 내기 때문). 그런데 그 뒤 새 goal 이 바로 실패하면 그 실패에서 0 을 냅니다.
- `odom` 이 오지 않으면 플러그인에 속도 0 이 들어갑니다 (가속 한계를 쓰는 DWB · RPP 회전이 엉뚱해질 수 있음).
- 도착 판정은 **경로 마지막 점** 기준입니다. 경로 끝 yaw 를 목표 yaw 로 맞춰 주는 planner_server 를 쓰지 않으면 각도 판정이 의도와 다를 수 있습니다.

## 관련 문서

- [nav2 개요](README.md) · [controllers.md](controllers.md) · [costmap.md](costmap.md) · [bt_navigator.md](bt_navigator.md)
- [노드 목록](../README.md) — velocity_smoother · collision_monitor · twist_mux

## 소스 위치

- [`engine/include/srf/nodes/nav2/controller_server.hpp`](../../../../engine/include/srf/nodes/nav2/controller_server.hpp)
- [`engine/core/nodes/nav2/controller_server.cpp`](../../../../engine/core/nodes/nav2/controller_server.cpp)
