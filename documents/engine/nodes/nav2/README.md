# nav2 — 자율 주행 스택

> **한 줄 요약**: 지도 위 목표 자세 하나(`navigate_to_pose`)를 받으면 **경로를 계획하고(planner) · 따라가며 속도를 내고(controller) · 막히면 회복(behavior)** 하는 노드 묶음입니다. ROS 2 Nav2 와 같은 액션 이름 · 메시지 · 플러그인 이름을 씁니다.

## 언제 쓰나

- 로봇이 **지도(map) 위의 좌표로 스스로 이동**해야 할 때 ("충전대로 가", "A 지점 → B 지점 → C 지점").
- 경로 계획 알고리즘(Navfn / Theta\* / Smac)이나 경로 추종 알고리즘(Pure Pursuit / DWB / MPPI)을 **골라 쓰거나 직접 만든 것으로 바꾸고** 싶을 때.
- 지도에 **들어가면 안 되는 구역(keepout)** · **천천히 가야 하는 구역(speed)** 을 그려 두고 주행에 반영하고 싶을 때.

> 더 단순한 대안: A\* + Pure Pursuit 하나로 된 `srf::nodes::Navigator` 노드도 있습니다 ([노드 목록](../README.md)). 플러그인 · 회복 · 코스트맵이 필요 없으면 그쪽이 가볍습니다.

## 구성 한눈에 보기

| 노드 (클래스) | 하는 일 | 문서 |
|---|---|---|
| `BtNavigator` | `navigate_to_pose` / `navigate_through_poses` 를 받아 **계획 → 추종 → (실패 시) 회복 → 재계획** 흐름을 지휘 | [bt_navigator.md](bt_navigator.md) |
| `PlannerServer` | `compute_path_to_pose` — 전역 코스트맵 위에서 **경로(Path)** 를 만든다 | [planner_server.md](planner_server.md) |
| `ControllerServer` | `follow_path` — 지역 코스트맵을 보며 **매 주기 속도(cmd_vel)** 를 낸다 | [controller_server.md](controller_server.md) |
| `BehaviorServer` | `spin` · `backup` · `wait` — 제자리 회전 · 후진 · 대기 | [behavior_server.md](behavior_server.md) |
| `Costmap2DROS` | 지도 · 레이저 · 지도 마커 구역을 겹쳐 **칸마다 비용(0~255)** 을 만든다 (전역용 · 지역용 두 개) | [costmap.md](costmap.md) |
| 지역 제어기 플러그인 | Regulated Pure Pursuit · DWB · MPPI · Rotation Shim | [controllers.md](controllers.md) |
| 전역 계획기 플러그인 | Navfn · Theta\* · Smac 2D · Smac Hybrid | [planners.md](planners.md) |

## 데이터 흐름

아래는 실제 앱(`srf-recycling-ws` 엔진)에서 쓰는 구성입니다. nav2 노드는 **`cmd_vel_nav`** 에 속도를 내고, 그 뒤의 `twist_mux` → `velocity_smoother` → `collision_monitor` 가 사람 조종(teleop)과 섞고 · 부드럽게 하고 · 충돌을 막은 다음 마지막 `cmd_vel` 을 바퀴 컨트롤러로 보냅니다.

