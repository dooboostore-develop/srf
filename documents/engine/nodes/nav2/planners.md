# 전역 계획기 플러그인 — Navfn · Theta\* · Smac 2D · Smac Hybrid

> **한 줄 요약**: planner_server 가 부르는 "costmap 위 시작점 → 목표점 경로" 계산기 4종과, 직접 만드는 법입니다.

## 어떤 걸 쓰나

| 플러그인 이름 (`<id>.plugin`) | 방식 | 경로 모양 | 이럴 때 |
|---|---|---|---|
| `nav2_navfn_planner::NavfnPlanner` | 8방향 격자 Dijkstra (또는 A\*) | 칸을 따라가는 계단 · 45° 꺾임 | **기본값.** 가장 단순 · 안정. 차동 구동 |
| `nav2_theta_star_planner::ThetaStarPlanner` | Theta\* (격자 + 시야선으로 꼭짓점 건너뛰기) | **곧은 직선 구간** 몇 개 | 넓은 공간에서 지그재그 없는 짧은 경로 |
| `nav2_smac_planner::SmacPlanner2D` | 8방향 A\* + 경로 다듬기 | 부드러운 곡선 | Navfn 보다 매끈한 경로, 반복 횟수 제한 필요 |
| `nav2_smac_planner::SmacPlannerHybrid` | Hybrid-A\* (위치 + 방향 상태, 원호 이동) | **최소 회전 반경을 지키는** 곡선 | 제자리 회전이 어렵거나 큰 로봇, 후진 허용(Reeds-Shepp) |

```mermaid
flowchart TD
  Q1{"로봇이 제자리 회전 가능?"} -- 아니오 --> HY["Smac Hybrid"]
  Q1 -- 예 --> Q2{"경로 모양이 중요?"}
  Q2 -- "직선이 좋다" --> TH["Theta*"]
  Q2 -- "곡선이 좋다" --> S2["Smac 2D"]
  Q2 -- "상관없다" --> NF["Navfn"]
```

파라미터는 모두 planner_server 노드에 **`<id>.<이름>`** 으로 선언됩니다.

## 공통 동작

```mermaid
flowchart TD
  A["start, goal (costmap 프레임)"] --> B{"시작 칸이 지도 안?"}
  B -- 아니오 --> E1["START_OUTSIDE_MAP"]
  B -- 예 --> C{"목표 칸이 지도 안?"}
  C -- 아니오 --> E2["GOAL_OUTSIDE_MAP"]
  C -- 예 --> D{"시작 칸 = 254 (벽)?"}
  D -- 예 --> E3["START_OCCUPIED"]
  D -- 아니오 --> F{"목표 칸 지나갈 수 있나?"}
  F -- 아니오 --> G["tolerance 반경 안에서<br/>가장 가까운 빈 칸으로 목표 이동"]
  G -- 없음 --> E4["GOAL_OCCUPIED"]
  F -- 예 --> S["탐색"]
  G --> S
  S -- 길 없음 --> E5["NO_VALID_PATH"]
  S -- 반복 한도 --> E6["TIMEOUT (Smac 만)"]
  S --> OK["(x, y) 점 목록"]
```

- **지나갈 수 있는 칸**: 비용 < 253, 또는 255(모름)이고 `allow_unknown=true`.
- **팽창 띠에서 탈출**: 시작 칸이 253 (몸이 벽에 닿는 칸) 이면, 시작점에서 **0.3 m 안**의 벽(254)이 아닌 칸은 지나갈 수 있는 것으로 봐 줍니다.
- 대각선 이동은 양옆 두 칸이 모두 지나갈 수 있을 때만 (모서리 자르기 금지, Navfn · Smac 2D).
- 모르는 칸(255)의 이동 비용은 252 로 계산합니다.
- 경로의 방향(yaw)과 마지막 점 처리는 [planner_server](planner_server.md) 가 합니다.

## Navfn

