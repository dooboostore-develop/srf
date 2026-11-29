# navigator — 가벼운 내비게이션 (A* 경로 + 경로 따라가기)

> **한 줄 요약**: `goal_pose`(목표 하나)나 `goal_poses`(여러 목표)를 받아 `map` 위에서 **A\*로 경로**를 만들고, 앞쪽 한 점(lookahead)을 향해 방향을 맞추며 따라갑니다. 결과 속도는 `cmd_vel_nav`로 냅니다. nav2(planner + controller + BT)를 노드 하나로 줄인 최소 버전입니다.

## 언제 쓰나

- nav2 전체([nav2 노드들](nav2/README.md))를 띄우기엔 무거운 작은 로봇·데모에서 **지도 위 한 점으로 가기**가 필요할 때.
- 뷰어에서 "목표 찍기"·"여러 점 경유"·"미리 보기(preview)"를 바로 쓰고 싶을 때.
- 동적 장애물 회피, 복구 행동, 행동 트리가 필요하면 nav2를 쓰세요.

## 동작 그림

```mermaid
flowchart LR
    M["map (래치)"] --> N[navigator]
    G["goal_pose<br/>(PoseStamped)"] --> N
    GS["goal_poses<br/>(Path)"] --> N
    P["preview_goal · preview_goals"] --> N
    C["cancel_goal (Empty)"] --> N
    TF["tf: map → base_footprint"] --> N
    N -- "cmd_vel_nav" --> MUX[twist_mux]
    N -- "plan (래치)" --> V[뷰어]
    N -- "goal_status (래치)" --> V
    N -- "global_costmap/costmap<br/>local_costmap/costmap (래치)" --> V
```

상태 (`goal_status` 문자열):

```mermaid
stateDiagram-v2
    [*] --> map_ready: map 받음 ("map ready")
    map_ready --> following: goal_pose / goal_poses
    map_ready --> preview: preview_goal(s) — 경로만 그림
    following --> aligning: 목표 xy_tolerance 안, 방향이 틀림 ("aligning waypoint")
    aligning --> waypoint_reached: 중간 목표 방향 맞음 → 다음 구간
    waypoint_reached --> following
    aligning --> reached: 마지막 목표 방향 맞음 (정지)
    following --> canceled: cancel_goal
    following --> map_ready: 새 map (경로 버림)
    reached --> following: 새 goal
```

## 동작 원리

### 1. 지도 → 비용 격자

`map`을 받을 때마다 진행 중인 목표를 버리고 격자를 새로 만듭니다.

| 지도 값 | 비용 |
|---|---|
| −1 (모름) | 255 — **지나가지 않음** (지도 안의 아는 곳에서만 주행) |
| ≥ 50 (벽) | 254 — 지나가지 않음 |
| 벽에서 `inflation` m 안 | 거리에 따라 99(벽 바로 옆) → 1(끝) |
| 나머지 | 0 |

크기 0인 지도(map_server `unload_map`)를 받으면 "map unloaded", 형식이 틀리면 "map invalid"로 정지 명령(0)을 냅니다.

### 2. A* 경로

- 시작 = TF `map_frame → robot_frame`, 목표 = 메시지 자세 (`frame_id`가 비었거나 `map_frame`이 아니면 TF로 변환).
- 시작·목표 칸이 막혀 있으면 반경 24칸 안에서 가장 가까운 빈 칸으로 옮깁니다.
- 8방향 이동(대각선은 양옆 칸이 막혔으면 금지 — 모서리 자르기 방지). 칸 비용은 `이동거리 + 0.01 × 팽창값`이라 벽에서 조금 떨어진 길을 선호합니다.
- `goal_poses`는 목표를 차례로 이어 구간마다 계획해 하나의 경로로 합칩니다. 한 구간이라도 실패하면 전체를 거절합니다. 변환할 수 없는 목표는 건너뜁니다.
- 계획 결과는 `plan`(래치)으로 냅니다. `preview_*`는 계획·발행만 하고 움직이지 않습니다.

### 3. 따라가기 (`controller_frequency` Hz)

1. 지금 구간 끝까지 거리가 `xy_tolerance` 안이면:
   - 방향 오차가 `yaw_tolerance` 안 → 중간 목표면 다음 구간("waypoint reached"), 마지막이면 정지("reached").
   - 아니면 제자리 회전 `w = clamp(1.5 × 오차, ±wz_max)` ("aligning waypoint").
2. 아니면 경로에서 가장 가까운 점부터 `lookahead` m 이상 떨어진 첫 점을 목표점으로 잡고, 그 방향과의 오차 `e`로
   - `|e| > 1.2 rad` → 제자리 회전 `w = clamp(1.8e, ±wz_max)`
   - 그 외 → `v = vx_max × max(0.25, 1 − |e|/1.6)`, `w = clamp(1.8e, ±wz_max)`
3. `local_costmap/costmap`(로봇 둘레 `local_costmap_size` m 정사각형, 전역 격자에서 잘라 냄)을 `costmap_period`마다 냅니다.

`cancel_goal`을 받으면 정지 명령과 빈 `plan`을 내고 "canceled"가 됩니다.

## 인터페이스

### 토픽