```mermaid
flowchart LR
  subgraph IN["입력"]
    MAP[["map<br/>(OccupancyGrid, latch)"]]
    SCAN[["scan<br/>(LaserScan)"]]
    MK[["map_markers<br/>(MapMarkers, latch)"]]
    TF[["TF<br/>map→odom→base_footprint"]]
    ODOM[["odom<br/>(Odometry)"]]
  end

  subgraph NAV2["nav2"]
    GC["global_costmap<br/>Costmap2DROS<br/>frame=map"]
    LC["local_costmap<br/>Costmap2DROS<br/>frame=odom, rolling"]
    PS["planner_server"]
    CS["controller_server"]
    BS["behavior_server"]
    BT["bt_navigator"]
  end

  MAP --> GC
  MK --> GC
  MK --> LC
  SCAN --> LC
  TF --> GC & LC & BT
  ODOM --> CS & BS

  GC -. "costmap() 직접 읽기" .-> PS
  LC -. "costmap() 직접 읽기" .-> CS
  GC -- "speed_limit<br/>(SpeedLimit, latch)" --> CS

  BT -- "compute_path_to_pose" --> PS
  BT -- "follow_path" --> CS
  BT -- "spin / backup / wait" --> BS

  PS -- "plan (Path, latch)" --> VIZ[뷰어]
  CS -- "local_plan (Path)" --> VIZ
  BT -- "goal_status (String, latch)" --> VIZ

  CS -- "cmd_vel_nav" --> MUX
  BS -- "cmd_vel_nav" --> MUX
  TELEOP["teleop"] -- "cmd_vel_teleop" --> MUX
  MUX["twist_mux"] -- "cmd_vel_mux" --> SM["velocity_smoother"]
  SM -- "cmd_vel_smoothed" --> CM["collision_monitor"]
  CM -- "cmd_vel" --> DD["diff_drive_controller<br/>(control)"]
  DD -- "odom" --> ODOM
```

- 점선은 토픽이 아니라 **C++ 참조로 직접 읽는 것**입니다. `PlannerServer` 와 `ControllerServer` 는 생성자에서 `Costmap2DROS&` 를 받아 `costmap()` 을 바로 읽습니다 (코스트맵을 토픽으로 복사하지 않습니다).
- `twist_mux` · `velocity_smoother` · `collision_monitor` 는 nav2 바깥의 일반 노드입니다 ([노드 목록](../README.md)). `diff_drive_controller` 는 [control](../../control/diff_drive_controller.md) 문서를 보세요.
- 노드 기본값으로는 `controller_server` 의 `cmd_vel_topic` 이 `cmd_vel`, `behavior_server` 는 `cmd_vel_nav` 입니다. 위 그림처럼 mux 를 쓰면 둘 다 `cmd_vel_nav` 로 맞춥니다.

## navigate_to_pose 한 번의 흐름

```mermaid
sequenceDiagram
  autonumber
  participant C as 클라이언트
  participant BT as bt_navigator
  participant PS as planner_server
  participant CS as controller_server
  participant BS as behavior_server

  C->>BT: navigate_to_pose (goal)
  BT->>PS: compute_path_to_pose (start=로봇 TF)
  PS-->>BT: path (+ plan 토픽 latch)
  BT->>CS: follow_path (path)
  Note over BT: goal_status = "following"
  loop 10 ms 마다
    CS-->>BT: (진행 중)
    BT-->>C: feedback (남은 직선 거리 · 경과 시간 · 회복 횟수)
    alt replanning_period(기본 1 s) 지남
      BT->>PS: compute_path_to_pose
      PS-->>BT: 새 path
      BT->>CS: follow_path (새 path) — 이전 goal 은 "새 경로로 바뀌었다"로 끝남
    end
  end
  alt 도착
    CS-->>BT: error_code = NONE
    BT-->>C: result NONE, goal_status = "reached"
  else 추종 실패 (회복 횟수 남음)
    CS-->>BT: error_code ≠ NONE
    BT->>BS: spin (π)
    BT->>BS: backup (0.5 m, 0.1 m/s)  — recovery_backup=true 일 때
    BT->>BS: wait (1 s)
    BT->>PS: 즉시 재계획 → follow_path
  else 회복 횟수 다 씀
    BT-->>C: result = 컨트롤러 error_code, goal_status = "failed"
  end
```

## 액션 · 토픽 이름 요약

모든 액션 이름은 **노드 이름이 붙지 않는 전역 이름**입니다 (한 `Context` 에 nav2 스택 하나).

