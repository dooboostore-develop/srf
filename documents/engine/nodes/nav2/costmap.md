# costmap — Costmap2DROS · 레이어 · 필터

> **한 줄 요약**: 지도(`map`) · 레이저(`scan`) · 지도 마커 구역(`map_markers`)을 차례로 겹쳐 **칸마다 0~255 비용**을 가진 격자를 만들고 `<이름>/costmap` 으로 냅니다. planner_server 와 controller_server 는 이 노드의 `costmap()` 을 직접 읽습니다.

## 언제 쓰나

- nav2 를 쓸 때 **반드시 두 개** 만듭니다.
  - `global_costmap` — `map` 프레임, 지도 전체 크기, 경로 계획용.
  - `local_costmap` — `odom` 프레임, 로봇을 따라다니는 작은 창(rolling window), 레이저로 본 장애물, 경로 추종용.
- 지도에 **들어가면 안 되는 구역**(keepout)이나 **천천히 가야 하는 구역**(speed)을 주행에 반영하고 싶을 때.

## 비용 값

| 값 | 이름 | 뜻 | `OccupancyGrid` 로 낼 때 |
|---|---|---|---|
| 0 | `FREE_SPACE` | 비어 있음 | 0 |
| 1~252 | (팽창 비용) | 벽에서 멀수록 작다 | `1 + 97·(c−1)/251` |
| 253 | `INSCRIBED_INFLATED_OBSTACLE` | 로봇 중심이 여기 오면 몸이 벽에 닿는다 | 99 |
| 254 | `LETHAL_OBSTACLE` | 벽 · 장애물 | 100 |
| 255 | `NO_INFORMATION` | 모름 | −1 |

계획기 · 제어기는 **253 이상을 막힌 칸**으로 봅니다.

## 동작 그림

`rebuild()` 한 번에 레이어를 이 순서로 칠합니다 (`plugins` 에 있는 것만).

```mermaid
flowchart TD
  subgraph BASE["1. 바탕"]
    direction LR
    G1["global (rolling_window=false)<br/>static_layer: 지도 그대로 복사<br/>지도 크기 · 해상도 · origin"]
    G2["local (rolling_window=true)<br/>로봇 중심 width×height 창<br/>static_layer 가 있고 지도 프레임이 같으면 창 안을 지도에서 복사"]
  end
  BASE --> OB["2. obstacle_layer<br/>레이저로 기억한 장애물 칸 = 254"]
  OB --> KO["3. keepout_filter<br/>kind 'keepout' 구역 안 칸 = 254"]
  KO --> IN["4. inflation_layer<br/>254 칸 주변에 비용을 번지게"]
  IN --> PUB["costmap_ 교체 → '노드이름/costmap' 발행 (latch)"]
  SP["speed_filter (따로, 주기적)<br/>로봇이 kind 'speed' 구역 안이면<br/>speed_limit 발행"]
```

언제 다시 칠하나:

```mermaid
flowchart LR
  M["map 수신"] --> R["rebuild()"]
  K["map_markers 수신<br/>(keepout_filter 있을 때)"] --> R
  T["타이머 1/update_frequency<br/>(rolling_window 또는 obstacle_layer 있을 때)"] --> R
  S["scan 수신"] --> O["장애물 칸 집합만 갱신<br/>(칠하기는 다음 rebuild)"]
```

## 동작 원리

### static_layer

`map`(OccupancyGrid)을 칸 하나씩 바꿉니다: **65 이상 → 254**, 0~64 → 0, −1(모름) → `track_unknown_space` 면 255, 아니면 0. 중간 비용은 만들지 않습니다. 빈 지도(크기 0)가 오면 global costmap 을 지우고 빈 격자를 냅니다.

### obstacle_layer

- `observation_sources` 의 각 소스마다 `<소스>.topic` 을 구독합니다.
- 스캔이 오면 센서 위치(TF, 스캔 시각 → 실패하면 최신)에서 각 빔을 따라:
  - 빔이 지나간 칸은 **지웁니다** (`raytrace_max_range` 까지, 빔이 안 맞았으면 `range_max` 까지).
  - 맞은 점이 `obstacle_max_range` 안이면 그 칸을 **장애물로 기억**합니다.
- 기억은 `global_frame` 의 (0, 0) 기준 격자 좌표 집합이라, rolling 창이 움직여도 유지됩니다. 시간이 지나도 사라지지 않고 **빔이 지나가야만** 지워집니다.
- `scan_period > 0` 이면 그보다 자주 오는 스캔은 버립니다.

### keepout_filter

`map_markers` 의 구역 중 `kind == "keepout"` 인 것마다 바닥 투영 다각형(polygon 은 그대로, box 는 네 모서리, sphere 는 원 근사)을 costmap 프레임으로 바꾸고(TF), **칸 중심이 다각형 안인 칸을 254** 로 칠합니다. 팽창 **전에** 칠하므로 구역 둘레에도 팽창 비용이 생깁니다.