- 이동 비용 = 칸 거리(1 또는 √2) × (`50 + 0.8 × 칸 비용`). 벽에 가까운(비용 높은) 칸을 돌아갑니다.
- `use_astar=true` 면 직선 거리 × 50 을 휴리스틱으로 더해 A\* 로 빨리 찾습니다.

| 파라미터 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `tolerance` | double | `0.5` | ≥ 0 | 목표가 막혔을 때 옮겨 볼 반경 (m) |
| `use_astar` | bool | `false` | | A\* 휴리스틱 |
| `allow_unknown` | bool | `true` | | 모르는 칸 통과 |

## Theta\*

- A\* 처럼 칸을 넓히되, 이웃으로 갈 때 **할아버지 칸에서 바로 보이면(Bresenham 선 위 모든 칸 통과 가능)** 부모를 할아버지로 바꿔 꼭짓점을 건너뜁니다.
- 구간 비용 = 길이 × (`w_euc_cost` + `w_traversal_cost` × 선 위 평균 비용/252).
- 결과 꼭짓점 사이를 칸 크기 간격으로 채워 돌려줍니다.

| 파라미터 | 타입 | 기본값 | 검증 |
|---|---|---|---|
| `w_euc_cost` | double | `1.0` | ≥ 0 |
| `w_traversal_cost` | double | `2.0` | ≥ 0 |
| `allow_unknown` | bool | `true` | |
| `tolerance` | double | `0.5` | ≥ 0 |

## Smac 2D

- 8방향 A\*, 이동 비용 = 칸 거리 × (`1 + cost_travel_multiplier` × 칸 비용/252), 휴리스틱 = 칸 단위 직선 거리.
- `max_iterations` 를 넘으면 `TIMEOUT`.
- `smooth_path=true` 면 경로를 다듬습니다: 각 점을 원래 위치 쪽(`w_data`)과 이웃 평균 쪽(`w_smooth`)으로 당기기를 변화가 거의 없을 때까지(최대 `smoother.max_iterations`) 반복. 옮긴 자리가 253 이상이면 그 점은 옮기지 않습니다.

| 파라미터 | 타입 | 기본값 | 검증 |
|---|---|---|---|
| `tolerance` | double | `0.125` | ≥ 0 |
| `allow_unknown` | bool | `true` | |
| `cost_travel_multiplier` | double | `2.0` | ≥ 0 |
| `max_iterations` | int | `1000000` | > 0 |
| `smooth_path` | bool | `true` | |
| `smoother.w_smooth` | double | `0.3` | ≥ 0 |
| `smoother.w_data` | double | `0.2` | ≥ 0 |
| `smoother.max_iterations` | int | `1000` | > 0 |

## Smac Hybrid

```mermaid
flowchart LR
  S["상태 (칸 i, j, 방향 칸)"] --> M["이동 3가지 (Reeds-Shepp 면 후진 3가지 더)<br/>직진 · 왼쪽 원호 · 오른쪽 원호<br/>길이 = √2 × 칸 크기<br/>회전각 = 길이 / minimum_turning_radius"]
  M --> W["비용 = 길이 × (1 + cost_penalty·칸비용/252)<br/>× non_straight_penalty (회전 시)<br/>× reverse_penalty (후진 시)"]
  W --> H["휴리스틱 = max(직선 거리, 목표에서 푼 2D 격자 거리)"]
```

- 방향은 `angle_quantization_bins` 칸으로 나눕니다 (72 → 5°).
- 목표 칸에 닿거나 목표에서 칸 크기 안에 오면 끝냅니다. **목표 방향(yaw)은 맞추지 않습니다** (도착 후 방향은 controller_server 의 최종 회전이 맞춤).
- `max_iterations` 를 넘으면 `TIMEOUT`.

| 파라미터 | 타입 | 기본값 | 검증 |
|---|---|---|---|
| `motion_model_for_search` | string | `"DUBIN"` | `DUBIN`(전진만) 또는 `REEDS_SHEPP`(후진 허용) |
| `minimum_turning_radius` | double | `0.25` | > 0 (m) |
| `angle_quantization_bins` | int | `72` | > 0 |
| `cost_penalty` | double | `2.0` | ≥ 0 |
| `non_straight_penalty` | double | `1.2` | ≥ 1 |
| `reverse_penalty` | double | `2.0` | ≥ 1 |
| `tolerance` | double | `0.25` | ≥ 0 |
| `allow_unknown` | bool | `true` | |
| `max_iterations` | int | `200000` | > 0 |

