# ekf — 오도메트리 + IMU 융합 (2D 확장 칼만 필터)

> **한 줄 요약**: robot_localization의 `ekf_node`를 2D(`two_d_mode`)로 옮긴 노드입니다. 상태 `[x, y, yaw, v, w]`를 등속 모델로 예측하고, 바퀴 오도메트리·IMU 측정으로 고쳐 `odometry/filtered`와 `odom → base_footprint` TF를 냅니다.

## 언제 쓰나

- 바퀴 오도메트리만으로는 **회전이 미끄러져** 방향이 틀어질 때 — IMU 자이로(각속도)를 섞으면 회전이 훨씬 정확해집니다.
- 여러 센서를 공분산(얼마나 믿을지)에 맞춰 자동으로 섞고 싶을 때.
- 이상한 측정(튀는 값)을 마할라노비스 거리로 걸러 내고 싶을 때.

## 동작 그림

```mermaid
flowchart LR
    O["odom0 토픽<br/>(nav_msgs/Odometry)"] --> Q[(측정 큐)]
    I["imu0 토픽<br/>(sensor_msgs/Imu)"] --> Q
    Q -- "frequency Hz 타이머" --> F[시각순 정렬 → 예측 → 보정]
    F --> P["odometry/filtered"]
    F --> T["tf: odom → base_footprint"]
```

```mermaid
sequenceDiagram
    participant S as 센서 콜백 (odom/imu)
    participant Q as 측정 큐
    participant T as 타이머 (1/frequency 초)
    S->>Q: 측정 넣기 (config로 고른 값만)
    S->>Q: 측정 넣기
    T->>Q: 큐 전부 꺼내기
    T->>T: 시각순 정렬
    loop 측정마다
        T->>T: 마지막 시각보다 이르면 late++ 후 건너뜀
        T->>T: predict(dt) — 등속 모델
        T->>T: correct(pose) / correct(twist) — 거리 검사 통과 시
    end
    T-->>T: odometry/filtered + TF 발행
```

## 동작 원리

1. **측정 고르기 (`*_config`)**: robot_localization과 같은 **15칸 bool 배열**입니다. 순서는
   `[x, y, z, roll, pitch, yaw, vx, vy, vz, vroll, vpitch, vyaw, ax, ay, az]`.
   2D 필터라 이 중 **x(0), y(1), yaw(5), vx(6), vyaw(11)** 다섯 칸만 봅니다. 나머지 칸은 켜도 무시됩니다.
   - `odom0`에서 쓸 수 있는 값: 위치 x, y, yaw / 속도 vx, vyaw.
   - `imu0`에서 쓸 수 있는 값: 방향 yaw(IMU가 방향을 줄 때만 — `orientation_covariance[0] == -1`이면 방향 없음) / 각속도 vyaw.
2. **분산**: 측정의 분산은 메시지 공분산에서 읽습니다 (odom: pose `[0]`,`[7]`,`[35]` / twist `[0]`,`[35]`, imu: `orientation_covariance[8]`, `angular_velocity_covariance[8]`). 0이면 수치 문제를 피하려고 `1e-9`로 올립니다.
3. **큐 + 타이머**: 센서 콜백은 측정을 큐에 넣기만 합니다. `frequency` Hz 타이머가 큐를 비우며 **시각순으로 정렬**해 하나씩 처리합니다. 처음 들어온 측정 시각을 원점으로 삼고, 이미 처리한 시각보다 늦게 도착한 옛 측정은 버리고 `late()`를 셉니다.
4. **예측**: `x += v·cos(yaw)·dt`, `y += v·sin(yaw)·dt`, `yaw += w·dt` (v, w는 그대로). 공분산은 `F·P·Fᵀ + Q·dt` (`Q` = `process_noise_covariance`의 다섯 칸).
5. **보정 + 거르기**: 혁신(측정 − 예측)의 마할라노비스 거리 제곱이 `threshold²`보다 크면 그 측정 묶음을 버리고 `rejected()`를 셉니다. 위치 묶음(pose)과 속도 묶음(twist)을 **따로** 검사합니다. 기본 threshold는 무한대(거르지 않음).
6. **IMU 상대 방향 (`imu0_relative`)**: 켜면 처음 받은 IMU yaw를 0으로 잡고 그 뒤로는 차이만 씁니다 (자기 센서가 북쪽 기준 절대 yaw를 줄 때 odom 원점과 맞추려고).
7. **발행**: 타이머마다 (측정을 한 번이라도 받은 뒤) 마지막 처리 시각으로 `odometry/filtered`를 내고, `publish_tf=true`면 TF도 냅니다. 새 측정이 없어도 같은 시각으로 다시 냅니다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 | `odom0` 파라미터 값 (예: `odom`) | `nav_msgs/Odometry` | `QOS_DEFAULT` | 비우면 구독 안 함 |
| 입력 | `imu0` 파라미터 값 (예: `imu`) | `sensor_msgs/Imu` | `QOS_DEFAULT` | 비우면 구독 안 함 |
| 출력 | `odometry/filtered` | `nav_msgs/Odometry` | `QOS_DEFAULT` | 필터 결과. pose 공분산 x/y/yaw, twist 공분산 vx/vyaw 채움 |
| 출력 | `tf` | `tf2_msgs/TFMessage` | `QOS_TF` | `odom_frame → base_link_frame` (`publish_tf=true`) |

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `frequency` | double | `30.0` | > 0 | 처리·발행 주기 (Hz) |
| `odom_frame` | string | `"odom"` | | 부모 좌표계 |
| `base_link_frame` | string | `"base_footprint"` | | 자식 좌표계 |
| `publish_tf` | bool | `true` | | TF 발행 여부 |
| `odom0` | string | `""` | | 오도메트리 토픽 이름 |
| `odom0_config` | bool[15] | 전부 `false` | 15개 | 쓸 값 선택 |
| `odom0_pose_rejection_threshold` | double | `inf` | > 0 | 위치 묶음 거르기 (마할라노비스 거리) |
| `odom0_twist_rejection_threshold` | double | `inf` | > 0 | 속도 묶음 거르기 |
| `imu0` | string | `""` | | IMU 토픽 이름 |
| `imu0_config` | bool[15] | 전부 `false` | 15개 | 쓸 값 선택 |
| `imu0_relative` | bool | `false` | | 첫 yaw를 0으로 |
| `imu0_pose_rejection_threshold` | double | `inf` | > 0 | |
| `imu0_twist_rejection_threshold` | double | `inf` | > 0 | |
| `process_noise_covariance` | double[15] | `[0.05, 0.05, 0.06, 0.03, 0.03, 0.06, 0.025, 0.025, 0.04, 0.01, 0.01, 0.02, 0.01, 0.01, 0.015]` | 15개, ≥ 0 | 대각만. 0·1·5·6·11번 칸을 씀 |
| `initial_estimate_covariance` | double[15] | 전부 `1e-9` | 15개, ≥ 0 | 시작 공분산 대각 |