### inflation_layer

254 칸 중 **가장자리(상하좌우에 254 가 아닌 칸이 있는 것)** 에서만 원형 커널을 찍습니다. 거리 `d` 에 대해

- `d ≤ robot_radius` → 253 (내접 반경 = 몸이 닿음)
- `robot_radius < d ≤ inflation_radius` → `252 · exp(−cost_scaling_factor · (d − robot_radius))`

이미 더 큰 값이 있으면 그대로 둡니다. 모르는 칸(255)은 253 이상일 때만 덮습니다.

```mermaid
flowchart LR
  W["벽 (254)"] --- A["d ≤ robot_radius<br/>253"] --- B["지수 감소<br/>252·e^(−k(d−r))"] --- C["d > inflation_radius<br/>원래 값"]
```

### speed_filter

`update_frequency` 주기로 로봇 위치(`global_frame → robot_base_frame`)를 보고, 로봇이 들어 있는 `kind == "speed"` 구역들의 `properties.speed_limit`(m/s) 중 **가장 작은 값**을 `speed_limit` 토픽(latch)으로 냅니다. 구역 밖이면 0(= 제한 없음). **값이 바뀔 때만** 냅니다. controller_server 가 이 값을 따릅니다.

### footprint

로봇 모양은 **반지름 `robot_radius` 하나**로만 표현합니다. 다각형 footprint 파라미터는 없습니다. 팽창의 253 띠가 곧 "원형 로봇이 닿는 영역"이고, 제어기 · 계획기는 로봇 **중심점**만 비용을 확인합니다.

## 인터페이스

### 토픽

| 방향 | 이름 (파라미터) | 타입 | QoS | 언제 |
|---|---|---|---|---|
| 입력 | `map` (`map_topic`) | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` | `static_layer` |
| 입력 | `<소스>.topic` (기본 `scan`) | `sensor_msgs/LaserScan` | `QOS_SENSOR_DATA` | `obstacle_layer` |
| 입력 | `map_markers` (`markers_topic`) | `srf_msgs/MapMarkers` | `QOS_LATCHED` | `keepout_filter` 또는 `speed_filter` |
| 입력 | `tf`, `tf_static` | | | 항상 |
| 출력 | `<노드 이름>/costmap` | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` | rebuild 마다 |
| 출력 | `speed_limit` (`speed_limit_topic`) | `nav2_msgs/SpeedLimit` | `QOS_LATCHED` | `speed_filter`, 값이 바뀔 때 |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `global_frame` | string | `"map"` | | costmap 프레임 (local 은 `odom`) |
| `robot_base_frame` | string | `"base_footprint"` | | |
| `plugins` | string[] | `["static_layer", "inflation_layer"]` | `static_layer` · `obstacle_layer` · `inflation_layer` · `keepout_filter` · `speed_filter` 만 | 켤 레이어 · 필터 (칠하는 순서는 위 그림대로 고정) |
| `robot_radius` | double | `0.1` | > 0 | 로봇 반지름 = 내접 반경 (m) |
| `inflation_radius` | double | `0.55` | > 0 | 팽창 끝 거리 (m) |
| `cost_scaling_factor` | double | `3.0` | > 0 | 팽창 감소 속도 |
| `track_unknown_space` | bool | `true` | | 지도의 −1 을 255(모름)로 둘지, 0(빈칸)으로 둘지 |
| `map_topic` | string | `"map"` | | |
| `rolling_window` | bool | `false` | | 로봇을 따라다니는 창 |
| `width` · `height` | double | `3.0` · `3.0` | > 0 | 창 크기 (m, rolling 일 때) |
| `resolution` | double | `0.05` | > 0 | 칸 크기 (m, rolling 일 때. global 은 지도 해상도) |
| `update_frequency` | double | `5.0` | > 0 | rebuild · speed_filter 주기 (Hz) |
| `scan_period` | double | `0.0` | ≥ 0 | 스캔 최소 간격 (s), 0 = 모두 씀 |
| `observation_sources` | string[] | `["scan"]` | | obstacle_layer 소스 이름 |
| `<소스>.topic` | string | 소스 이름 | | (obstacle_layer 가 있을 때만 선언) |
| `obstacle_max_range` | double | `2.5` | > 0 | 이보다 먼 점은 장애물로 안 넣음 (m) |
| `raytrace_max_range` | double | `3.0` | > 0 | 지우기 빔 최대 길이 (m) |
| `markers_topic` | string | `"map_markers"` | | |
| `speed_limit_topic` | string | `"speed_limit"` | | |

### C++ 접근자

| 함수 | 반환 |
|---|---|
| `costmap()` | `std::shared_ptr<const Costmap>` — 마지막으로 완성된 격자 (없으면 `nullptr`). 통째로 교체되므로 받아 둔 포인터는 안전하게 읽을 수 있음 |
| `get_robot_pose()` | `std::optional<Pose2D>` — `global_frame` 기준 로봇 x, y, yaw |
| `global_frame()` · `robot_base_frame()` · `buffer()` | 프레임 이름 · TF 버퍼 |

