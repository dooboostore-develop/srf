# cartographer — 2D SLAM (지도 만들기 + 위치 맞추기)

> **한 줄 요약**: 라이다 스캔을 격자 지도에 맞춰(스캔 매칭) 로봇 위치를 바로잡고 `map → odom` TF를 냅니다. `mapping` 모드에서는 새 지도를 만들어 `map` 토픽으로 내고, `localization` 모드에서는 이미 있는 지도에 맞춰 위치만 고칩니다. cartographer_ros(2D)를 단순하게 옮긴 노드입니다.

## 언제 쓰나

- 처음 가는 곳의 **지도를 만들 때** (`mode=mapping`).
- 저장한 지도 위에서 **로봇이 어디 있는지** 계속 맞추고 싶을 때 (`mode=localization`, [map_server](map_server.md)/[map_catalog](map_catalog.md)가 지도를 냄).
- 바퀴 오도메트리가 밀려도 지도 기준 위치(`map → base_footprint`)가 정확해야 하는 내비게이션.

## 동작 그림

TF 트리에서 이 노드가 맡는 부분:

```mermaid
flowchart LR
    map -- "cartographer<br/>(map → odom)" --> odom -- "ekf / diff_drive_odometry<br/>(odom → base_footprint)" --> base_footprint -- "robot_state_publisher<br/>(tf_static)" --> base_scan
```

```mermaid
flowchart LR
    S["scan<br/>(LaserScan)"] --> C[cartographer_node]
    M["map (래치)<br/>map_server가 낸 지도"] --> C
    IP["initialpose<br/>(2D Pose Estimate)"] --> C
    TF["tf / tf_static"] --> C
    C -- "tf: map → odom<br/>(tf_publish_period_sec마다)" --> T[TF]
    C -- "map (래치, mapping 모드)" --> V[뷰어 · map_saver · nav2]
    C -- "slam_status (래치)<br/>idle/mapping/localization" --> V
```

모드:

```mermaid
stateDiagram-v2
    [*] --> mapping: 기본값
    mapping --> localization: mode 파라미터 변경
    localization --> mapping: (새 빈 지도에서 다시 시작)
    mapping --> idle
    localization --> idle
    idle --> mapping
    idle --> localization
    note right of idle: 스캔 무시 · TF/지도 발행 안 함
    note right of localization: map 토픽으로 받은 지도에 맞춤
```

스캔 한 장 처리:

```mermaid
flowchart TD
    A[scan 도착] --> I{idle?}
    I -- 예 --> X[무시]
    I -- 아니오 --> E{"match_every 번째?"}
    E -- 아니오 --> X
    E -- 예 --> T["TF로 odom 안의 센서 자세 구하기<br/>(스캔 시각 → 실패 시 최신)"]
    T --> ST{"위치를 맞춘 뒤 1 cm·0.5° 도 안 움직였나?"}
    ST -- 예 --> X2[지난 보정 유지]
    ST -- 아니오 --> P[유효 점 ≥ 10개?]
    P -- 아니오 --> X
    P -- 예 --> G{지도가 비었나?}
    G -- "예 (mapping 첫 스캔)" --> INS
    G -- "예 (localization)" --> X
    G -- 아니오 --> MATCH["예상 위치 둘레 탐색<br/>(linear/angular_search_window, 다시 맞추기면 넓게)"]
    MATCH --> SC{"점수 ≥ min_score?"}
    SC -- 예 --> UP[찾은 자세 채택]
    SC -- 아니오 --> REJ[rejected++, 예상 자세 유지]
    UP & REJ --> MO[map → odom 갱신]
    MO --> INS{"mapping 이고 motion_filter 만큼 움직였나?"}
    INS -- 예 --> ADD[격자에 스캔 넣기 · 지도 dirty]
```

## 동작 원리

### 1. 격자 지도 (ProbabilityGrid)

- 칸마다 "벽일 확률"을 **log-odds**로 쌓습니다. 레이가 지나간 칸은 −0.4(빈 곳 쪽), 끝점 칸은 +0.85(벽 쪽), 값은 −2.0 ~ 3.5로 자릅니다.
- 칸은 필요할 때만 생깁니다. 모르는 칸의 확률은 0.5입니다.
- 지도 메시지로 낼 때는 닿은 칸을 모두 담는 가장 작은 사각형으로 만들고, 확률 0~100(모르면 −1)으로 바꿉니다.
- 저장한 지도(`OccupancyGrid`)를 받으면 칸 값(0~100)을 확률(0.01~0.99로 자름) → log-odds로 바꿔 격자를 만듭니다. **지도 origin의 회전은 무시합니다.**

### 2. 스캔 매칭

예상 자세(`map_to_odom ∘ odom 안의 센서 자세`) 둘레를 격자로 뒤져, 스캔 점들이 **벽 확률이 높은 칸에 가장 잘 얹히는** 자세를 찾습니다.

