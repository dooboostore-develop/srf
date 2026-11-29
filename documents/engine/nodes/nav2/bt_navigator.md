# bt_navigator — 주행 지휘자

> **한 줄 요약**: `navigate_to_pose` · `navigate_through_poses` 액션을 받아 planner_server 에 경로를 묻고, controller_server 에 따라가게 시키고, 실패하면 behavior_server 로 회복한 뒤 다시 계획합니다.

## 언제 쓰나

- "이 좌표로 가" 하나만 보내고 **계획 · 추종 · 재계획 · 회복은 알아서** 하게 하고 싶을 때.
- 웨이포인트 여러 개를 **이어진 경로 하나로** 지나가게 하고 싶을 때 (`navigate_through_poses`).

## 동작 그림

`navigate_to_pose` 의 상태 흐름입니다 (ROS 2 Nav2 기본 BT `navigate_to_pose_w_replanning_and_recovery` 를 코드로 옮긴 것).

```mermaid
stateDiagram-v2
  [*] --> Planning: goal 수신
  Planning --> Fail: 계획 실패<br/>(planner error_code 그대로)
  Planning --> Following: follow_path 보냄
  Following --> Following: replanning_period 마다<br/>재계획 성공 → 새 follow_path
  Following --> Reached: controller 결과 NONE
  Following --> Recovering: controller 실패<br/>&& 회복 횟수 < number_of_recoveries
  Following --> Fail: controller 실패<br/>&& 회복 횟수 다 씀
  Recovering --> Replan: spin → backup → wait
  Replan --> Following: 재계획 성공
  Replan --> Fail: 재계획 실패
  Following --> Canceled: 취소 요청
  Following --> Preempted: 새 goal 도착
  Reached --> [*]
  Fail --> [*]
  Canceled --> [*]
  Preempted --> [*]
```

## 동작 원리

### navigate_to_pose

1. **시작**: `execute_mutex_` 로 두 액션이 동시에 돌지 않게 막고, `preempt_` · 취소 플래그를 지웁니다.
2. **처음 계획**: `compute_path_to_pose` 에 `goal` 만 보냅니다 (`use_start=false` → planner 가 로봇 TF 로 시작점을 정함). 결과를 최대 30 초 기다립니다. 실패하면 `goal_status="plan failed"` 를 내고 planner 의 `error_code` 를 그대로 돌려줍니다.
3. **추종**: 경로를 `follow_path` 로 보내고 `goal_status="following"`.
4. **10 ms 마다 반복**:
   - 취소 요청 → follow goal 을 취소하고 `"canceled"`, `error_code=NONE`, `error_msg="취소"`.
   - 새 goal 이 들어옴(`preempt_`) → follow 를 건드리지 않고 `error_msg="새 경로로 바뀌었다"` 로 끝냅니다 (다음 goal 이 새 경로를 보내면 controller 가 알아서 바꿉니다).
   - follow goal 이 끝났으면 결과를 봅니다.
     - `NONE` 이고 "새 경로로 바뀌었다"가 아니면 → **도착**. 빈 `plan` 을 내고 `"reached"`.
     - 실패이고 회복 횟수가 남았으면 → **회복** 후 즉시 재계획.
     - 회복 횟수를 다 썼으면 → 빈 `plan`, `"failed"`, controller 의 `error_code` 를 돌려줍니다.
   - `replanning_period` 가 지났으면 다시 계획합니다. 성공하면 새 `follow_path` 를 보내고(이전 follow 는 controller 에서 "새 경로로 바뀌었다"로 끝남), 실패하면 **지금 경로를 계속 따라갑니다** (단, 이미 follow 가 끝난 상태면 계획 실패로 끝냄).
   - 피드백을 냅니다.
5. **회복 (`recover`)**: `goal_status="recovering"` 후 차례로
   - `spin` — `target_yaw=π`, `time_allowance=5 s` (결과 최대 10 s 대기)
   - `backup` — `backup_dist=0.5 m`, `backup_speed=0.1 m/s`, `time_allowance=5 s` (`recovery_backup=false` 면 건너뜀)
   - `wait` — `1 s`
   각 단계의 실패는 로그만 남기고 다음 단계로 갑니다.

### navigate_through_poses

1. 로봇 TF 위치에서 시작해 **웨이포인트마다 `compute_path_to_pose`(use_start=true)** 를 불러 구간 경로를 얻고, 이어 붙입니다 (이음매의 같은 점은 하나만 남김). 하나라도 실패하면 `"plan failed"`.
2. 합친 경로를 `plan` 토픽(latch)으로 내고 `follow_path` 하나로 보냅니다.
3. 로봇이 지금 웨이포인트에서 **0.25 m 안**에 들어오면 `current_waypoint` 를 하나 올립니다 (피드백용).
4. follow 가 `NONE` 으로 끝나면 `"reached"`, 아니면 `"failed"`. **회복 · 재계획은 하지 않습니다.**

## 인터페이스

### 액션 (서버)

| 이름 | 타입 | goal 수락 |
|---|---|---|
| `navigate_to_pose` | `nav2_msgs/NavigateToPose` | 항상 수락. 수락 순간 진행 중인 goal 에 "물러나라"(`preempt_`) 신호 |
| `navigate_through_poses` | `nav2_msgs/NavigateThroughPoses` | 위와 같음 (두 액션이 서로를 물러나게 함) |

| goal 필드 | 사용 |
|---|---|
| `pose` / `poses` | 목표 (PoseStamped, 보통 `map` 프레임) |
| `behavior_tree` | **무시** |

