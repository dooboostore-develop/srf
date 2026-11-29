# velocity_smoother — 속도 명령을 가속도 한계로 부드럽게

> **한 줄 요약**: 들어온 속도 명령(`cmd_vel_mux`)을 최대 속도로 자르고, 최대 가속도를 넘지 않게 조금씩 따라가는 값을 일정 주기로 `cmd_vel_smoothed`에 냅니다. 입력이 끊기면 0으로 서서히 줄입니다. nav2 `velocity_smoother`의 최소 버전입니다.

## 언제 쓰나

- 갑자기 0 → 최고 속도로 바뀌는 명령 때문에 로봇이 덜컹거리거나 바퀴가 미끄러질 때.
- 명령을 내던 쪽이 죽어도 로봇이 **스스로 멈추게** 하고 싶을 때 (`input_timeout`).
- 보통 `twist_mux → velocity_smoother → collision_monitor → 하드웨어` 순서로 둡니다.

## 동작 그림

```mermaid
flowchart LR
    I["cmd_vel_mux<br/>(Twist)"] --> V[velocity_smoother]
    V -- "frequency Hz마다<br/>cmd_vel_smoothed" --> C[collision_monitor]
```

```mermaid
xychart-beta
    title "목표 0.26 m/s, max_linear_accel 0.5 m/s² 일 때 출력"
    x-axis "시간 (s)" [0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7]
    y-axis "선속도 (m/s)" 0 --> 0.3
    line [0, 0.05, 0.10, 0.15, 0.20, 0.25, 0.26, 0.26]
```

## 동작 원리

1. **입력**: `cmd_vel_in_topic`에서 `linear.x`, `angular.z`를 받아 `±max_linear_speed`, `±max_angular_speed`로 자른 값을 **목표**로 저장합니다. 다른 성분(`linear.y` 등)은 버립니다.
2. **틱** (`frequency` Hz):
   - `dt` = 지난 틱과의 시간 차 (0~0.2초로 자름. 첫 틱은 `1/frequency`).
   - 마지막 입력 후 `input_timeout`초가 지났으면 목표를 0으로.
   - 출력 = 출력에서 목표 쪽으로 최대 `max_*_accel × dt`만큼 이동.
   - 목표가 0이고 출력이 `1e-4`보다 작으면 정확히 0으로.
   - `cmd_vel_out_topic`으로 발행. **입력이 없어도 매 틱 냅니다** (멈춰 있으면 0을 계속 냄).
3. 감속도 가속과 같은 한계를 씁니다 (따로 감속 한계는 없음).

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 | `cmd_vel_in_topic` 값 (기본 `cmd_vel_mux`) | `geometry_msgs/Twist` | `QOS_COMMAND` | 원래 명령 |
| 출력 | `cmd_vel_out_topic` 값 (기본 `cmd_vel_smoothed`) | `geometry_msgs/Twist` | `QOS_COMMAND` | 부드러운 명령 (`linear.x`, `angular.z`만) |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `cmd_vel_in_topic` | string | `"cmd_vel_mux"` | | 입력 토픽 (생성 시에만 읽음) |
| `cmd_vel_out_topic` | string | `"cmd_vel_smoothed"` | | 출력 토픽 |
| `max_linear_accel` | double | `0.5` | > 0 | 선가속도 한계 (m/s²) |
| `max_angular_accel` | double | `2.0` | > 0 | 각가속도 한계 (rad/s²) |
| `max_linear_speed` | double | `0.26` | > 0 | 선속도 한계 (m/s) |
| `max_angular_speed` | double | `1.82` | > 0 | 각속도 한계 (rad/s) |
| `frequency` | double | `50.0` | > 0 | 출력 주기 (Hz, 생성 시에만 읽음) |
| `input_timeout` | double | `0.5` | > 0 | 이 시간 입력이 없으면 목표 0 (초) |

기본 속도 한계(0.26 m/s, 1.82 rad/s)는 TurtleBot3 Burger 값과 같습니다.

## 사용 예

```cpp
#include "srf/nodes/twist_mux.hpp"
#include "srf/nodes/velocity_smoother.hpp"

nodes.push_back(std::make_unique<srf::nodes::TwistMux>(
    context, "twist_mux", std::map<std::string, srf::ParamValue>{{"cmd_vel_out", std::string("cmd_vel_mux")}}));
nodes.push_back(std::make_unique<srf::nodes::VelocitySmoother>(
    context, "velocity_smoother",
    std::map<std::string, srf::ParamValue>{
        {"max_linear_speed", 0.5},
        {"max_linear_accel", 1.0},
    }));
```

## ROS 2 와 다른 점

- nav2 버전의 `OPEN_LOOP`/`CLOSED_LOOP`(오도메트리 피드백), 축별 배열 파라미터(`max_velocity: [x, y, theta]`), 감속 한계 분리, deadband는 없습니다. 차동 구동용 `linear.x`·`angular.z` 두 축만 다룹니다.
- 기본 토픽 이름이 다릅니다 (nav2: `cmd_vel` → `cmd_vel_smoothed`, SRF: `cmd_vel_mux` → `cmd_vel_smoothed`).

## 주의 · 한계

- 두 축을 따로 제한하므로 곡선 주행 중 선속도와 각속도의 비율(회전 반경)이 잠깐 달라질 수 있습니다.
- 한계 값은 매 틱 읽으므로 실행 중 바꾸면 바로 반영되지만, `frequency`와 입력 토픽은 생성할 때만 정해집니다.

## 관련 문서

- [twist_mux](twist_mux.md) · [collision_monitor](collision_monitor.md)

## 소스 위치

- [`engine/include/srf/nodes/velocity_smoother.hpp`](../../../engine/include/srf/nodes/velocity_smoother.hpp)
- [`engine/core/nodes/velocity_smoother.cpp`](../../../engine/core/nodes/velocity_smoother.cpp)