> 주의: 기본 `odom0`·`imu0`가 비어 있어 **아무것도 설정하지 않으면 입력이 없습니다**. 반드시 토픽 이름과 config를 주세요.

## 사용 예

```cpp
#include "srf/nodes/diff_drive_odometry.hpp"
#include "srf/nodes/ekf.hpp"

// 15칸: x y z roll pitch yaw | vx vy vz vroll vpitch vyaw | ax ay az
std::vector<bool> odom_config(15, false);
odom_config[6] = true;    // vx
odom_config[11] = true;   // vyaw
std::vector<bool> imu_config(15, false);
imu_config[11] = true;    // vyaw (자이로)

nodes.push_back(std::make_unique<srf::nodes::DiffDriveOdometry>(
    context, "diff_drive_odometry", std::map<std::string, srf::ParamValue>{{"publish_tf", false}}));
nodes.push_back(std::make_unique<srf::nodes::Ekf>(
    context, "ekf_filter_node",
    std::map<std::string, srf::ParamValue>{
        {"odom0", std::string("odom")},
        {"odom0_config", odom_config},
        {"imu0", std::string("imu")},
        {"imu0_config", imu_config},
        {"odom0_twist_rejection_threshold", 5.0},
    }));
```

필터 상태는 `ekf.state()`(`[x, y, yaw, v, w]`), 거른 수 `rejected()`, 늦은 측정 수 `late()`로 직접 볼 수도 있습니다.

## ROS 2 와 다른 점

- 입력은 `odom0` 하나, `imu0` 하나만 받습니다 (`odom1`, `pose0`, `twist0` 등은 없음).
- 2D 전용입니다 (`two_d_mode`가 항상 켜진 것과 같음). 가속도 상태와 3D 자세는 없습니다.
- 파라미터 이름과 15칸 config 순서는 robot_localization과 같아서 설정을 그대로 옮기기 쉽습니다.
- 기본 노드 이름도 `ekf_filter_node`로 같습니다.

## 주의 · 한계

- 같은 값을 두 센서에서 모두 켜면 (예: odom의 yaw 위치와 imu의 yaw 위치) 두 절대값이 싸울 수 있습니다. 보통 **바퀴는 속도(vx, vyaw), IMU는 각속도(vyaw)** 만 켭니다.
- 측정 큐는 타이머가 돌 때만 비워지므로 결과는 최대 `1/frequency`초 늦습니다.
- 측정 시각(`header.stamp`)이 0이거나 서로 다른 시계면 순서가 엉킵니다. 시뮬레이션 시간과 실제 시간을 섞지 마세요.
- `publish_tf=true`인데 diff_drive_odometry의 `publish_tf`도 켜져 있으면 같은 TF를 두 곳이 냅니다.

## 관련 문서

- [diff_drive_odometry](diff_drive_odometry.md) — 바퀴 오도메트리
- [cartographer](cartographer.md) — 지도 기반 `map → odom` 보정
- [엔진 가이드: TF](../README.md#tf-좌표-변환)

## 소스 위치

- [`engine/include/srf/nodes/ekf.hpp`](../../../engine/include/srf/nodes/ekf.hpp)
- [`engine/core/nodes/ekf.cpp`](../../../engine/core/nodes/ekf.cpp)
