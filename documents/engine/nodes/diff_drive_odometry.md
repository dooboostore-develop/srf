# diff_drive_odometry — 바퀴 회전으로 위치 추정

> **한 줄 요약**: `joint_states`의 왼쪽·오른쪽 바퀴 회전각을 적분해 `odom` 좌표계에서 로봇이 어디 있는지 계산하고, `odom` 토픽과 `odom → base_footprint` TF를 냅니다.

## 언제 쓰나

- 두 바퀴 차동 구동 로봇(왼쪽·오른쪽 바퀴를 따로 돌려 방향을 바꾸는 로봇)에서 **가장 기본적인 위치 추정**이 필요할 때.
- [ekf](ekf.md)에 넣을 오도메트리 입력이 필요할 때 (EKF가 IMU와 섞어 더 좋은 값을 냅니다).
- [cartographer](cartographer.md)·[navigator](navigator.md)·nav2 노드처럼 `odom → base_footprint` TF가 있어야 도는 노드를 쓸 때.

## 동작 그림

```mermaid
flowchart LR
    HW[하드웨어 / 시뮬레이터] -- "joint_states<br/>(바퀴 각 rad)" --> O[diff_drive_odometry]
    O -- "odom<br/>(nav_msgs/Odometry)" --> E[ekf · 뷰어 · 기록]
    O -- "tf: odom → base_footprint<br/>(publish_tf=true일 때)" --> T[TF 버퍼를 쓰는 노드들]
```

```mermaid
flowchart TD
    A[joint_states 수신] --> B{left_joint·right_joint<br/>둘 다 있나?}
    B -- 아니오 --> X[무시<br/>다른 로봇/관절 메시지]
    B -- 예 --> C{첫 메시지?}
    C -- 예 --> P[기준값만 기억, 속도 0으로 발행]
    C -- 아니오 --> D{"|Δ각| > jump_threshold?"}
    D -- 예 --> J["점프로 보고 버림<br/>jumps 증가, 경고 로그"]
    D -- 아니오 --> M{바퀴가 움직였나?}
    M -- 예 --> I[위치 적분 + 속도 계산]
    M -- 아니오 --> H{"마지막 변화 후 0.3초 이내?"}
    H -- 예 --> K[직전 속도 유지]
    H -- 아니오 --> Z[속도 0]
    I & K & Z & J & P --> PUB[odom 발행 + TF 발행]
```

## 동작 원리

1. **바퀴 찾기**: `joint_states`의 `name[]`에서 `left_joint`·`right_joint` 이름을 찾아 `position[]`(rad)을 읽습니다. 둘 중 하나라도 없으면 그 메시지는 무시합니다 (같은 토픽에 팔 관절만 든 메시지가 섞여 와도 안전).
2. **적분 (중점 적분)**: 직전 메시지와의 각 변화 `dl`, `dr`로
   - 이동 거리 `d = r·(dl + dr)/2`
   - 회전 `θ = r·(dr − dl)/separation`
   - `x += d·cos(yaw + θ/2)`, `y += d·sin(yaw + θ/2)`, `yaw += θ`
   (`r` = `wheel_radius`, `separation` = `wheel_separation`)
