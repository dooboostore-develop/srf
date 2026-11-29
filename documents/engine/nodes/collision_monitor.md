# collision_monitor — 마지막 안전장치 (라이다로 속도 명령 검사)

> **한 줄 요약**: 하드웨어로 가기 직전의 속도 명령을 **라이다 점 + 로봇 주변 다각형/원**으로 검사해, 영역 안에 장애물이 있으면 멈추거나(`stop`) 줄이거나(`slowdown`) 제한(`limit`)해서 `cmd_vel`로 냅니다. nav2 `collision_monitor`의 최소 버전입니다.

## 언제 쓰나

- 지도에 없는 장애물(사람, 상자)에 **계획기와 상관없이** 반응해야 할 때.
- 원격 조종 중에도 벽에 박지 않게 하고 싶을 때.
- 센서가 끊기면 **안전하게 멈추게** 하고 싶을 때 (`source_timeout`).

## 동작 그림

```mermaid
flowchart LR
    I["cmd_vel_mux<br/>(속도 명령)"] --> C[collision_monitor]
    S["scan<br/>(LaserScan)"] --> C
    TF["tf / tf_static"] --> C
    TP["cmd_vel_teleop<br/>(사람 조종 감지용)"] -.-> C
    C -- "cmd_vel" --> HW[하드웨어]
    C -- "collision_status<br/>(String, 래치)" --> UI[뷰어 / 로그]
```

로봇 위에서 본 기본 영역 (`base_footprint` 기준, x = 앞):

```mermaid
flowchart TB
    subgraph PolygonSlow["PolygonSlow (slowdown): x 0~0.5, y ±0.2"]
      subgraph PolygonStop["PolygonStop (stop): x 0~0.3, y ±0.15"]
        R((로봇 원점))
      end
    end
```

```mermaid
flowchart TD
    A[cmd_vel_in 도착] --> E{enabled?}
    E -- 아니오 --> PASS[그대로 통과<br/>상태 disabled]
    E -- 예 --> T{"ignore_collision_during_teleop 이고<br/>teleop 최근 teleop_timeout 안?"}
    T -- 예 --> PASS2[그대로 통과<br/>상태 teleop]
    T -- 아니오 --> F{"모든 소스가 source_timeout 안에<br/>관측을 보냈나?"}
    F -- 아니오 --> STOP["0 발행<br/>no fresh observation: stop"]
    F -- 예 --> P[영역마다 min_points개 이상 점이 들어왔는지 검사]
    P --> ESC[stop일 때 탈출 예외 적용]
    ESC --> BEST[가장 느린 결과 선택] --> OUT[cmd_vel 발행 + 상태 발행]
```

## 동작 원리

1. **관측 만들기**: `observation_sources`의 소스마다 `LaserScan`을 받아, TF로 `base_frame_id` 좌표로 옮긴 2D 점 목록을 만듭니다. `range_min`보다 가깝거나 `min(range_max, max_observation_range)`보다 먼 점, 무한대 값은 버립니다. TF 조회에 실패한 스캔은 버립니다. 스캔 시각이 0이면 지금 시각을 씁니다.
2. **신선도 검사**: 명령이 올 때 소스 중 하나라도 관측이 없거나 `source_timeout`초보다 오래됐으면 **무조건 0을 냅니다**.
3. **영역 검사**: 켜진 영역마다 안에 든 점이 `min_points`개 이상이면 그 영역의 동작을 적용합니다.
   - `stop` → (0, 0)
   - `slowdown` → 선속도·각속도 × `slowdown_ratio`
   - `limit` → `±linear_limit`, `±angular_limit`으로 자름
   - `approach` → 현재는 `slowdown`과 같게 처리합니다 (nav2의 충돌 시간 계산은 없음)
