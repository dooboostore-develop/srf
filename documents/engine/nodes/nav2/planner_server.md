# planner_server — 전역 경로 계획

> **한 줄 요약**: `compute_path_to_pose` 액션을 받아 전역 코스트맵 위에서 계획기 플러그인(Navfn · Theta\* · Smac)으로 경로를 만들고, `plan` 토픽(latch)으로도 냅니다.

## 언제 쓰나

- 지도 위 두 점 사이 **벽을 피해 가는 경로**가 필요할 때 (bt_navigator 가 부릅니다).
- 주행 없이 **경로만 미리 보고** 싶을 때 (`compute_path_through_poses` 로 웨이포인트 미리보기).
- 계획 알고리즘을 여러 개 띄워 두고 **goal 마다 골라** 쓰고 싶을 때 (`planner_id`).

## 동작 그림

```mermaid
flowchart TD
  A["goal 수신<br/>(goal, start, use_start, planner_id)"] --> B{"planner_id 가<br/>planners_ 에 있나?<br/>(빈 값 = 이름순 첫 번째)"}
  B -- 아니오 --> E1["INVALID_PLANNER"]
  B -- 예 --> C{"global_costmap 에<br/>지도가 있나?"}
  C -- 아니오 --> E2["UNKNOWN<br/>'지도가 아직 없다'"]
  C -- 예 --> D{"use_start?"}
  D -- 예 --> S1["start 를 costmap 프레임으로 (TF)"]
  D -- 아니오 --> S2["로봇 위치 = costmap.get_robot_pose()"]
  S1 & S2 --> G["goal 을 costmap 프레임으로 (TF)"]
  G -- 실패 --> E3["TF_ERROR"]
  G --> P["plugin.create_plan(costmap, start, goal)"]
  P -- "PlannerError" --> E4["플러그인 코드<br/>(START_OCCUPIED, NO_VALID_PATH …)"]
  P --> Q["점 목록 → Path<br/>마지막 점 = goal 좌표<br/>각 점 yaw = 다음 점 방향<br/>끝 두 점 yaw = goal yaw"]
  Q --> R["result + plan 토픽 (latch)"]
```

## 동작 원리

1. **플러그인 준비 (생성자)**: `planner_plugins` 의 각 id 마다 `<id>.plugin` 을 읽어 레지스트리에서 만들고 `configure(*this, id)` 합니다. 플러그인은 `<id>.*` 파라미터를 이 노드에 선언합니다. `<id>.plugin` 이 레지스트리에 없으면 파라미터 검증에서 실패합니다.
2. **좌표 변환**: 시작 · 목표가 costmap 프레임(`global_costmap` 의 `global_frame`, 보통 `map`)과 다르면 TF 로 2D(x, y, yaw) 변환합니다. 프레임이 비어 있으면 같은 프레임으로 봅니다.
3. **계획**: 플러그인은 `(x, y)` 점 목록을 돌려줍니다. 비어 있으면 목표 점 하나를 넣습니다.
4. **Path 만들기**: 마지막 점을 **목표 좌표로 바꾸고**, 각 점의 방향은 다음 점을 바라보게, 마지막 두 점은 목표 yaw 로 둡니다 (controller 의 목표 각도 판정이 경로 끝 yaw 를 쓰기 때문).
5. **발행**: 성공하면 결과와 함께 `plan` 을 latch 로 냅니다. `planning_time` 에 걸린 초를 넣습니다.
6. **through_poses**: 웨이포인트마다 위 과정을 반복하고 경로를 이어 붙입니다. 첫 구간 시작은 `use_start` 면 `start`, 아니면 로봇 위치이고, 다음 구간부터는 직전 웨이포인트입니다.

## 인터페이스

### 액션 (서버)

| 이름 | 타입 | 설명 |
|---|---|---|
| `compute_path_to_pose` | `nav2_msgs/ComputePathToPose` | goal: `goal`, `start`, `use_start`, `planner_id` → result: `path`, `planning_time`, `error_code`, `error_msg` |
| `compute_path_through_poses` | `nav2_msgs/ComputePathThroughPoses` | goal: `goals[]`, `start`, `use_start`, `planner_id` |

