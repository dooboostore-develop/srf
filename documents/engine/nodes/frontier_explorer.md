# frontier_explorer — 모르는 곳으로 알아서 돌아다니며 지도 채우기

> **한 줄 요약**: SLAM이 만드는 `map`에서 **프론티어**(아는 빈 칸과 모르는 칸의 경계)를 찾아 가장 좋은 곳으로 `navigate_to_pose`를 보내고, 프론티어가 없어질 때까지(또는 시간이 다 될 때까지) 반복합니다. `explore` 액션으로 시작·취소합니다. ROS의 `explore_lite`(m-explore)를 흉내 낸 노드입니다.

## 언제 쓰나

- [cartographer](cartographer.md) `mapping` 모드에서 **사람이 조종하지 않고** 지도를 다 채우고 싶을 때.
- LLM/스케줄러 같은 상위 로직이 "이 방 탐사해"를 액션 하나로 시키고 싶을 때.

## 동작 그림

```mermaid
flowchart LR
    U["호출자<br/>(ActionClient 'explore')"] -- "goal JSON" --> FE[frontier_explorer]
    M["map (래치)<br/>cartographer"] --> FE
    TF["tf: map → base_footprint"] --> FE
    FE -- "navigate_to_pose 액션" --> BT[bt_navigator]
    FE -- "feedback / result JSON" --> U
```

프론티어란:

```mermaid
flowchart LR
    subgraph 지도
      A["■ 벽 (≥50)"]
      B["□ 아는 빈 칸 (0~49)"]
      C["? 모르는 칸 (-1)"]
      F["★ 프론티어 = 빈 칸 중<br/>상하좌우에 ?가 있는 칸"]
    end
    B --- F --- C
```

한 번의 탐사:

```mermaid
flowchart TD
    S[goal 받음 · 블랙리스트 비움] --> L{취소 요청?}
    L -- 예 --> RC["result: cancelled"]
    L -- 아니오 --> T{"경과 > max_seconds?"}
    T -- 예 --> RT["result: time (ok=true)"]
    T -- 아니오 --> G{지도와 로봇 TF 있나?}
    G -- 아니오 --> W{"연속 10초 넘게 없음?"}
    W -- 예 --> RN["result: no_map / no_tf"]
    W -- 아니오 --> SL[0.2초 기다림] --> L
    G -- 예 --> FF["프론티어 찾기 (min_frontier 칸 이상)<br/>블랙리스트 반경 안은 뺌"]
    FF --> E{남은 프론티어?}
    E -- 없음 --> RD["result: complete (ok=true)"]
    E -- 있음 --> FB[feedback 발행 · 첫 번째로 navigate_to_pose]
    FB --> WAIT["replan_period마다 확인"]
    WAIT --> C1{내비 끝남?}
    C1 -- 성공 --> BL1[목표를 블랙리스트에] --> L
    C1 -- 실패 --> BL2["failed++ · 블랙리스트"] --> L
    C1 -- 진행 중 --> C2{"목표가 아직 프론티어인가?<br/>goal_timeout 넘었나?"}
    C2 -- "이미 보임" --> CN[내비 취소 · 도착으로 처리] --> BL1
    C2 -- "시간 초과" --> CT[내비 취소] --> BL2
    C2 -- 계속 --> WAIT
```

## 동작 원리

### 1. 프론티어 찾기 (`find_frontiers`)

1. 빈 칸(0 ≤ 값 < 50) 중 **상하좌우 4이웃**에 모르는 칸(−1)이 있는 칸을 프론티어 칸으로 표시합니다 (지도 가장자리 한 줄은 건너뜀).
2. 프론티어 칸들을 **8이웃**으로 이어 덩어리로 묶습니다. `min_size`(= goal의 `min_frontier`) 칸보다 작은 덩어리는 버립니다.
3. 덩어리마다 무게중심에 가장 가까운 **실제 프론티어 칸**을 목표 위치로 씁니다 (무게중심 자체는 벽 안일 수 있으므로). 지도 origin의 회전도 반영해 map 좌표로 바꿉니다.
4. `거리(m) − 크기(칸) × 해상도` 가 작은 순으로 정렬합니다 — **가까울수록, 클수록** 먼저.

### 2. 목표 보내고 지켜보기

- 첫 번째 프론티어로 `navigate_to_pose`를 보냅니다. 방향은 로봇에서 목표를 바라보는 쪽입니다.
- `replan_period`초마다 결과를 확인하고, 아직 가는 중이면 **지금 지도에서** 프론티어를 다시 찾습니다.
  - 목표 `blacklist_radius` 안에 프론티어가 더 없으면 = 가는 도중 이미 보였다 → 내비를 취소하고 도착한 것으로 칩니다.
  - 이 목표에 `goal_timeout`초 넘게 썼으면 → 취소하고 실패로 칩니다.
- 끝난 목표는 성공이든 실패든 **블랙리스트**에 넣습니다. 이후 블랙리스트 점에서 `blacklist_radius` 안의 프론티어는 고르지 않습니다 (센서가 못 보는 곳을 계속 고르는 것을 막음). 실패면 `failed`도 셉니다.
- `navigate_to_pose` 서버가 없는 등 예외가 나면 실패로 치고 0.5초 쉰 뒤 다음으로.

### 3. 지도·TF가 잠깐 없을 때 (`missing_since`)