| 이름 | 종류 | 서버 | 메시지 |
|---|---|---|---|
| `navigate_to_pose` | 액션 | bt_navigator | `nav2_msgs/NavigateToPose` |
| `navigate_through_poses` | 액션 | bt_navigator | `nav2_msgs/NavigateThroughPoses` |
| `compute_path_to_pose` | 액션 | planner_server | `nav2_msgs/ComputePathToPose` |
| `compute_path_through_poses` | 액션 | planner_server | `nav2_msgs/ComputePathThroughPoses` |
| `follow_path` | 액션 | controller_server | `nav2_msgs/FollowPath` |
| `spin` · `backup` · `wait` | 액션 | behavior_server | `nav2_msgs/Spin` · `BackUp` · `Wait` |
| `plan` | 토픽 (latch) | planner_server, bt_navigator | `nav_msgs/Path` |
| `local_plan` | 토픽 | controller_server | `nav_msgs/Path` |
| `<costmap 이름>/costmap` | 토픽 (latch) | Costmap2DROS | `nav_msgs/OccupancyGrid` |
| `speed_limit` | 토픽 (latch) | Costmap2DROS (`speed_filter`) | `nav2_msgs/SpeedLimit` |
| `goal_status` | 토픽 (latch) | bt_navigator | `std_msgs/String` |

액션은 내부적으로 `<액션>/send_goal` · `<액션>/cancel_goal` 서비스와 `<액션>/_action/event` 토픽으로 동작합니다. 서버 하나는 **goal 을 한 번에 하나씩 차례로** 실행합니다.

## 사용 예 (전체 스택)

```cpp
#include "srf/nodes/nav2/behavior_server.hpp"
#include "srf/nodes/nav2/bt_navigator.hpp"
#include "srf/nodes/nav2/controller_server.hpp"
#include "srf/nodes/nav2/costmap/costmap_2d_ros.hpp"
#include "srf/nodes/nav2/planner_server.hpp"

using srf::ParamValue;
namespace nav2 = srf::nodes::nav2;

auto global = std::make_unique<nav2::Costmap2DROS>(
    context, "global_costmap",
    std::map<std::string, ParamValue>{
        {"global_frame", std::string("map")},
        {"plugins", std::vector<std::string>{"static_layer", "keepout_filter", "inflation_layer", "speed_filter"}},
        {"robot_radius", 0.22},
        {"inflation_radius", 0.55}});
auto local = std::make_unique<nav2::Costmap2DROS>(
    context, "local_costmap",
    std::map<std::string, ParamValue>{
        {"global_frame", std::string("odom")},
        {"plugins", std::vector<std::string>{"obstacle_layer", "keepout_filter", "inflation_layer"}},
        {"rolling_window", true}, {"width", 3.0}, {"height", 3.0},
        {"robot_radius", 0.22}, {"inflation_radius", 0.35}});

// 코스트맵은 참조로 넘긴다 → planner/controller 보다 먼저 만들고, 더 오래 살아 있어야 한다.
auto planner = std::make_unique<nav2::PlannerServer>(
    context, *global, "planner_server",
    std::map<std::string, ParamValue>{{"planner_plugins", std::vector<std::string>{"GridBased"}}});
auto controller = std::make_unique<nav2::ControllerServer>(
    context, *local, "controller_server",
    std::map<std::string, ParamValue>{
        {"controller_plugins", std::vector<std::string>{"FollowPath"}},
        {"FollowPath.plugin", std::string("nav2_regulated_pure_pursuit_controller::RegulatedPurePursuitController")},
        {"cmd_vel_topic", std::string("cmd_vel_nav")}});
auto behavior = std::make_unique<nav2::BehaviorServer>(context);   // cmd_vel_nav 가 기본
auto bt = std::make_unique<nav2::BtNavigator>(context);
```

goal 보내기:

```cpp
srf::ActionClient<srf::msgs::nav2::NavigateToPoseGoal, srf::msgs::nav2::NavigateToPoseFeedback,
                  srf::msgs::nav2::NavigateToPoseResult>
    client(context, srf::msgs::nav2::NAVIGATE_TO_POSE_ACTION);
srf::msgs::nav2::NavigateToPoseGoal goal;
goal.pose.header.frame_id = "map";
goal.pose.pose.position = {2.0, 1.0, 0.0};
goal.pose.pose.orientation.w = 1.0;
auto handle = client.send_goal(goal);
auto result = handle->result(60.0);   // ActionResult (status + std::any result)
```

