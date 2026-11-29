# twist_mux — 여러 속도 명령 중 하나 고르기

> **한 줄 요약**: 여러 곳(내비게이션, 원격 조종, 스크립트…)에서 오는 속도 명령 중 **우선순위가 가장 높고 살아 있는** 것 하나만 `cmd_vel_out`으로 내보냅니다. `lock` 토픽(`std_msgs/Bool`)으로 특정 우선순위 이하를 막을 수 있습니다. ROS `twist_mux`와 같은 개념입니다.

## 언제 쓰나

- 내비게이션이 로봇을 몰고 있는데 사람이 조이스틱/키보드로 **끼어들면 사람 명령이 이기게** 하고 싶을 때.
- 비상 정지 버튼처럼 "이 신호가 켜지면 아래 단계 명령은 전부 막기"가 필요할 때.

## 동작 그림

```mermaid
flowchart LR
    N["cmd_vel_nav<br/>(navigation, 우선순위 10)"] --> M[twist_mux]
    T["cmd_vel_teleop<br/>(teleop, 우선순위 100)"] --> M
    L["lock 토픽<br/>(std_msgs/Bool)"] -. 막기 .-> M
    M -- "cmd_vel_out<br/>(이긴 입력 그대로)" --> S[velocity_smoother]
```

```mermaid
flowchart TD
    A[입력 X에서 Twist 도착] --> B[X의 마지막 수신 시각 갱신]
    B --> C[살아 있는 입력 고르기]
    C --> D{"X가 이겼나?<br/>(timeout 안 · lock 위 · 우선순위 최고)"}
    D -- 예 --> P[cmd_vel_out으로 그대로 발행]
    D -- 아니오 --> Q[버림]
```

## 동작 원리

1. **입력 목록**: `topics` 파라미터는 입력의 **이름 목록**입니다 (토픽 이름이 아님). 이름마다 `<이름>.topic`, `<이름>.timeout`, `<이름>.priority` 파라미터가 생성자에서 선언됩니다.
   - 이름이 `navigation`이면 기본값 `cmd_vel_nav` / 0.5초 / 우선순위 10
   - 이름이 `teleop`이면 기본값 `cmd_vel_teleop` / 0.5초 / 우선순위 100
   - 그 밖의 이름은 기본값 토픽 = 이름 그대로 / 0.5초 / 우선순위 50
2. **고르기**: 입력이 살아 있다 = 한 번이라도 받았고, 마지막 수신이 `timeout`초 안. 살아 있는 입력 중 우선순위가 가장 큰 것이 이깁니다. 같은 우선순위면 이름이 사전순으로 뒤인 쪽이 이깁니다.
3. **발행 시점**: 이긴 입력의 메시지가 **도착할 때마다** 그 메시지를 그대로 `cmd_vel_out`으로 냅니다. 타이머는 없습니다.
4. **lock**: `locks` 목록의 이름마다 `<이름>.topic`(기본: 이름), `<이름>.timeout`(기본 0), `<이름>.priority`(기본 255)가 생깁니다. 다음 중 하나면 그 lock이 **걸린** 상태입니다.
   - 마지막으로 받은 값이 `true`
   - `timeout > 0`인데 `timeout`초 동안 아무 메시지도 못 받음 (하트비트가 끊김 → 안전하게 막기. 시작 시각부터 셉니다)
   걸린 lock의 우선순위 **이하**인 입력은 모두 막힙니다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 | `<입력>.topic` 값 (기본 `cmd_vel_nav`, `cmd_vel_teleop`) | `geometry_msgs/Twist` | `QOS_COMMAND` | 속도 명령 |
| 입력 | `<lock>.topic` 값 | `std_msgs/Bool` | `QOS_COMMAND` | `true`면 막기 |
| 출력 | `cmd_vel_out` 파라미터 값 (기본 `cmd_vel_out`) | `geometry_msgs/Twist` | `QOS_DEFAULT` | 이긴 명령 |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `cmd_vel_out` | string | `"cmd_vel_out"` | | 출력 토픽. 비우면 내지 않음 |
| `topics` | string[] | `["navigation", "teleop"]` | | 입력 이름 목록 |
| `locks` | string[] | `[]` | | lock 이름 목록 |
| `<입력>.topic` | string | 위 표 참고 | | 입력 토픽 |
| `<입력>.timeout` | double | `0.5` | > 0 | 살아 있다고 볼 시간 (초) |
| `<입력>.priority` | int | 10 / 100 / 50 | 0~255 | 클수록 우선 |
| `<lock>.topic` | string | lock 이름 | | |
| `<lock>.timeout` | double | `0.0` | ≥ 0 | 0이면 시간 검사 안 함 |
| `<lock>.priority` | int | `255` | 0~255 | 이 값 이하 입력을 막음 |

> 입력·lock 구성은 **생성할 때만** 읽습니다. 실행 중에 `topics`를 바꿔도 구독이 바뀌지 않습니다.

## 사용 예

```cpp
#include "srf/nodes/twist_mux.hpp"

nodes.push_back(std::make_unique<srf::nodes::TwistMux>(
    context, "twist_mux",
    std::map<std::string, srf::ParamValue>{
        {"cmd_vel_out", std::string("cmd_vel_mux")},
        {"topics", std::vector<std::string>{"navigation", "teleop", "script"}},
        {"script.topic", std::string("cmd_vel_script")},
        {"script.priority", 50},
        {"locks", std::vector<std::string>{"estop"}},
        {"estop.topic", std::string("e_stop")},
        {"estop.priority", 255},   // 걸리면 전부 막는다
    }));
```

지금 이기는 입력 이름은 `mux.active()`, 걸린 lock 중 가장 높은 우선순위는 `mux.lock_priority()`(없으면 -1)로 볼 수 있습니다.

## ROS 2 와 다른 점

- ROS `twist_mux`는 입력이 다 끊기면 아무것도 안 내는 점이 같습니다. 대신 SRF는 다음 단계 [velocity_smoother](velocity_smoother.md)가 `input_timeout` 뒤 속도를 0으로 줄입니다.
- 진단(`diagnostics`) 토픽과 `TwistStamped` 입력은 없습니다.
- 설정은 YAML이 아니라 노드 파라미터(`<이름>.topic` 등)로 줍니다.

## 주의 · 한계

- 모든 입력이 timeout 되어도 **정지 명령을 따로 내지 않습니다**. 혼자 쓰면 마지막 명령을 받은 하드웨어가 계속 갈 수 있으니, 뒤에 velocity_smoother나 하드웨어 쪽 명령 timeout을 두세요.
- lock이 걸린 순간에도 정지 명령을 내지 않습니다 (막힌 입력의 메시지가 버려질 뿐).

## 관련 문서

- [velocity_smoother](velocity_smoother.md) → [collision_monitor](collision_monitor.md) — 보통 이 순서로 잇습니다
- [navigator](navigator.md) · [nav2](nav2/README.md)

## 소스 위치

- [`engine/include/srf/nodes/twist_mux.hpp`](../../../engine/include/srf/nodes/twist_mux.hpp)
- [`engine/core/nodes/twist_mux.cpp`](../../../engine/core/nodes/twist_mux.cpp)