- 3단계로 점점 촘촘히: (5 cm, 0.025 rad) → (1.25 cm, 0.00625 rad) → (3 mm, 0.0015 rad). 첫 단계는 `±linear_search_window`, `±angular_search_window` 범위, 다음 단계는 앞 단계 간격의 절반 범위만 봅니다.
- 점수 = 점들이 놓인 위치의 평균 벽 확률 (이중선형 보간).
- **delta cost**: `translation_delta_cost_weight`(wt)·`rotation_delta_cost_weight`(wr)가 0보다 크면 점수에 `exp(−(wt·이동² + wr·회전²))`를 곱합니다. 예상 위치에서 멀어질수록 점수가 깎여, 지도에 없는 사람·물체 몇 점 때문에 옆으로 끌려가는 것을 막습니다.
- 스캔 점은 `num_matching_points`개 정도로 고르게 줄여서 씁니다 (속도).
- 점수가 `min_score`보다 낮으면 매칭 결과를 버리고(`rejected()` 증가) 오도메트리 예측을 그대로 믿습니다.

### 3. 다시 맞추기 (relocalization) — 탐색 범위 넓히기

다음 경우 **바로 다음 매칭 한 번**은 평소보다 넓게 찾습니다.

| 언제 | 탐색 범위 |
|---|---|
| `mapping`·`localization` 모드로 바뀔 때 (출발 위치를 모름) | 평소 범위 × 5 |
| `initialpose`를 받았는데 공분산이 0 (화면에서 대충 찍음) | 평소 범위 × 5 |
| `initialpose`에 공분산이 있음 | 위치: `max(linear_search_window, 3·σxy)`<br/>각도: `max(angular_search_window, 3·σyaw)` |

`σxy = √max(cov[0], cov[7])`, `σyaw = √cov[35]`. 즉 공분산이 작아도 평소 범위보다 좁히지는 않습니다. 예를 들어 [map_catalog](map_catalog.md)가 저장해 둔 자세를 σ 10 cm·5°로 알리면, 위치는 `max(0.1, 0.3) = ±0.3 m`, 각도는 `max(6°, 15°) = ±15°`를 찾습니다.

### 4. initialpose

`initialpose`(`PoseWithCovarianceStamped`, `header.frame_id`가 `map_frame`이어야 함)를 받으면, 지금 `odom → tracking_frame` TF와 합쳐 `map → odom`을 바로 다시 계산하고 위의 "다시 맞추기"를 켭니다. `odom → tracking_frame` TF가 아직 없으면 경고 후 무시합니다.

### 5. 서 있을 때

이미 위치를 맞춘 뒤에는 센서가 **1 cm, 0.5°** 도 안 움직였으면 매칭을 건너뛰고 지난 보정을 씁니다 (CPU 절약, 매핑 중 지도도 안 바뀜).

### 6. 지도에 넣기 (mapping)

매칭 뒤 마지막으로 넣은 자세에서 `motion_filter_max_distance` 이상 이동했거나 `motion_filter_max_angle` 이상 회전했을 때만 스캔을 격자에 넣습니다. 바뀐 지도는 `map_publish_period_sec`마다 `map` 토픽(래치)으로 냅니다. 자기가 낸 지도가 `map` 토픽으로 다시 들어오면(시각·크기가 같으면) 무시합니다.

### 7. TF 발행

`tf_publish_period_sec`마다 (`idle`이 아니고 위치를 한 번이라도 맞췄을 때) `map → odom`을 지금 시각으로 냅니다. `tf_smoothing`이 0보다 크면 매번 지난 값에서 목표 쪽으로 `tf_smoothing` 비율만큼만 옮깁니다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 | `scan_topic` 값 (기본 `scan`) | `sensor_msgs/LaserScan` | `QOS_DEFAULT` | 라이다 |
| 입력 | `map` | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` | localization용 지도 |
| 입력 | `initialpose` | `geometry_msgs/PoseWithCovarianceStamped` | `QOS_DEFAULT` | 수동/자동 초기 위치 |
| 입력 | `tf`, `tf_static` | `tf2_msgs/TFMessage` | `QOS_TF` / `QOS_TF_STATIC` | `odom → 센서`, `odom → tracking_frame` |
| 출력 | `tf` | `tf2_msgs/TFMessage` | `QOS_TF` | `map_frame → odom_frame` |
| 출력 | `map` | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` | mapping 모드에서만 |
| 출력 | `slam_status` | `std_msgs/String` | `QOS_LATCHED` | 지금 모드 |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `map_frame` | string | `"map"` | | |
| `odom_frame` | string | `"odom"` | | |
| `tracking_frame` | string | `"base_footprint"` | | initialpose가 가리키는 몸체 좌표계 |
| `scan_topic` | string | `"scan"` | | 생성 시에만 읽음 |
| `resolution` | double | `0.05` | > 0 | 새 지도 칸 크기 (m) |
| `map_publish_period_sec` | double | `1.0` | > 0 | 지도 발행 주기 (생성 시) |
| `tf_publish_period_sec` | double | `0.05` | > 0 | TF 발행 주기 (생성 시) |
| `linear_search_window` | double | `0.1` | > 0 | 평소 위치 탐색 범위 ± (m) |
| `angular_search_window` | double | `6°` (0.1047 rad) | > 0 | 평소 각도 탐색 범위 ± (rad) |
| `translation_delta_cost_weight` | double | `0.0` | ≥ 0 | 이동 벌점 (0 = 없음) |
| `rotation_delta_cost_weight` | double | `0.0` | ≥ 0 | 회전 벌점 (0 = 없음) |
| `min_score` | double | `0.55` | 0~1 | 이보다 낮은 매칭은 버림 |
| `motion_filter_max_distance` | double | `0.05` | > 0 | 지도에 넣을 최소 이동 (m) |
| `motion_filter_max_angle` | double | `3°` (0.0524 rad) | > 0 | 지도에 넣을 최소 회전 (rad) |
| `num_matching_points` | int | `60` | > 0 | 매칭에 쓸 점 수 (대략) |
| `match_every` | int | `1` | ≥ 1 | N번째 스캔마다 처리 |
| `tf_smoothing` | double | `0.0` | 0 ≤ x < 1 | 0이면 바로 반영 |
| `mode` | string | `"mapping"` | `idle`·`mapping`·`localization` | 실행 중 변경 가능 |