## 플러그인 고르는 법

플러그인은 pluginlib 대신 **이름 → 팩토리 정적 레지스트리**로 고릅니다. Nav2 와 같은 문자열을 파라미터에 적으면 됩니다.

```mermaid
flowchart LR
  P["controller_plugins = [FollowPath]<br/>FollowPath.plugin = '...RegulatedPurePursuitController'"] --> R{"ControllerRegistry<br/>(builtin_controllers())"}
  R -- "create(이름)" --> I["RegulatedPurePursuitController"]
  I -- "configure(*this, 'FollowPath')" --> N["파라미터 'FollowPath.*' 선언"]
```

내가 만든 플러그인은 레지스트리에 `add` 해서 서버 생성자 마지막 인자로 넘깁니다.

```cpp
nav2::ControllerRegistry registry = nav2::builtin_controllers();
registry.add("my_pkg::MyController", [] { return std::make_unique<MyController>(); });
nav2::ControllerServer controller(context, *local, "controller_server",
    {{"FollowPath.plugin", std::string("my_pkg::MyController")}}, registry);
```

## ROS 2 Nav2 와 같은 점 · 다른 점

| | ROS 2 Nav2 | SRF |
|---|---|---|
| 액션 · 메시지 · 플러그인 이름 | — | **같다** (`navigate_to_pose`, `nav2_navfn_planner::NavfnPlanner` …) |
| 행동 트리 | BehaviorTree.CPP XML 을 읽는다 | 기본 BT(`navigate_to_pose_w_replanning_and_recovery`)의 흐름을 **C++ 코드로 고정**. `behavior_tree` 필드는 무시 |
| 플러그인 로딩 | pluginlib (.so) | 정적 레지스트리 (`builtin_*()` + `add`) |
| 코스트맵 공유 | 각 서버가 자기 코스트맵 노드를 품는다 | `Costmap2DROS` 를 따로 만들고 **참조로 넘긴다** |
| 수명 주기 | lifecycle 노드 + lifecycle_manager | 생성 = 동작 시작, 소멸 = 정지 |
| footprint | 다각형 또는 반지름 | **반지름(`robot_radius`)만** |
| costmap filter | 마스크 이미지 + filter info 서버 | **지도 마커 구역**(`map_markers`)을 직접 읽는다 |
| velocity smoother · collision monitor | nav2 패키지 | nav2 밖의 일반 노드 (같은 역할) |

## 주의 · 한계

- 모든 액션 이름이 전역이라 **한 `Context` 에 nav2 스택은 하나**만 둘 수 있습니다.
- `navigate_through_poses` 는 회복 · 재계획을 하지 않습니다 ([bt_navigator.md](bt_navigator.md)).
- 실패도 액션 상태는 보통 `Succeeded` 이고 **`result.error_code` 로 성공 · 실패를 구분**합니다 (취소만 `Canceled`). 아래 각 문서의 "결과" 표를 보세요.

## 관련 문서

- [노드 목록](../README.md) — twist_mux · velocity_smoother · collision_monitor · navigator · map_marker 등
- [control](../../control/README.md) — `diff_drive_controller` (cmd_vel → 바퀴)
- [moveit](../moveit/README.md) — 팔 계획 (nav2 와 같은 플러그인 구조)

## 소스 위치

- [`engine/include/srf/nodes/nav2/`](../../../../engine/include/srf/nodes/nav2/) — 헤더 (서버 · costmap · controllers · planners)
- [`engine/core/nodes/nav2/`](../../../../engine/core/nodes/nav2/) — 구현
- [`engine/include/srf/msgs/nav2_msgs.hpp`](../../../../engine/include/srf/msgs/nav2_msgs.hpp) — 액션 메시지 · 오류 코드 · 액션 이름 상수
- [`engine/tests/test_nav2.cpp`](../../../../engine/tests/test_nav2.cpp) — 전체 스택 사용 예 (주행 · 취소)