3. **속도**: 같은 각이 여러 번 연속으로 오는 경우(인코더 갱신이 메시지보다 느릴 때)를 생각해, 속도는 "직전 메시지"가 아니라 **마지막으로 각이 바뀐 시각부터의 간격**으로 나눕니다. 각이 안 바뀌어도 마지막 변화 후 **0.3초 이내**면 직전 속도를 그대로 냅니다 (속도가 0과 값 사이를 깜빡이지 않도록).
4. **점프 거르기**: 한 번에 `jump_threshold`(기본 1 rad)보다 크게 바뀌면 보드 재부팅 등으로 인코더가 초기화된 것으로 보고 **그 변화는 버립니다**. `jumps()` 카운터가 올라가고 경고 로그가 남습니다.
5. **공분산**: `pose_covariance_diagonal`·`twist_covariance_diagonal`(6개: x, y, z, roll, pitch, yaw)을 6×6 행렬의 대각에 넣습니다. **멈춰 있을 때**(선속도·각속도 둘 다 0)는 twist 공분산의 x, y, yaw를 `1e-6`으로 줄여 "확실히 서 있다"를 EKF에 알려 줍니다.
6. **발행**: 매 `joint_states`마다 `odom`을 내고, `publish_tf=true`면 같은 값으로 `odom → base_frame` TF를 냅니다. 시각(`stamp`)은 `joint_states.header.stamp`를 그대로 씁니다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 | `joint_states` | `sensor_msgs/JointState` | `QOS_DEFAULT` | 바퀴 회전각(rad) |
| 출력 | `odom` | `nav_msgs/Odometry` | `QOS_DEFAULT` | `header.frame_id` = `odom_frame`, `child_frame_id` = `base_frame` |
| 출력 | `tf` | `tf2_msgs/TFMessage` | `QOS_TF` | `odom_frame → base_frame` (`publish_tf=true`일 때) |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `wheel_radius` | double | `0.033` | > 0 | 바퀴 반지름 (m) |
| `wheel_separation` | double | `0.288` | > 0 | 두 바퀴 사이 거리 (m) |
| `left_joint` | string | `"wheel_left_joint"` | | 왼쪽 바퀴 관절 이름 |
| `right_joint` | string | `"wheel_right_joint"` | | 오른쪽 바퀴 관절 이름 |
| `odom_frame` | string | `"odom"` | | 부모 좌표계 |
| `base_frame` | string | `"base_footprint"` | | 자식 좌표계 |
| `publish_tf` | bool | `true` | | TF를 낼지 (EKF가 TF를 낼 때는 `false`) |
| `jump_threshold` | double | `1.0` | > 0 | 이보다 큰 한 번의 각 변화(rad)는 버림 |
| `pose_covariance_diagonal` | double[6] | `[0.001, 0.001, 1e6, 1e6, 1e6, 0.01]` | 6개, 모두 ≥ 0 | 자세 공분산 대각 |
| `twist_covariance_diagonal` | double[6] | `[0.001, 0.001, 1e6, 1e6, 1e6, 0.01]` | 6개, 모두 ≥ 0 | 속도 공분산 대각 |

모든 노드에 공통으로 `log_level` 파라미터와 파라미터 서비스가 있습니다 ([엔진 가이드](../README.md#파라미터)).

## 사용 예

```cpp
#include "srf/app.hpp"
#include "srf/nodes/diff_drive_odometry.hpp"

srf::App app([](srf::Context& context) {
  std::vector<std::unique_ptr<srf::Node>> nodes;
  nodes.push_back(std::make_unique<srf::nodes::DiffDriveOdometry>(
      context, "diff_drive_odometry",
      std::map<std::string, srf::ParamValue>{
          {"wheel_radius", 0.05},
          {"wheel_separation", 0.30},
          {"publish_tf", false},  // ekf가 odom → base_footprint를 낸다
      }));
  return nodes;
});
```

현재 추정값은 노드에서 바로 읽을 수도 있습니다: `odometry.x()`, `y()`, `yaw()`, `jumps()`.

## ROS 2 와 다른 점

- ROS 2에서는 보통 `ros2_control`의 `diff_drive_controller`가 오도메트리까지 같이 냅니다. SRF에도 [제어 쪽 DiffDriveController](../control/README.md)가 있지만, 이 노드는 **`joint_states`만 있으면 어디서든** 쓸 수 있는 독립 노드입니다 (하드웨어 드라이버가 바퀴 각만 내는 경우).
- 인코더 리셋(점프) 거르기와 "멈춤 시 공분산 축소"가 기본으로 들어 있습니다.

## 주의 · 한계

- 바퀴 미끄러짐은 알 수 없습니다. 오래 달리면 위치가 점점 벗어납니다 → [ekf](ekf.md)(IMU 각속도로 회전 보정)와 [cartographer](cartographer.md)(지도와 맞춰 `map → odom` 보정)를 같이 씁니다.
- `joint_states`의 시각이 거꾸로 가거나 같은 값이면 속도 계산이 이상해질 수 있습니다 (간격이 0 이하면 직전 `dt`를 씁니다).
- 위치는 노드 안에만 있고 초기화 서비스는 없습니다. 다시 0으로 하려면 노드를 다시 만듭니다.
- `publish_tf`와 EKF의 TF 발행을 둘 다 켜면 같은 `odom → base_footprint`를 두 곳이 냅니다. 하나만 켜세요.

## 관련 문서

- [ekf](ekf.md) — 오도메트리 + IMU 융합
- [robot_state_publisher](robot_state_publisher.md) — 바퀴 관절의 TF
- [엔진 가이드: TF](../README.md#tf-좌표-변환)

## 소스 위치

- [`engine/include/srf/nodes/diff_drive_odometry.hpp`](../../../engine/include/srf/nodes/diff_drive_odometry.hpp)
- [`engine/core/nodes/diff_drive_odometry.cpp`](../../../engine/core/nodes/diff_drive_odometry.cpp)