| 피드백 필드 | 값 |
|---|---|
| `current_pose` | `global_frame → robot_base_frame` TF |
| `distance_remaining` | 목표까지 **직선 거리** (경로 길이 아님) |
| `navigation_time` | goal 시작 후 경과 초 |
| `number_of_recoveries` | 지금까지 회복 횟수 (`through_poses` 는 항상 0) |
| `current_waypoint` | (`through_poses` 만) 지금 향하는 웨이포인트 번호 |

| 결과 | 액션 상태 | `error_code` | `error_msg` |
|---|---|---|---|
| 도착 | Succeeded | `NONE`(0) | 빈 문자열 |
| 취소 | Canceled | `NONE`(0) | `"취소"` |
| 새 goal 로 물러남 | Succeeded | `NONE`(0) | `"새 경로로 바뀌었다"` |
| 계획 실패 | Succeeded | planner 코드 (`2xx`) | planner 메시지 |
| 추종 실패 | Succeeded | controller 코드 (`1xx`) | controller 메시지 |
| 서버 연결 실패 등 | Succeeded | `UNKNOWN`(9000) | 예외 메시지 |

> 실패도 액션 상태는 `Succeeded` 입니다. **반드시 `error_code` 를 보세요.**

### 액션 (클라이언트로 부르는 것)

`compute_path_to_pose`, `follow_path`, `spin`, `backup`, `wait`

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 출력 | `goal_status` (파라미터) | `std_msgs/String` | `QOS_LATCHED` | `planning`(through 만) · `following` · `recovering` · `reached` · `failed` · `plan failed` · `canceled`. 같은 글이면 다시 내지 않음 |
| 출력 | `plan` | `nav_msgs/Path` | `QOS_LATCHED` | 도착 · 실패 · 취소 때 **빈 경로**(화면 지우기), `through_poses` 는 합친 경로 |
| 입력 | `tf`, `tf_static` | `tf2_msgs/TFMessage` | | 로봇 위치 |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `replanning_period` | double | `1.0` | > 0 | 주행 중 다시 계획하는 간격 (s) |
| `number_of_recoveries` | int | `3` | ≥ 0 | 추종 실패 시 회복을 몇 번까지 할지 |
| `recovery_backup` | bool | `true` | | 회복 때 후진 단계를 할지 |
| `global_frame` | string | `"map"` | | 로봇 위치 · 빈 경로의 프레임 |
| `robot_base_frame` | string | `"base_footprint"` | | 로봇 프레임 |
| `status_topic` | string | `"goal_status"` | | 상태 글 토픽 |

## 사용 예

```cpp
#include "srf/nodes/nav2/bt_navigator.hpp"

auto bt = std::make_unique<srf::nodes::nav2::BtNavigator>(
    context, "bt_navigator",
    std::map<std::string, srf::ParamValue>{
        {"replanning_period", 1.0},
        {"number_of_recoveries", std::int64_t{3}},
        {"recovery_backup", true}});
```

planner_server · controller_server · behavior_server 가 같은 `Context` 에 있어야 합니다 ([전체 스택 예](README.md#사용-예-전체-스택)).

## ROS 2 Nav2 와 같은 점 · 다른 점

- **같다**: 액션 이름 · goal/feedback/result 필드 · 오류 코드 값, 기본 BT 의 "주기 재계획 + 실패 시 회복 후 재계획" 흐름.
- **다르다**:
  - BT XML 을 읽지 않습니다. 흐름은 코드에 고정이고 `behavior_tree` 는 무시합니다.
  - 회복 순서는 **spin → backup → wait 을 한 번에** 합니다 (Nav2 기본 BT 는 회복마다 하나씩 돌아가며 고르고, 코스트맵 지우기도 포함).
  - `distance_remaining` 이 경로 길이가 아니라 직선 거리입니다.
  - 실패해도 액션 상태가 `Aborted` 가 아니라 `Succeeded` 입니다.
  - `navigate_through_poses` 는 웨이포인트별 계획을 한 번만 하고, 재계획 · 회복이 없습니다.

## 주의 · 한계

- 회복의 후진은 0.5 m 를 0.1 m/s 로 가도록 `time_allowance=5 s` 를 주므로, 실제로는 **약 5 초 후진 후 시간 초과로 끝나는** 경우가 많습니다 (결과는 무시하므로 흐름에는 영향 없음).
- 다른 누군가가 `follow_path` 를 직접 보내 controller 의 goal 을 빼앗으면, bt_navigator 는 그 결과("새 경로로 바뀌었다")를 보고 아무것도 하지 않고 계속 기다립니다. nav2 를 쓰는 동안 `follow_path` 는 bt_navigator 만 보내세요.
- 로봇 TF(`global_frame → robot_base_frame`)가 없으면 `through_poses` 는 계획 실패, `to_pose` 의 피드백은 위치가 비어 있습니다.

## 관련 문서

- [nav2 개요](README.md) · [planner_server](planner_server.md) · [controller_server](controller_server.md) · [behavior_server](behavior_server.md)
- [노드 목록](../README.md)

## 소스 위치

- [`engine/include/srf/nodes/nav2/bt_navigator.hpp`](../../../../engine/include/srf/nodes/nav2/bt_navigator.hpp)
- [`engine/core/nodes/nav2/bt_navigator.cpp`](../../../../engine/core/nodes/nav2/bt_navigator.cpp)
