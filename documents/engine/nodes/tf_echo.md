# tf_echo — 두 좌표계 사이 변환을 주기적으로 찍기

> **한 줄 요약**: `target_frame`에서 본 `source_frame`의 변환을 `rate` Hz마다 로그(콘솔 + `rosout`)로 찍습니다. ROS의 `tf2_echo`와 같은 출력 형식입니다.

## 언제 쓰나

- TF 트리가 제대로 이어졌는지, 센서 위치가 맞는지 **눈으로 확인**할 때.
- 원격에서 `srf topic echo rosout`으로 로봇의 자세를 보고 싶을 때 (로그가 토픽으로 나가므로).

## 동작 그림

```mermaid
flowchart LR
    TF["tf / tf_static"] --> L[TransformListener]
    L --> B[(Buffer)]
    T["타이머 (1/rate 초)"] --> E[tf_echo.tick]
    B -- "lookup_transform(target, source)" --> E
    E -- "info 로그" --> C[콘솔 + rosout]
```

```mermaid
stateDiagram-v2
    [*] --> 대기: target 또는 source가 빔
    대기 --> 조회: 두 이름 모두 설정
    조회 --> 성공: lookup 성공 → info 로그
    조회 --> 실패: TransformException
    실패 --> 실패: 같은 오류면 다시 찍지 않음
    실패 --> 성공: "다시 된다" info 로그 후 값 출력
    성공 --> 조회: 다음 타이머
```

## 동작 원리

1. 노드 안에 자기 `Buffer`와 `TransformListener`를 가집니다.
2. `rate` Hz 타이머마다 `buffer.lookup_transform(target_frame, source_frame)`을 부릅니다 (시각을 안 주므로 **가장 최근 공통 시각**의 변환).
3. 성공하면 다음 형식으로 info 로그를 냅니다.
   ```
   At time 12.345
   - Translation: [0.100, 0.000, 0.200]
   - Rotation: in Quaternion [0.000, 0.000, 0.000, 1.000]
   - Rotation: in RPY (radian) [0.000, 0.000, 0.000]
   ```
4. 실패하면 오류 문장을 warn으로 한 번만 찍고, **같은 오류가 이어지는 동안은 조용히** 있습니다. 다시 성공하면 "조회가 다시 된다"를 알립니다.
5. `target_frame`이나 `source_frame`이 비어 있으면 아무것도 하지 않습니다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 | `tf` | `tf2_msgs/TFMessage` | `QOS_TF` | (TransformListener, Reentrant) |
| 입력 | `tf_static` | `tf2_msgs/TFMessage` | `QOS_TF_STATIC` | |
| 출력 | `rosout` | `rcl_interfaces/Log` | `QOS_DEFAULT` | 노드 로거가 냄 |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `target_frame` | string | `""` | | 기준 좌표계 (예: `map`) |
| `source_frame` | string | `""` | | 볼 좌표계 (예: `base_footprint`) |
| `rate` | double | `1.0` | > 0 | 출력 주기 (Hz). **생성할 때만** 읽음 |

## 사용 예

```cpp
#include "srf/nodes/tf_echo.hpp"

nodes.push_back(std::make_unique<srf::nodes::TfEcho>(
    context, "tf_echo",
    std::map<std::string, srf::ParamValue>{
        {"target_frame", std::string("map")},
        {"source_frame", std::string("base_footprint")},
        {"rate", 2.0},
    }));
```

`target_frame`/`source_frame`은 매 틱마다 읽으므로 실행 중에 파라미터 서비스로 바꾸면 바로 반영됩니다.

## ROS 2 와 다른 점

- 명령줄 도구가 아니라 **노드**입니다. 앱 안에 넣어 두고 파라미터로 대상을 바꿉니다.
- 출력은 표준 출력이 아니라 노드 로그(콘솔 + `rosout` 토픽)라서 녹화·원격 보기가 됩니다.

## 주의 · 한계

- `rate`는 생성할 때 타이머 주기로만 쓰이므로, 나중에 바꿔도 주기는 바뀌지 않습니다.
- 특정 시각 조회나 출력 소수 자릿수 설정은 없습니다.

## 관련 문서

- [엔진 가이드: TF](../README.md#tf-좌표-변환)
- [robot_state_publisher](robot_state_publisher.md)

## 소스 위치

- [`engine/include/srf/nodes/tf_echo.hpp`](../../../engine/include/srf/nodes/tf_echo.hpp)
- [`engine/core/nodes/tf_echo.cpp`](../../../engine/core/nodes/tf_echo.cpp)
