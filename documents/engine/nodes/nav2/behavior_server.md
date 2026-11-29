# behavior_server — 회복 동작 (회전 · 후진 · 대기)

> **한 줄 요약**: `spin`(제자리 회전) · `backup`(후진) · `wait`(대기) 세 액션을 제공합니다. `cmd_vel` 에 직접 속도를 내고 `odom` 으로 얼마나 돌았는지 · 갔는지를 셉니다.

## 언제 쓰나

- bt_navigator 가 경로 추종에 실패했을 때 **끼인 자리에서 빠져나오는** 용도 (자동으로 부름).
- 직접 "제자리에서 반 바퀴", "뒤로 30 cm" 같은 단순 동작이 필요할 때.

## 동작 그림

```mermaid
flowchart TD
  S["goal 수신"] --> L{"50 ms 마다"}
  L --> C{"취소?"}
  C -- 예 --> Z1["cmd_vel 0 · '취소'"]
  C -- 아니오 --> T{"경과 ≥ time_allowance?"}
  T -- 예 --> Z2["cmd_vel 0 · TIMEOUT"]
  T -- 아니오 --> D{"목표량 다 했나?<br/>(spin: 누적 회전 ≥ |target_yaw|<br/>backup: 누적 거리 ≥ |backup_dist|)"}
  D -- 예 --> Z3["cmd_vel 0 · NONE"]
  D -- 아니오 --> P["속도 발행<br/>spin: w = ±max_ang<br/>backup: v = −|backup_speed|"]
  P --> O["odom 으로 누적량 갱신 · feedback"]
  O --> L
```

## 동작 원리

- **spin**: `target_yaw` 부호 방향으로 각속도 `max_ang` 을 계속 냅니다. 매 주기 `odom` yaw 의 변화량(절대값)을 더해 `|target_yaw|` 에 닿으면 멈춥니다.
- **backup**: 선속도 `−|backup_speed|` 를 냅니다. `odom` 위치의 이동 거리를 더해 `|backup_dist|` 에 닿으면 멈춥니다.
- **wait**: `wait_duration` 초 동안 피드백(`time_left`)만 냅니다. 끝나면 `cmd_vel` 0 을 한 번 냅니다.
- 어떤 경우든 끝날 때(성공 · 시간 초과 · 취소) `cmd_vel` 0 을 냅니다.

## 인터페이스

### 액션 (서버)

| 이름 | 타입 | goal (기본값) | 피드백 | 오류 코드 |
|---|---|---|---|---|
| `spin` | `nav2_msgs/Spin` | `target_yaw`(π), `time_allowance`(10 s) | `angular_distance_traveled`, `total_elapsed_time` | `NONE`=0, `TIMEOUT`=402 |
| `backup` | `nav2_msgs/BackUp` | `backup_dist`(0.3 m), `backup_speed`(0.1 m/s), `time_allowance`(10 s) | `distance_traveled`, `total_elapsed_time` | `NONE`=0, `TIMEOUT`=412 |
| `wait` | `nav2_msgs/Wait` | `wait_duration`(1 s) | `time_left` | `NONE`=0 |

취소는 액션 상태 `Canceled`, `error_msg="취소"` 입니다.

### 토픽

| 방향 | 이름 (파라미터) | 타입 | QoS |
|---|---|---|---|
| 입력 | `odom` (`odom_topic`) | `nav_msgs/Odometry` | `QOS_SENSOR_DATA` |
| 출력 | `cmd_vel_nav` (`cmd_vel_topic`) | `geometry_msgs/Twist` | `QOS_COMMAND` |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `cmd_vel_topic` | string | `"cmd_vel_nav"` | | 속도를 낼 토픽 |
| `odom_topic` | string | `"odom"` | | |
| `max_ang` | double | `1.0` | > 0 | spin 각속도 (rad/s) |
| `max_lin` | double | `0.1` | > 0 | 선언만 되고 **쓰이지 않음** (backup 은 goal 의 `backup_speed` 를 씀) |

## 사용 예

```cpp
#include "srf/nodes/nav2/behavior_server.hpp"

auto behavior = std::make_unique<srf::nodes::nav2::BehaviorServer>(
    context, "behavior_server",
    std::map<std::string, srf::ParamValue>{{"cmd_vel_topic", std::string("cmd_vel_nav")}});

// 직접 반 바퀴 돌기
srf::ActionClient<srf::msgs::nav2::SpinGoal, srf::msgs::nav2::SpinFeedback, srf::msgs::nav2::SpinResult>
    spin(context, srf::msgs::nav2::SPIN_ACTION);
srf::msgs::nav2::SpinGoal goal;
goal.target_yaw = 3.14159;
goal.time_allowance = 8.0;
spin.send_goal(goal)->result(10.0);
```

## ROS 2 Nav2 와 같은 점 · 다른 점

- **같다**: 액션 이름 · 필드 · 오류 코드 값.
- **다르다**:
  - Nav2 는 회복 동작이 플러그인(`behavior_plugins`)이지만, 여기서는 세 가지가 **고정**입니다 (drive_on_heading, assisted_teleop 없음).
  - **충돌 검사를 하지 않습니다**. `BackUpResult::COLLISION` 코드는 정의만 있고 쓰이지 않습니다. 실제 앱에서는 뒤의 `collision_monitor` 가 막아 줍니다.
  - 진행량을 TF 가 아니라 `odom` 토픽으로 셉니다.

## 주의 · 한계

- goal 시작 순간에 `odom` 을 한 번도 받지 못했으면 누적량이 늘지 않아 **항상 시간 초과**로 끝납니다.
- 세 액션은 서로 다른 액션 서버라 동시에 들어오면 동시에 `cmd_vel` 을 낼 수 있습니다. 보통은 bt_navigator 만 차례로 부르므로 문제없습니다.

## 관련 문서

- [nav2 개요](README.md) · [bt_navigator.md](bt_navigator.md)
- [노드 목록](../README.md) — collision_monitor · twist_mux

## 소스 위치

- [`engine/include/srf/nodes/nav2/behavior_server.hpp`](../../../../engine/include/srf/nodes/nav2/behavior_server.hpp)
- [`engine/core/nodes/nav2/behavior_server.cpp`](../../../../engine/core/nodes/nav2/behavior_server.cpp)