4. **탈출 예외** (`stop` 영역이 막았을 때만):
   - 앞쪽 영역(점 중 x > 0인 것이 있음)이 막았는데 명령이 **후진**이면 `reverse_escape_ratio` 배로 후진을 허용.
   - 명령이 **제자리 회전**(선속도 ≈ 0)이고 가장 가까운 점이 `rotation_clearance` 이상 떨어져 있으면 각속도 × `rotation_escape_ratio`로 회전 허용.
   (벽 앞에서 멈춘 로봇이 빠져나올 수 있게 하는 장치입니다.)
5. **결과 고르기**: 모든 영역 결과 중 선속도 절댓값이 가장 작은 것(같으면 각속도가 작은 것)을 냅니다. `linear.x`, `angular.z`만 냅니다.
6. **사람 조종 우회**: `ignore_collision_during_teleop=true`면 `teleop_topic`에 최근 `teleop_timeout`초 안에 명령이 있었던 동안 검사를 끕니다 (명령 자체는 `cmd_vel_in_topic`에서 옵니다. teleop 토픽은 "사람이 조종 중"을 아는 데만 씁니다).
7. **상태**: `"enabled"`, `"disabled"`, `"enabled | PolygonStop: stop"`, `"enabled | no fresh observation: stop"` 같은 문자열을 **바뀔 때만** 래치로 냅니다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 | `cmd_vel_in_topic` 값 (기본 `cmd_vel_mux`) | `geometry_msgs/Twist` | `QOS_COMMAND` | 검사할 명령 |
| 입력 | `<소스>.topic` 값 (기본 `scan`) | `sensor_msgs/LaserScan` | `QOS_SENSOR_DATA` | 관측 |
| 입력 | `teleop_topic` 값 (기본 `cmd_vel_teleop`) | `geometry_msgs/Twist` | `QOS_COMMAND` | 사람 조종 감지 |
| 입력 | `tf`, `tf_static` | `tf2_msgs/TFMessage` | `QOS_TF` / `QOS_TF_STATIC` | 스캔 → 몸체 변환 |
| 출력 | `cmd_vel_out_topic` 값 (기본 `cmd_vel`) | `geometry_msgs/Twist` | `QOS_COMMAND` | 안전한 명령 |
| 출력 | `status_topic` 값 (기본 `collision_status`) | `std_msgs/String` | `QOS_LATCHED` | 상태 문자열 |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `base_frame_id` | string | `"base_footprint"` | | 영역 좌표계 |
| `cmd_vel_in_topic` | string | `"cmd_vel_mux"` | | |
| `cmd_vel_out_topic` | string | `"cmd_vel"` | | |
| `teleop_topic` | string | `"cmd_vel_teleop"` | | |
| `status_topic` | string | `"collision_status"` | | |
| `source_timeout` | double | `2.0` | > 0 | 관측이 이보다 오래되면 정지 (초) |
| `teleop_timeout` | double | `0.5` | > 0 | 사람 조종 유지 시간 (초) |
| `max_observation_range` | double | `1.5` | > 0 | 이보다 먼 점은 무시 (m) |
| `reverse_escape_ratio` | double | `0.3` | 0~1 | 앞이 막혔을 때 후진 허용 비율 |
| `rotation_clearance` | double | `0.22` | ≥ 0 | 제자리 회전 허용 최소 거리 (m) |
| `rotation_escape_ratio` | double | `0.5` | 0~1 | 제자리 회전 허용 비율 |
| `enabled` | bool | `true` | | 끄면 그대로 통과 (실행 중 변경 가능) |
| `ignore_collision_during_teleop` | bool | `false` | | 사람 조종 중 검사 끄기 |
| `polygons` | string[] | `["PolygonStop", "PolygonSlow"]` | | 영역 이름 목록 |
| `observation_sources` | string[] | `["scan"]` | | 소스 이름 목록 |