## 사용 예

```cpp
#include "srf/nodes/nav2/costmap/costmap_2d_ros.hpp"

// 전역: 지도 + 금지 구역 + 팽창 + 속도 구역
auto global = std::make_unique<srf::nodes::nav2::Costmap2DROS>(
    context, "global_costmap",
    std::map<std::string, srf::ParamValue>{
        {"global_frame", std::string("map")},
        {"plugins", std::vector<std::string>{"static_layer", "keepout_filter", "inflation_layer", "speed_filter"}},
        {"robot_radius", 0.22},
        {"inflation_radius", 0.55},
        {"cost_scaling_factor", 3.0}});

// 지역: 레이저 장애물 + 금지 구역 + 팽창, 로봇 중심 3×3 m
auto local = std::make_unique<srf::nodes::nav2::Costmap2DROS>(
    context, "local_costmap",
    std::map<std::string, srf::ParamValue>{
        {"global_frame", std::string("odom")},
        {"plugins", std::vector<std::string>{"obstacle_layer", "keepout_filter", "inflation_layer"}},
        {"rolling_window", true}, {"width", 3.0}, {"height", 3.0}, {"resolution", 0.05},
        {"update_frequency", 10.0},
        {"observation_sources", std::vector<std::string>{"scan"}},
        {"scan.topic", std::string("scan")},
        {"robot_radius", 0.22}, {"inflation_radius", 0.35}});
```

구역은 `map_marker` 노드가 내는 `map_markers` 로 들어옵니다. 예: kind `keepout` 다각형 하나, kind `speed` + `properties: speed_limit=0.15` 다각형 하나 ([노드 목록](../README.md)).

## ROS 2 Nav2 와 같은 점 · 다른 점

- **같다**: 비용 값(0/253/254/255)과 `OccupancyGrid` 변환 규칙, 팽창 식, 레이어 이름, `<이름>/costmap` 토픽, `SpeedLimit` 규약.
- **다르다**:
  - 레이어는 플러그인이 아니라 **이름으로 켜고 끄는 고정 5종**이며 칠하는 순서도 고정입니다.
  - **costmap filter 를 마스크 이미지가 아니라 지도 마커 구역**으로 만듭니다 (`keepout_filter`, `speed_filter`). `filter_info` 서버 · 마스크 토픽이 없습니다.
  - footprint 는 반지름만. `footprint` 다각형 파라미터가 없습니다.
  - 장애물 기억에 시간 감쇠 · 높이(z) 처리 · 포인트클라우드 입력이 없습니다 (LaserScan 만).
  - static_layer 에 중간 비용(`unknown_cost_value`, `lethal_cost_threshold` 파라미터)이 없습니다. 기준 65 는 코드 상수입니다.
  - lifecycle · `clear_entirely_*` 서비스가 없습니다.

## 주의 · 한계

- `obstacle_layer` 를 rolling 이 아닌 costmap 에 쓰면 **지도(static_layer)가 있어야** 바탕이 생깁니다.
- 장애물 기억은 지워지지 않는 한 계속 쌓입니다. 빔이 닿지 않는 곳(예: 레이저 뒤쪽)의 장애물은 남아 있습니다.
- rolling costmap 에 static_layer 를 넣어도 **지도 프레임이 costmap 프레임과 같을 때만** 복사합니다 (`map` 지도를 `odom` costmap 에 넣지 않음).
- keepout 구역이 다른 프레임이고 그 TF 가 아직 없으면 그 구역은 건너뜁니다 (TF 가 생긴 뒤의 rebuild 에서 칠해짐 — global costmap 은 지도 · 마커가 바뀔 때만 rebuild 하므로 늦을 수 있음).
- 전역 · 지역 costmap 모두에 `speed_filter` 를 켜면 같은 `speed_limit` 토픽에 둘 다 냅니다. 하나에만 켜세요.

## 관련 문서

- [nav2 개요](README.md) · [planner_server](planner_server.md) · [controller_server](controller_server.md)
- [노드 목록](../README.md) — map_marker (구역 만들기) · map_server

## 소스 위치

- [`engine/include/srf/nodes/nav2/costmap/costmap_2d_ros.hpp`](../../../../engine/include/srf/nodes/nav2/costmap/costmap_2d_ros.hpp) · [`costmap_2d_ros.cpp`](../../../../engine/core/nodes/nav2/costmap/costmap_2d_ros.cpp)
- [`engine/include/srf/nodes/nav2/costmap/costmap.hpp`](../../../../engine/include/srf/nodes/nav2/costmap/costmap.hpp) · [`costmap.cpp`](../../../../engine/core/nodes/nav2/costmap/costmap.cpp) — 격자 · 팽창 · 변환표
- [`engine/tests/test_map_marker.cpp`](../../../../engine/tests/test_map_marker.cpp) — keepout · speed 필터 테스트
