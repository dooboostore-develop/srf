# joint_state_broadcaster — 관절 상태 발행

> **한 줄 요약**: 하드웨어의 `<관절>/position` state interface 를 모아(있으면 `velocity` · `effort` 도) 매 update 마다 `joint_states`(`sensor_msgs/JointState`)로 냅니다.

## 언제 쓰나

- 거의 항상. `robot_state_publisher`(TF) · `move_group` · 뷰어가 모두 `joint_states` 를 봅니다.

## 동작 그림

```mermaid
flowchart LR
  P{"joints 파라미터<br/>비었나?"} -- 예 --> A["state interface 중<br/>이름이 '/position' 으로 끝나는 것 모두"]
  P -- 아니오 --> B["joints 순서대로 '&lt;j&gt;/position'<br/>(없으면 on_init 실패)"]
  A & B --> ACT["on_activate:<br/>관절마다 '/velocity' · '/effort' 찾기"]
  ACT --> U["update 마다 JointState 발행<br/>name · position (+velocity · effort)"]
```

## 동작 원리

- **관절 고르기 (`on_init`)**: `joints` 가 있으면 그 순서대로, 없으면 하드웨어가 내보낸 모든 `…/position` interface(이름순)를 씁니다. 하나도 없으면 실패합니다.
- **velocity · effort (`on_activate`)**: 관절마다 `<j>/velocity`, `<j>/effort` 가 있는지 찾습니다. **한 관절이라도** 있으면 그 배열을 채우고, 없는 관절 자리는 `NaN` 입니다. 아무 관절에도 없으면 배열을 비웁니다.
- **발행 (`update`)**: 활성 상태에서 컨트롤러 매니저 주기마다 한 번, `header.stamp = time`. 발행 주기 파라미터는 없습니다 (= `update_rate` 또는 제어 훅 주기).
- command interface 를 쓰지 않으므로 다른 컨트롤러와 충돌하지 않습니다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS |
|---|---|---|---|
| 출력 | `joint_states` (고정) | `sensor_msgs/JointState` | `QOS_DEFAULT` |

### 파라미터 (`<이름>.` 뒤, ControllerManager 노드에 선언)

| 이름 | 타입 | 기본값 | 설명 |
|---|---|---|---|
| `type` | string | — | `joint_state_broadcaster/JointStateBroadcaster` |
| `joints` | string[] | `[]` | 비우면 모든 position interface |

### state / command interface

| 읽음 | 씀 |
|---|---|
| `<j>/position` (필수), `<j>/velocity` · `<j>/effort` (선택) | 없음 |

## 사용 예

```cpp
{"controller_plugins", std::vector<std::string>{"joint_state_broadcaster", /* … */}},
{"joint_state_broadcaster.type", std::string("joint_state_broadcaster/JointStateBroadcaster")},
// joints 를 생략하면 팔 + 바퀴 관절 모두 나간다
```

## ROS 2 ros2_control 과 같은 점 · 다른 점

- **같다**: 타입 이름, `joints` 를 비우면 모든 관절, `joint_states` 토픽.
- **다르다**: `interfaces` · `map_interface_to_joint_state` · `use_local_topics` 파라미터가 없고, `dynamic_joint_states` 를 내지 않습니다. 토픽 이름은 고정입니다.

## 주의 · 한계

- 발행 빈도 = 제어 주기라 100 Hz 로 돌리면 `joint_states` 도 100 Hz 입니다.
- `joints` 를 비웠을 때 순서는 interface 이름순(사전순)입니다.

## 관련 문서

- [control 개요](README.md) · [노드 목록](../nodes/README.md) · [move_group](../nodes/moveit/move_group.md)

## 소스 위치

- [`engine/include/srf/control/joint_state_broadcaster.hpp`](../../../engine/include/srf/control/joint_state_broadcaster.hpp)
- [`engine/core/control/joint_state_broadcaster.cpp`](../../../engine/core/control/joint_state_broadcaster.cpp)