## 사용 예

```cpp
#include "srf/nodes/cartographer.hpp"

// 지도 만들기
nodes.push_back(std::make_unique<srf::nodes::Cartographer>(context));

// 저장한 지도 위에서 위치 맞추기 (map_server/map_catalog가 map 토픽을 낸다)
nodes.push_back(std::make_unique<srf::nodes::Cartographer>(
    context, "cartographer_node",
    std::map<std::string, srf::ParamValue>{
        {"mode", std::string("localization")},
        {"translation_delta_cost_weight", 10.0},
        {"rotation_delta_cost_weight", 10.0},
    }));
```

모드 전환은 [map_catalog](map_catalog.md)가 대신 해 줍니다 (`map_catalog/mapping` → `mapping`, `map_catalog/load` → `localization`). 직접 바꾸려면 `cartographer_node/set_parameters`로 `mode`를 바꿉니다.

상태 확인: `mode()`, `scans()`(받아들인 스캔 수), `rejected()`, `localized()`, `map_cells()`, `map_to_odom()`.

## ROS 2 와 다른 점

- 루프 클로저(전역 최적화, submap)가 없습니다. 지도는 하나의 격자이고 실시간 상관 스캔 매칭만 합니다. 넓은 곳을 오래 돌면 지도가 휠 수 있습니다.
- 설정은 Lua 파일이 아니라 노드 파라미터입니다. 파라미터 이름 일부(`translation_delta_cost_weight`, `linear_search_window`, `angular_search_window`, `min_score`, `motion_filter_max_*`)는 cartographer와 같은 의미입니다.
- localization 모드를 노드 하나에서 `mode` 파라미터로 바꿉니다 (cartographer는 pure localization 설정·별도 실행).
- `initialpose`의 **공분산으로 탐색 범위를 정합니다** (cartographer_ros에는 없는 동작).

## 주의 · 한계

- `mode`를 `mapping`으로 바꾸면 지금 지도를 버리고 **출발점(현재 odom 원점) 기준으로 새로** 만듭니다.
- `localization`으로 바꿀 때 `map_to_odom`을 0으로 두고 "지도 원점 = 지금 odom 원점"으로 가정한 뒤 넓게 찾습니다. 로봇이 다른 곳에 있으면 `initialpose`를 주세요 ([map_catalog](map_catalog.md)는 저장된 자세를 자동으로 알립니다).
- 스캔과 몸체·odom 사이 TF가 없으면 아무 일도 하지 않습니다.
- `tf_smoothing`은 값이 **작을수록** 천천히 따라갑니다(0.1 = 매번 10%씩). 단 0은 "스무딩 없음(즉시)"이라 0 근처에서 동작이 불연속입니다.
- 지도 origin에 회전이 있는 지도는 맞지 않습니다.

## 관련 문서

- [map_catalog](map_catalog.md) — 지도 이름 관리, 모드 전환, 자세 저장·복원
- [map_server](map_server.md) · [map_saver](map_saver.md)
- [ekf](ekf.md) · [diff_drive_odometry](diff_drive_odometry.md) — `odom → base_footprint`
- [frontier_explorer](frontier_explorer.md) — mapping 중 자동 탐사

## 소스 위치

- [`engine/include/srf/nodes/cartographer.hpp`](../../../engine/include/srf/nodes/cartographer.hpp)
- [`engine/core/nodes/cartographer.cpp`](../../../engine/core/nodes/cartographer.cpp)
- [`engine/include/srf/cartographer/scan_matcher.hpp`](../../../engine/include/srf/cartographer/scan_matcher.hpp)
- [`engine/include/srf/cartographer/probability_grid.hpp`](../../../engine/include/srf/cartographer/probability_grid.hpp)
