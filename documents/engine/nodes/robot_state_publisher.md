# robot_state_publisher — URDF로 로봇 몸 안의 TF 만들기

> **한 줄 요약**: `robot_description` 파라미터(URDF 본문)를 읽어 `robot_description` 토픽(래치), 고정 관절의 `tf_static`, 움직이는 관절의 `tf`(`joint_states`를 받을 때마다)를 냅니다. ROS의 `robot_state_publisher`와 같은 역할입니다.

## 언제 쓰나

- 로봇의 링크(바퀴, 라이다, 카메라, 팔 마디…) 사이 좌표 관계를 **URDF 한 파일로** 정의하고 TF로 내보내고 싶을 때.
- 뷰어(Qt·웹)가 로봇 모델(메시)을 그리게 하고 싶을 때 — 뷰어는 `robot_description` 토픽을 구독합니다.
- `base_footprint → base_scan`처럼 센서 위치가 필요한 노드([cartographer](cartographer.md), [collision_monitor](collision_monitor.md), nav2 costmap 등)를 쓸 때.

## 동작 그림

```mermaid
flowchart LR
    P["robot_description 파라미터<br/>(URDF 문자열)"] --> R[robot_state_publisher]
    J["joint_states<br/>(관절 각/위치)"] --> R
    R -- "robot_description<br/>(std_msgs/String, 래치)" --> V[뷰어 · 다른 노드]
    R -- "tf_static<br/>(fixed 관절, 한 번)" --> B[TF 버퍼]
    R -- "tf<br/>(움직이는 관절, 매 joint_states)" --> B
```

```mermaid
flowchart TD
    A[robot_description 설정/변경] --> V{URDF 검증 통과?}
    V -- 아니오 --> REJ[파라미터 변경 거절<br/>이전 값 유지]
    V -- 예 --> PARSE[parse_urdf]
    PARSE --> M[움직이는 관절 표 만들기<br/>continuous · revolute · prismatic]
    PARSE --> T1[robot_description 토픽 발행 래치]
    PARSE --> T2[fixed 관절 → tf_static 발행]
    PARSE --> W[floating · planar 관절은 경고 후 건너뜀]
```

## 동작 원리

1. **검증과 재구성**: `robot_description`은 검증기(`parse_urdf`가 성공하는지)를 가진 파라미터입니다. 잘못된 URDF를 넣으면 **변경 자체가 거절**되어 이전 로봇이 유지됩니다. 빈 문자열은 "아직 로봇 없음"으로 허용합니다. 값이 바뀌면(`on_change`) 처음부터 다시 만듭니다.
2. **고정 관절** (`type="fixed"`): 관절의 `<origin xyz rpy>`를 `parent → child` 변환으로 바꿔 `tf_static`에 한 번 냅니다. `tf_static`은 래치라서 늦게 붙은 리스너도 받습니다.
3. **움직이는 관절** (`continuous`, `revolute`, `prismatic`): `joint_states`가 올 때마다
   - 회전 관절: `origin ∘ 회전(axis, position)`
   - 직선 관절(`prismatic`): `origin ∘ 이동(axis × position)`
   을 `tf`로 냅니다. 시각은 `joint_states.header.stamp`입니다.
4. **모르는 관절 이름**: URDF에 움직이는 관절로 없는 이름은 무시하고, 이름마다 한 번만 debug 로그를 남깁니다 (바퀴·팔이 서로 다른 드라이버에서 와도 됨).
5. **길이 검사**: `joint_states`의 `name`과 `position` 길이가 다르면 그 메시지는 버리고 error 로그를 남깁니다.
6. **xacro**: [URDF 파서](../README.md#urdf)는 `${이름}` 인자 치환만 지원합니다. 이 노드는 기본 인자(`namespace=""`)로 읽습니다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 | `joint_states` | `sensor_msgs/JointState` | `QOS_DEFAULT` | 관절 위치 |
| 출력 | `robot_description` | `std_msgs/String` | `QOS_LATCHED` | URDF 원문 |
| 출력 | `tf_static` | `tf2_msgs/TFMessage` | `QOS_TF_STATIC` | 고정 관절 |
| 출력 | `tf` | `tf2_msgs/TFMessage` | `QOS_TF` | 움직이는 관절 |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `robot_description` | string | `""` | 비었거나 `parse_urdf` 성공 | URDF 본문. 실행 중에 바꾸면 다시 만듦 |

## 사용 예

```cpp
#include <fstream>
#include <sstream>
#include "srf/nodes/robot_state_publisher.hpp"

std::ifstream file("robot.urdf");
std::stringstream urdf;
urdf << file.rdbuf();

nodes.push_back(std::make_unique<srf::nodes::RobotStatePublisher>(
    context, "robot_state_publisher",
    std::map<std::string, srf::ParamValue>{{"robot_description", urdf.str()}}));
```

실행 중 교체(다른 노드에서):

```cpp
#include "srf/parameter_rpc.hpp"
using namespace srf::msgs::rcl_interfaces;

SetParametersRequest request;
request.parameters.push_back({"robot_description", srf::parameter_value_message(srf::ParamValue{new_urdf})});
const auto response = call_service<SetParametersRequest, SetParametersResponse>(
    "robot_state_publisher/set_parameters", request);
if (!response.results[0].successful) {
  logger().warn("URDF 거절: %s", response.results[0].reason.c_str());
}
```

파라미터 서비스 사용법은 [엔진 가이드: 파라미터 서비스](../README.md#파라미터-서비스)를 보세요. 파싱한 결과는 `rsp.robot()`(`const UrdfRobot*`, 없으면 `nullptr`)로 읽을 수 있습니다.

## ROS 2 와 다른 점

- `floating`·`planar` 관절은 지원하지 않습니다 (경고 후 건너뜀).
- `mimic` 관절, `publish_frequency`, `ignore_timestamp`, `frame_prefix` 같은 ROS 파라미터는 없습니다. TF는 `joint_states`가 올 때만 나갑니다.
- 잘못된 URDF는 파라미터 검증 단계에서 거절되어, 실행 중 로봇이 사라지지 않습니다.

## 주의 · 한계

- 움직이는 관절의 TF는 `joint_states`가 와야 나옵니다. 바퀴 관절 상태를 아무도 안 내면 바퀴 링크 TF가 없어서 뷰어에서 바퀴가 안 보일 수 있습니다.
- URDF를 바꿔서 고정 관절이 **없어져도** 예전 `tf_static` 기록은 남아 있습니다 (지우는 메시지는 없음).
- `robot_description` 변경은 파라미터 서비스를 부른 스레드에서 처리되고, `joint_states` 콜백은 노드 줄에서 돕니다. 실행 중 URDF를 바꾸면서 동시에 `joint_states`가 흐르는 경우 내부 관절 표에 대한 보호가 코드상 따로 없으니, 교체는 정지 상태에서 하는 것이 안전합니다.

## 관련 문서

- [엔진 가이드: URDF](../README.md#urdf) · [TF](../README.md#tf-좌표-변환)
- [tf_echo](tf_echo.md) — 만든 TF 확인
- [diff_drive_odometry](diff_drive_odometry.md) — `odom → base_footprint`

## 소스 위치

- [`engine/include/srf/nodes/robot_state_publisher.hpp`](../../../engine/include/srf/nodes/robot_state_publisher.hpp)
- [`engine/core/nodes/robot_state_publisher.cpp`](../../../engine/core/nodes/robot_state_publisher.cpp)
- [`engine/include/srf/urdf.hpp`](../../../engine/include/srf/urdf.hpp)