오류 코드 (`ComputePathToPoseResult`): `NONE`=0, `UNKNOWN`=200, `INVALID_PLANNER`=201, `TF_ERROR`=202, `START_OUTSIDE_MAP`=203, `GOAL_OUTSIDE_MAP`=204, `START_OCCUPIED`=205, `GOAL_OCCUPIED`=206, `TIMEOUT`=207, `NO_VALID_PATH`=208. 실패해도 액션 상태는 `Succeeded` 이니 `error_code` 를 보세요.

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 출력 | `plan` (파라미터) | `nav_msgs/Path` | `QOS_LATCHED` | 성공한 경로 |
| 입력 | `tf`, `tf_static` | | | 프레임 변환 |

코스트맵은 토픽이 아니라 생성자에 넘긴 `Costmap2DROS&` 에서 직접 읽습니다.

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `planner_plugins` | string[] | `["GridBased"]` | 비어 있으면 안 됨 | 띄울 계획기 id 목록 |
| `<id>.plugin` | string | `"nav2_navfn_planner::NavfnPlanner"` | 레지스트리에 있어야 함 | 그 id 의 플러그인 이름 |
| `<id>.*` | | | | 플러그인 파라미터 → [planners.md](planners.md) |
| `plan_topic` | string | `"plan"` | | 경로 토픽 |

## 사용 예

```cpp
#include "srf/nodes/nav2/planner_server.hpp"

auto planner = std::make_unique<srf::nodes::nav2::PlannerServer>(
    context, *global_costmap, "planner_server",
    std::map<std::string, srf::ParamValue>{
        {"planner_plugins", std::vector<std::string>{"GridBased", "Theta", "Smac2D", "SmacHybrid"}},
        {"GridBased.plugin", std::string("nav2_navfn_planner::NavfnPlanner")},
        {"Theta.plugin", std::string("nav2_theta_star_planner::ThetaStarPlanner")},
        {"Smac2D.plugin", std::string("nav2_smac_planner::SmacPlanner2D")},
        {"SmacHybrid.plugin", std::string("nav2_smac_planner::SmacPlannerHybrid")},
        {"SmacHybrid.minimum_turning_radius", 0.2}});

// 액션 없이 바로 부를 수도 있다
srf::msgs::nav2::ComputePathToPoseGoal goal;
goal.goal.header.frame_id = "map";
goal.goal.pose.position = {2.0, 2.0, 0.0};
goal.planner_id = "Theta";
auto result = planner->compute_path(goal);
```

`planner_ids()` 로 띄운 id 목록을 볼 수 있습니다. 내 계획기를 붙이려면 [planners.md](planners.md#직접-만들기) 를 보세요.

## ROS 2 Nav2 와 같은 점 · 다른 점

- **같다**: 액션 · 오류 코드, `planner_plugins` + `<id>.plugin` 구조, 플러그인 이름 문자열.
- **다르다**:
  - 코스트맵을 품지 않고 밖에서 만든 `Costmap2DROS` 를 참조로 받습니다.
  - `planner_id` 가 비어 있으면 **id 이름순(사전순)으로 첫 번째** 플러그인을 씁니다 (`planner_plugins` 에 적은 순서가 아님).
  - 경로 끝 처리(마지막 점 = 목표, 끝 두 점 yaw = 목표 yaw)를 서버가 합니다.
  - 계획은 2D(x, y, yaw)만 다룹니다.

## 주의 · 한계

- 목표 칸이 막혀 있으면 플러그인이 `tolerance` 안의 가까운 빈 칸으로 목표를 옮겨 탐색하지만, 서버가 **마지막 점을 원래 목표 좌표로 되돌립니다**. 그래서 경로 끝이 장애물 안에 놓일 수 있습니다.
- 계획은 액션 서버 스레드에서 동기로 돌아가며, 한 번에 하나씩 처리합니다. 큰 지도에서 느린 계획기(Smac Hybrid 등)를 쓰면 bt_navigator 의 재계획도 그만큼 늦어집니다.
- 지도(`map`)를 받기 전에는 모든 요청이 `UNKNOWN` 으로 실패합니다.

## 관련 문서

- [nav2 개요](README.md) · [planners.md](planners.md) · [costmap.md](costmap.md) · [bt_navigator.md](bt_navigator.md)
- [노드 목록](../README.md)

## 소스 위치

- [`engine/include/srf/nodes/nav2/planner_server.hpp`](../../../../engine/include/srf/nodes/nav2/planner_server.hpp)
- [`engine/core/nodes/nav2/planner_server.cpp`](../../../../engine/core/nodes/nav2/planner_server.cpp)