| 방향 | 기본 이름 (파라미터) | 타입 | QoS |
|---|---|---|---|
| 입력 | `map` (`map_topic`) | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` |
| 입력 | `goal_pose` (`goal_topic`) | `geometry_msgs/PoseStamped` | `QOS_DEFAULT` |
| 입력 | `goal_poses` (`goals_topic`) | `nav_msgs/Path` | `QOS_DEFAULT` |
| 입력 | `preview_goal` (`preview_goal_topic`) | `geometry_msgs/PoseStamped` | `QOS_DEFAULT` |
| 입력 | `preview_goals` (`preview_goals_topic`) | `nav_msgs/Path` | `QOS_DEFAULT` |
| 입력 | `cancel_goal` (`cancel_topic`) | `std_msgs/Empty` | `QOS_DEFAULT` |
| 입력 | `tf`, `tf_static` | `tf2_msgs/TFMessage` | `QOS_TF` / `QOS_TF_STATIC` |
| 출력 | `cmd_vel_nav` (`cmd_vel_topic`) | `geometry_msgs/Twist` | `QOS_COMMAND` |
| 출력 | `plan` (`plan_topic`) | `nav_msgs/Path` | `QOS_LATCHED` |
| 출력 | `goal_status` (`status_topic`) | `std_msgs/String` | `QOS_LATCHED` (바뀔 때만) |
| 출력 | `global_costmap/costmap` (`global_costmap_topic`) | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` |
| 출력 | `local_costmap/costmap` (`local_costmap_topic`) | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` |

빈 `goal_poses`(poses 0개)를 받으면 목표를 지우고 정지합니다 ("no goals").

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `map_topic` 등 토픽 이름 11개 | string | 위 표 | | 생성 시에만 읽음 |
| `map_frame` | string | `"map"` | | |
| `robot_frame` | string | `"base_footprint"` | | |
| `controller_frequency` | double | `20.0` | > 0 | 제어 주기 (Hz, 생성 시) |
| `vx_max` | double | `0.20` | > 0 | 최대 선속도 (m/s) |
| `wz_max` | double | `1.0` | > 0 | 최대 각속도 (rad/s) |
| `lookahead` | double | `0.35` | > 0 | 목표점 거리 (m) |
| `inflation` | double | `0.24` | > 0 | 벽 팽창 반경 (m, 지도 받을 때 적용) |
| `xy_tolerance` | double | `0.20` | > 0 | 도착 거리 (m) |
| `yaw_tolerance` | double | `0.35` | > 0 | 도착 방향 (rad) |
| `local_costmap_size` | double | `4.0` | > 0 | 지역 costmap 한 변 (m) |
| `costmap_period` | double | `0.5` | > 0 | 지역 costmap 발행 주기 (초) |

## 사용 예

```cpp
#include "srf/nodes/navigator.hpp"

nodes.push_back(std::make_unique<srf::nodes::Navigator>(
    context, "navigator",
    std::map<std::string, srf::ParamValue>{{"vx_max", 0.3}, {"inflation", 0.3}}));

// 다른 노드에서 목표 보내기
srf::msgs::PoseStamped goal;
goal.header.frame_id = "map";
goal.pose.position = {2.0, 1.0, 0.0};
goal.pose.orientation = srf::tfmath::from_yaw(1.57);
publish("goal_pose", goal);
```

상태: `navigator.active()`, `path_size()`.

## ROS 2 와 다른 점

- nav2는 planner_server·controller_server·bt_navigator·behavior_server와 액션(`navigate_to_pose`)으로 나뉩니다. 이 노드는 **토픽만으로** 목표를 받고 결과를 `goal_status` 문자열로 알립니다 (액션 아님). 액션이 필요하면 [nav2](nav2/README.md)를 쓰세요.
- 장애물은 **지도에 있는 것만** 피합니다 (라이다를 보지 않음). 실시간 장애물은 [collision_monitor](collision_monitor.md)가 막습니다.
- 헤더 주석은 "pure pursuit"이라고 하지만 실제 제어는 곡률 계산이 아니라 **목표점 방향 오차에 비례한 각속도** + 오차에 따라 줄인 선속도입니다.

## 주의 · 한계

- 모르는 칸(−1)은 지나가지 않으므로 SLAM 중 아직 안 본 곳으로는 계획되지 않습니다.
- 지도가 새로 오면(매핑 중 1초마다 올 수 있음) **진행 중인 목표가 취소**됩니다. 매핑 중 주행에는 [frontier_explorer](frontier_explorer.md) + nav2를 쓰세요.
- 위치(`map → base_footprint` TF)가 없으면 "no map pose (2D Pose Estimate first)"로 거절합니다.
- 후진은 하지 않습니다.

## 관련 문서

- [twist_mux](twist_mux.md) — `cmd_vel_nav`(우선순위 10)와 사람 조종을 섞음
- [cartographer](cartographer.md) · [map_server](map_server.md) — 지도와 위치
- [nav2](nav2/README.md) — 완전한 내비게이션 스택

## 소스 위치

- [`engine/include/srf/nodes/navigator.hpp`](../../../engine/include/srf/nodes/navigator.hpp)
- [`engine/core/nodes/navigator.cpp`](../../../engine/core/nodes/navigator.cpp)