영역마다 (`<영역>.` 접두):

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `type` | string | `PolygonStop`/`PolygonSlow`: `"polygon"`, 그 밖: `"circle"` | `polygon`·`circle` | |
| `points` | double[] | Stop: `[0.3, 0.15, 0.3, -0.15, 0.0, -0.15, 0.0, 0.15]`<br/>Slow: `[0.5, 0.2, 0.5, -0.2, 0.0, -0.2, 0.0, 0.2]`<br/>그 밖: `[]` | 비었거나 x,y 쌍 3개 이상 | `[x1, y1, x2, y2, …]` |
| `radius` | double | `0.3` | > 0 | circle 반지름 |
| `action_type` | string | Stop: `"stop"`, Slow: `"slowdown"`, 그 밖: `"stop"` | `stop`·`slowdown`·`limit`·`approach` | |
| `min_points` | int | `4` | > 0 | 이만큼 점이 들어와야 반응 |
| `slowdown_ratio` | double | `0.3` | 0~1 | |
| `linear_limit` | double | `0.1` | ≥ 0 | `limit`용 (m/s) |
| `angular_limit` | double | `0.5` | ≥ 0 | `limit`용 (rad/s) |
| `enabled` | bool | `true` | | 영역 켜기/끄기 (생성 시 읽음) |

소스마다: `<소스>.topic` (string, 기본: 소스 이름).

## 사용 예

```cpp
#include "srf/nodes/collision_monitor.hpp"

nodes.push_back(std::make_unique<srf::nodes::CollisionMonitor>(
    context, "collision_monitor",
    std::map<std::string, srf::ParamValue>{
        {"cmd_vel_in_topic", std::string("cmd_vel_smoothed")},
        {"polygons", std::vector<std::string>{"PolygonStop", "Around"}},
        {"Around.type", std::string("circle")},
        {"Around.radius", 0.6},
        {"Around.action_type", std::string("limit")},
        {"Around.linear_limit", 0.15},
        {"ignore_collision_during_teleop", true},
    }));
```

실행 중 끄기/켜기: `collision_monitor/set_parameters`로 `enabled`를 바꿉니다 ([파라미터 서비스](../README.md#파라미터-서비스)).

## ROS 2 와 다른 점

- 관측 소스는 `LaserScan`만 받습니다 (PointCloud·Range 없음).
- `approach` 동작은 충돌까지 시간 계산 없이 `slowdown`과 같게 처리합니다.
- 영역을 토픽으로 동적으로 받는 기능(`polygon_sub_topic`)과 속도에 따라 바뀌는 영역(`VelocityPolygon`)은 없습니다.
- 대신 **후진·제자리 회전 탈출 예외**와 **사람 조종 중 우회**가 들어 있습니다.
- 출력은 들어온 명령이 있을 때만 나갑니다 (자체 타이머 없음).

## 주의 · 한계

- 영역 구성·소스·토픽 이름은 **생성할 때만** 읽습니다. 실행 중에 바꿀 수 있는 것은 `enabled`와 매번 읽는 수치(`source_timeout`, `*_escape_ratio` 등)입니다.
- 상태 문자열에서 `limit`·`approach`도 `"slowdown"`으로 표시됩니다.
- 스캔과 몸체 사이 TF(`base_footprint → base_scan`)가 없으면 관측이 하나도 안 생겨 **계속 정지**합니다. [robot_state_publisher](robot_state_publisher.md)를 먼저 확인하세요.
- `enabled=false` 동안 들어온 스캔은 버리므로, 다시 켠 직후 잠깐 "no fresh observation"으로 멈출 수 있습니다.

## 관련 문서

- [twist_mux](twist_mux.md) → [velocity_smoother](velocity_smoother.md) → **collision_monitor** → 하드웨어
- [map_marker](map_marker.md) — 지도 위 keepout·speed 구역 (계획 단계에서 쓰임)
- [nav2](nav2/README.md)

## 소스 위치

- [`engine/include/srf/nodes/collision_monitor.hpp`](../../../engine/include/srf/nodes/collision_monitor.hpp)
- [`engine/core/nodes/collision_monitor.cpp`](../../../engine/core/nodes/collision_monitor.cpp)