## 사용 예

```cpp
srf::nodes::nav2::PlannerServer planner(
    context, *global, "planner_server",
    {{"planner_plugins", std::vector<std::string>{"GridBased", "Hybrid"}},
     {"GridBased.plugin", std::string("nav2_navfn_planner::NavfnPlanner")},
     {"GridBased.use_astar", true},
     {"Hybrid.plugin", std::string("nav2_smac_planner::SmacPlannerHybrid")},
     {"Hybrid.motion_model_for_search", std::string("REEDS_SHEPP")},
     {"Hybrid.minimum_turning_radius", 0.4}});
// goal.planner_id = "Hybrid" 로 골라 쓴다 (비우면 이름순 첫 번째 = "GridBased")
```

## 직접 만들기

```cpp
class StraightLine final : public srf::nodes::nav2::NavPlannerPlugin {
 public:
  std::vector<std::pair<double, double>> create_plan(const srf::nodes::nav2::Costmap& costmap,
                                                     const srf::nodes::nav2::Pose2& start,
                                                     const srf::nodes::nav2::Pose2& goal) override {
    // 실패는 PlannerError(ComputePathToPoseResult::NO_VALID_PATH, "...") 를 던진다
    return {{start.x, start.y}, {goal.x, goal.y}};
  }
  std::string type() const override { return "my_pkg::StraightLine"; }
};

auto registry = srf::nodes::nav2::builtin_planners();
registry.add("my_pkg::StraightLine", [] { return std::make_unique<StraightLine>(); });
// PlannerServer(context, global, name, params, registry)
```

파라미터가 필요하면 `configure(Node& node, const std::string& name)` 를 재정의해 `node.declare_parameter(name + ".x", …)` 합니다. `global_planner.hpp` 에 `endpoints`, `make_passable`, `walk_back`, `to_world`, `densify`, `line_cells_bresenham` 도우미가 있습니다.

## ROS 2 Nav2 와 같은 점 · 다른 점

- **같다**: 플러그인 이름, 주요 파라미터 이름 · 기본값, 오류 코드.
- **다르다**: 모두 **단순화한 재구현**입니다.
  - Navfn 은 원본의 potential field 보간 · 경사 하강이 아니라 격자 Dijkstra/A\* 의 칸 경로를 그대로 냅니다.
  - Smac 2D 의 smoother 는 단순 반복 평활이며, Smac Hybrid 는 해석적 확장(analytic expansion) · 목표 방향 맞추기 · 경로 평활이 없습니다.
  - footprint 충돌 검사 없이 로봇 중심 칸의 비용(팽창 포함)만 봅니다.

## 주의 · 한계

- 탐색 상태를 `std::map` 에 담아 큰 지도에서 느릴 수 있습니다. 특히 Hybrid 는 방향까지 상태라 무겁습니다 (`max_iterations` 로 상한을 거세요).
- 목표가 막혀 플러그인이 목표를 옮겨도, planner_server 가 마지막 점을 원래 목표로 되돌립니다 ([planner_server 주의](planner_server.md#주의--한계)).

## 관련 문서

- [nav2 개요](README.md) · [planner_server](planner_server.md) · [costmap](costmap.md)
- [노드 목록](../README.md)

## 소스 위치

- [`engine/include/srf/nodes/nav2/planners/`](../../../../engine/include/srf/nodes/nav2/planners/) — `global_planner.hpp`(베이스 · 레지스트리 · 공통 도우미) 와 각 플러그인 헤더
- [`engine/core/nodes/nav2/planners/`](../../../../engine/core/nodes/nav2/planners/) — 구현, `planner_plugins.cpp`(기본 레지스트리)