지도를 아직 못 받았거나 `map → base_footprint` TF를 못 읽으면 바로 포기하지 않고 0.2초씩 기다립니다. 처음 없어진 시각(`missing_since`)부터 **연속 10초** 넘게 계속 없을 때만 `no_map`(지도 없음) 또는 `no_tf`(TF 없음)로 끝냅니다. 중간에 한 번이라도 읽히면 다시 셉니다.

### 4. 끝

- 프론티어가 하나도 안 남음 → `complete` (ok=true)
- `max_seconds` 초과 → `time` (ok=true)
- 취소 → `cancelled` (ok=false, 액션 상태는 `Canceled`)
- 위 3번 → `no_map` / `no_tf` (ok=false)

## 인터페이스

### 액션

| 이름 | Goal / Feedback / Result 타입 |
|---|---|
| 노드 이름 (기본 `explore`) | `std_msgs/String` / `std_msgs/String` / `std_msgs/String` (모두 JSON 문자열) |

| 구분 | JSON | 설명 |
|---|---|---|
| Goal | `{"max_seconds": 300, "min_frontier": 5}` | 둘 다 선택. 기본 300초, 5칸 |
| Feedback | `{"goal": [x, y], "frontiers": n, "goals": k, "elapsed": s}` | 새 목표를 고를 때마다 |
| Result | `{"ok": true, "reason": "complete", "goals": k, "failed": f, "elapsed": s}` | `reason`: `complete`·`time`·`cancelled`·`no_map`·`no_tf` |

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 | `map_topic` 값 (기본 `map`) | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` | SLAM 지도 |
| 입력 | `tf`, `tf_static` | `tf2_msgs/TFMessage` | `QOS_TF` / `QOS_TF_STATIC` | 로봇 위치 |

### 부르는 액션

| 이름 | 타입 |
|---|---|
| `navigate_to_pose` | `nav2::NavigateToPoseGoal` / `Feedback` / `Result` ([nav2](nav2/README.md)) |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `map_topic` | string | `"map"` | | 생성 시에만 읽음 |
| `global_frame` | string | `"map"` | | |
| `robot_base_frame` | string | `"base_footprint"` | | |
| `blacklist_radius` | double | `0.5` | > 0 | 블랙리스트·"이미 보임" 판정 반경 (m) |
| `replan_period` | double | `3.0` | > 0 | 진행 확인 주기 (초) |
| `goal_timeout` | double | `60.0` | > 0 | 목표 하나에 쓸 최대 시간 (초) |

## 사용 예

```cpp
#include "srf/action.hpp"
#include "srf/nodes/explore/frontier_explorer.hpp"

nodes.push_back(std::make_unique<srf::nodes::FrontierExplorer>(context));   // 액션 이름 "explore"

// 다른 곳에서 (cartographer mode=mapping, nav2가 떠 있어야 함)
srf::ActionClient<srf::msgs::String, srf::msgs::String, srf::msgs::String> explore(context, "explore");
auto goal = explore.send_goal(srf::msgs::String{R"({"max_seconds": 600})"},
                              [](const srf::msgs::String& feedback) { std::printf("%s\n", feedback.data.c_str()); });
const srf::ActionResult outcome = goal->result();          // 끝날 때까지 기다림
const auto* text = std::any_cast<srf::msgs::String>(&outcome.result);
auto result = srf::Json::parse(text ? text->data : "").value_or(srf::Json());
// result["reason"].as_string() == "complete"
```

`find_frontiers(grid, robot_x, robot_y, min_size)`는 노드 없이 함수로만 써도 됩니다.

## ROS 2 와 다른 점

- `explore_lite`는 토픽으로 늘 돌고 `resume` 토픽으로 멈추지만, SRF는 **액션**으로 시작·취소하고 결과(이유·목표 수·실패 수)를 돌려줍니다.
- costmap 대신 `map`(OccupancyGrid)을 직접 봅니다. 값 50 미만을 빈 칸으로 봅니다.
- 비용 함수는 단순화했습니다: `거리 − 크기 × 해상도` (explore_lite의 `potential_scale`·`gain_scale`·`orientation_scale` 파라미터 없음).
- 목표가 가는 도중 보이면 바로 다음으로 넘어가는 동작이 들어 있습니다.

## 주의 · 한계

- 경과 시간(`max_seconds`, `goal_timeout`, 10초 기다림)은 **벽시계(steady_clock)** 기준입니다. 시뮬레이션 시간을 빠르게 돌려도 이 시간들은 실제 초로 흐릅니다.
- 로봇 위치는 `now() − 0.05초` 시각의 TF로 읽습니다. TF가 그보다 오래되면 조회가 실패해 "TF 없음"으로 기다립니다.
- 블랙리스트는 goal마다 비웁니다. 한 번에 한 goal만 실행됩니다 (SRF ActionServer는 goal을 차례로 실행).
- 헤더 주석에는 `reason`이 `complete|time|no_map`만 적혀 있지만, 실제로는 `cancelled`, `no_tf`도 나옵니다.

## 관련 문서

- [cartographer](cartographer.md) — `mapping` 모드
- [map_catalog](map_catalog.md) — 탐사 뒤 지도 저장
- [nav2](nav2/README.md) — `navigate_to_pose`
- [엔진 가이드: 액션](../README.md#액션)

## 소스 위치

- [`engine/include/srf/nodes/explore/frontier_explorer.hpp`](../../../engine/include/srf/nodes/explore/frontier_explorer.hpp)
- [`engine/core/nodes/explore/frontier_explorer.cpp`](../../../engine/core/nodes/explore/frontier_explorer.cpp)
- 테스트: [`engine/tests/test_explore.cpp`](../../../engine/tests/test_explore.cpp)
