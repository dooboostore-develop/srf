# 지역 제어기 플러그인 — RPP · DWB · MPPI · Rotation Shim

> **한 줄 요약**: controller_server 가 매 주기 부르는 "지금 자세 · 속도 · 경로 · 지역 코스트맵 → (선속도, 각속도)" 계산기 4종과, 직접 만드는 법입니다.

## 어떤 걸 쓰나

| 플러그인 이름 (`<id>.plugin`) | 방식 | 이럴 때 |
|---|---|---|
| `nav2_regulated_pure_pursuit_controller::RegulatedPurePursuitController` | 경로 위 앞쪽 점(carrot)으로 원호를 그림 | **기본값.** 차동 구동 로봇이 계획된 경로를 매끈하게 따라가면 될 때. 가볍고 예측하기 쉬움 |
| `dwb_core::DWBLocalPlanner` | 가능한 (v, w) 를 격자로 뽑아 굴려 보고 점수 최소 선택 | 경로에서 조금 벗어나도 **장애물을 피해 돌아가는** 반응이 필요할 때 |
| `nav2_mppi_controller::MPPIController` | 잡음 섞은 제어 시퀀스 여러 개를 굴려 가중 평균 | 좁은 곳 · 동적 장애물에서 **부드럽고 앞을 내다보는** 움직임이 필요할 때 (계산 많음) |
| `nav2_rotation_shim_controller::RotationShimController` | 방향 차이가 크면 먼저 제자리 회전, 아니면 다른 제어기에 넘김 | 경로 시작 방향이 로봇과 크게 다를 때 **엉뚱한 큰 원을 그리지 않게** (RPP/DWB 앞에 끼움) |

```mermaid
flowchart TD
  Q1{"경로를 그대로 따라가면 되나?"} -- 예 --> RPP["RPP"]
  Q1 -- "아니오, 피해 가야 함" --> Q2{"계산 여유가 있나?"}
  Q2 -- 예 --> MPPI["MPPI"]
  Q2 -- 아니오 --> DWB["DWB"]
  RPP & DWB & MPPI --> Q3{"출발 때 제자리에서<br/>먼저 돌아야 하나?"}
  Q3 -- 예 --> SHIM["Rotation Shim<br/>primary_controller = 위에서 고른 것"]
```

모든 플러그인 파라미터는 **`<id>.<이름>`** (예: `FollowPath.desired_linear_vel`) 으로 controller_server 노드에 선언됩니다.

## 공통 계약

```cpp
class NavControllerPlugin {
  virtual void configure(Node& node, const std::string& name);   // 파라미터 선언
  virtual Velocity compute_velocity_commands(const Pose2& pose, const Velocity& velocity,
                                             const std::vector<Pose2>& path,
                                             const Costmap& costmap, double dt) = 0;
  const std::vector<Pose2>& local_plan() const;   // local_plan 토픽으로 나감
  virtual std::string type() const = 0;
};
```

- `pose` · `path` 는 **지역 costmap 프레임**(보통 `odom`), `velocity` 는 `odom` 토픽의 속도, `dt` = `1/controller_frequency`.
- 움직일 수 없으면 `ControllerError(FollowPathResult::NO_VALID_CONTROL, "…")` 를 던집니다 → 그 goal 실패.
- 도착 판정 · 최종 회전 · 속도 제한 · 진행 감시는 [controller_server](controller_server.md) 가 하므로 플러그인은 "지금 속도"만 계산하면 됩니다.

## Regulated Pure Pursuit (RPP)

```mermaid
flowchart TD
  A["경로에서 가장 가까운 점 찾기"] --> B{"끝점까지 < goal_dist_tol?"}
  B -- 예 --> B1["v=0, 목표 yaw 로 회전"]
  B -- 아니오 --> C["lookahead 거리 이상 떨어진 첫 점 = carrot<br/>(use_velocity_scaled_lookahead_dist 면<br/>|v|·lookahead_time 을 min~max 로 자름)"]
  C --> D{"carrot 방향 각 > rotate_to_heading_min_angle?<br/>(use_rotate_to_heading)"}
  D -- 예 --> D1["v=0, 제자리 회전<br/>(각가속도 한계 · 정지 가능 속도로 제한)"]
  D -- 아니오 --> E["곡률 κ = 2y / L²"]
  E --> F["급커브 감속: 반지름 < min_radius 면<br/>v ∝ 반지름 (최소 min_speed)"]
  F --> G["접근 감속: 남은 경로 길이 < approach_dist 면<br/>v ∝ 남은 길이 (최소 min_approach)"]
  G --> H["w = v·κ"]
  H --> I{"use_collision_detection:<br/>예상 원호가 253 이상 칸에 닿나?"}
  I -- 예 --> X["NO_VALID_CONTROL"]
  I -- 아니오 --> OUT["(v, w)"]
```

| 파라미터 (`<id>.` 뒤) | 타입 | 기본값 | 설명 |
|---|---|---|---|
| `desired_linear_vel` | double | `0.22` | 목표 선속도 (m/s) |
| `lookahead_dist` | double | `0.6` | 고정 lookahead (m) |
| `min_lookahead_dist` · `max_lookahead_dist` | double | `0.3` · `0.9` | 속도 비례 lookahead 의 범위 |
| `lookahead_time` | double | `1.5` | 속도 비례 lookahead = \|v\|·이 값 |
| `use_velocity_scaled_lookahead_dist` | bool | `false` | 속도 비례 lookahead 사용 |
| `use_rotate_to_heading` | bool | `true` | carrot 방향 차이가 크면 제자리 회전 |
| `rotate_to_heading_angular_vel` | double | `1.8` | 제자리 회전 최대 각속도 (rad/s) |
| `rotate_to_heading_min_angle` | double | `0.785` | 이 각보다 크면 제자리 회전 (rad) |
| `max_angular_accel` | double | `3.2` | 제자리 회전 각가속도 한계 (rad/s²) |
| `use_regulated_linear_velocity_scaling` | bool | `true` | 급커브 감속 |
| `regulated_linear_scaling_min_radius` | double | `0.9` | 이보다 작은 반지름에서 감속 (m) |
| `regulated_linear_scaling_min_speed` | double | `0.05` | 급커브 최소 속도 |
| `approach_velocity_scaling_dist` | double | `0.6` | 끝점 접근 감속 시작 거리 (m, 경로 길이) |
| `min_approach_linear_velocity` | double | `0.05` | 접근 최소 속도 |
| `use_collision_detection` | bool | `true` | 예상 원호 충돌 검사 |
| `max_allowed_time_to_collision_up_to_carrot` | double | `1.0` | 충돌 검사 시간 상한 (s) |
| `goal_dist_tol` | double | `0.2` | 끝점이 이보다 가까우면 회전만 |

모든 숫자 파라미터는 > 0 이어야 합니다.

## DWB (Dynamic Window)

1. 끝점이 `xy_goal_tolerance` 안이면 목표 yaw 로 돌기만 합니다.
2. 경로를 로봇 주변 `prune_distance` 안으로 자르고(지역 경로), 그 끝을 지역 목표로 둡니다.
3. **표본 뽑기**: 지금 속도에서 한 주기 동안 낼 수 있는 범위(가속 · 감속 한계)와 최대 속도로 자른 구간에서 `vx_samples × vtheta_samples` 개의 (v, w).
4. 각 (v, w) 를 `sim_time` 동안 0.1 s 간격으로 굴립니다. 점 하나라도 253 이상 칸이면 버립니다.
5. 점수(작을수록 좋음) = `BaseObstacle.scale`·누적 비용 + `PathDist.scale`·(끝점↔지역 경로 거리) + `GoalDist.scale`·(끝점↔지역 목표 거리) + `PathAlign.scale`·(끝점 앞 `forward_point_distance` 점↔경로 거리) + `GoalAlign.scale`·(그 점↔지역 목표 거리). 거리는 칸 단위. 끝점에 가까우면(`forward_point_distance` 이내) Align 항은 뺍니다.
6. 모두 막히면 `NO_VALID_CONTROL`.

| 파라미터 (`<id>.` 뒤) | 타입 | 기본값 | 검증 |
|---|---|---|---|
| `min_vel_x` · `max_vel_x` | double | `0.0` · `0.22` | ≥0 · >0 |
| `max_vel_theta` | double | `1.0` | > 0 |
| `acc_lim_x` · `acc_lim_theta` | double | `2.5` · `3.2` | > 0 |
| `decel_lim_x` · `decel_lim_theta` | double | `-2.5` · `-3.2` | < 0 |
| `vx_samples` · `vtheta_samples` | int | `6` · `15` | > 0 |
| `sim_time` | double | `1.7` | > 0 |
| `prune_distance` | double | `1.0` | > 0 |
| `xy_goal_tolerance` | double | `0.2` | > 0 |
| `BaseObstacle.scale` | double | `0.02` | ≥ 0 |
| `PathDist.scale` · `GoalDist.scale` | double | `32.0` · `24.0` | ≥ 0 |
| `PathAlign.scale` · `GoalAlign.scale` | double | `32.0` · `24.0` | ≥ 0 |
| `PathAlign.forward_point_distance` · `GoalAlign.forward_point_distance` | double | `0.325` · `0.325` | ≥ 0 |
| `RotateToGoal.scale` | double | `32.0` | ≥ 0 — **선언만 되고 쓰이지 않음** |

## MPPI

```mermaid
flowchart LR
  A["지난 제어 시퀀스<br/>(time_steps 개)"] --> B["후보 batch_size 개<br/>0번 = 그대로<br/>나머지 = 후보마다 잡음 (dv, dw) 하나를<br/>시퀀스 전체에 더하고 한계로 자름"]
  B --> C["각 후보를 model_dt 간격으로 굴림"]
  C --> D["critic 비용 합<br/>(253 이상 칸에 닿으면 1,000,000)"]
  D --> E["가중치 = exp(−(비용−최소)/temperature)"]
  E --> F["가중 평균 시퀀스 → smoothing_window 이동 평균"]
  F --> G["첫 명령 출력 · 시퀀스 한 칸 밀기"]
```

critic (모두 `<id>.<Critic>.cost_weight` 로 무게 조절):

| critic | 언제 | 무엇을 벌점 |
|---|---|---|
| `CostCritic` | 항상 | 궤적이 지나는 칸 비용 평균 |
| `GoalCritic` | 목표까지 < `GoalCritic.threshold_to_consider` | 궤적 점 ↔ 목표 거리 평균 |
| `GoalAngleCritic` | 목표까지 < `GoalAngleCritic.threshold_to_consider` | 궤적 yaw ↔ 목표 yaw 차 |
| `PathAlignCritic` | 목표까지 ≥ GoalAngle 임계 | 궤적 점(3개마다) ↔ 경로 거리 |
| `PathFollowCritic` | 목표까지 ≥ `PathFollowCritic.threshold_to_consider` | 궤적 끝 ↔ 경로 위 `offset_from_furthest` 번째 앞 점 |
| `PathAngleCritic` | 앞 점 방향이 `max_angle_to_furthest` 보다 틀어졌을 때 | 궤적 점들이 앞 점을 안 보는 정도 |
| `PreferForwardCritic` | 항상 | 후진 거리 |

| 파라미터 (`<id>.` 뒤) | 타입 | 기본값 | 검증 |
|---|---|---|---|
| `batch_size` | int | `80` | > 0 |
| `time_steps` | int | `20` | > 0 |
| `model_dt` | double | `0.1` | > 0 |
| `vx_std` · `wz_std` | double | `0.2` · `0.2` | ≥ 0 |
| `vx_max` · `vx_min` | double | `0.22` · `-0.1` | >0 · ≤0 |
| `wz_max` | double | `1.5` | > 0 |
| `temperature` | double | `0.3` | > 0 |
| `smoothing_window` | int | `7` | ≥ 1 |
| `seed` | int | `0` | 난수 시드 (재현용) |
| `CostCritic.cost_weight` | double | `3.81` | ≥ 0 |
| `GoalCritic.cost_weight` · `.threshold_to_consider` | double | `5.0` · `1.0` | |
| `GoalAngleCritic.cost_weight` · `.threshold_to_consider` | double | `3.0` · `0.2` | |
| `PathAlignCritic.cost_weight` | double | `14.0` | |
| `PathFollowCritic.cost_weight` · `.threshold_to_consider` · `.offset_from_furthest` | double · double · int | `5.0` · `1.0` · `6` | |
| `PathAngleCritic.cost_weight` · `.offset_from_furthest` · `.max_angle_to_furthest` | double · int · double | `2.0` · `4` · `0.785` | |
| `PreferForwardCritic.cost_weight` | double | `5.0` | |

## Rotation Shim

```mermaid
stateDiagram-v2
  [*] --> Delegate
  Delegate --> Rotating: |방향 차| > angular_dist_threshold
  Rotating --> Rotating: |방향 차| > angular_disengage_threshold
  Rotating --> Delegate: |방향 차| ≤ angular_disengage_threshold
  Delegate: primary_controller 에 넘김
  Rotating: v = 0, 제자리 회전
```

- **방향 차**: 경로 **첫 점**에서 `forward_sampling_distance` 이상 떨어진 첫 점을 골라, 로봇에서 그 점을 보는 각(기본) 또는 그 점의 yaw(`use_path_orientations=true`) 와 로봇 yaw 의 차.
- 들어갈 때와 나올 때 임계값이 달라(히스테리시스) 경계에서 떨지 않습니다.
- 회전 각속도는 `rotate_to_heading_angular_vel` 을 목표로, 각가속도 `max_angular_accel` 과 "그 각에서 멈출 수 있는 속도"로 자릅니다. 지금 각속도는 `closed_loop=true` 면 `odom` 값, 아니면 직전에 낸 값을 씁니다.
- 회전 전에 로봇 자리 칸 비용이 `max_cost_threshold` 이상이면 `NO_VALID_CONTROL`.
- primary 는 `primary_controller.plugin` 으로 같은 레지스트리에서 만들고, **`<id>.primary_controller.*`** 로 파라미터를 받습니다.

| 파라미터 (`<id>.` 뒤) | 타입 | 기본값 | 검증 |
|---|---|---|---|
| `angular_dist_threshold` | double | `0.785` | 0 < x ≤ π |
| `angular_disengage_threshold` | double | `0.3925` | 0 < x ≤ π |
| `forward_sampling_distance` | double | `0.5` | > 0 |
| `rotate_to_heading_angular_vel` | double | `1.8` | > 0 |
| `max_angular_accel` | double | `3.2` | > 0 |
| `max_cost_threshold` | double | `254` | 0~255 |
| `simulate_ahead_time` | double | `1.0` | > 0 |
| `use_path_orientations` | bool | `false` | |
| `closed_loop` | bool | `true` | |
| `primary_controller.plugin` | string | `"nav2_regulated_pure_pursuit_controller::RegulatedPurePursuitController"` | 레지스트리에 있어야 함 |

## 사용 예

```cpp
// Rotation Shim 앞에 두고 DWB 를 primary 로
std::map<std::string, srf::ParamValue> params{
    {"controller_plugins", std::vector<std::string>{"FollowPath"}},
    {"FollowPath.plugin", std::string("nav2_rotation_shim_controller::RotationShimController")},
    {"FollowPath.angular_dist_threshold", 0.6},
    {"FollowPath.primary_controller.plugin", std::string("dwb_core::DWBLocalPlanner")},
    {"FollowPath.primary_controller.max_vel_x", 0.25}};
srf::nodes::nav2::ControllerServer controller(context, *local, "controller_server", params);
```

서버 없이 플러그인만 시험하기 (테스트 `nav2_controller_plugins_choose_motion` 과 같은 방법):

```cpp
srf::Node host(context, "plugin_host");
srf::nodes::nav2::RegulatedPurePursuitController rpp;
rpp.configure(host, "FollowPath");
auto cmd = rpp.compute_velocity_commands(pose, srf::nodes::nav2::Velocity{}, path, costmap, 0.05);
```

## 직접 만들기

```cpp
class MyController final : public srf::nodes::nav2::NavControllerPlugin {
 public:
  void configure(srf::Node& node, const std::string& name) override {
    NavControllerPlugin::configure(node, name);                 // node_, name_ 채움
    speed_ = node.declare_parameter<double>(name + ".speed", 0.2);
  }
  srf::nodes::nav2::Velocity compute_velocity_commands(
      const srf::nodes::nav2::Pose2& pose, const srf::nodes::nav2::Velocity& velocity,
      const std::vector<srf::nodes::nav2::Pose2>& path, const srf::nodes::nav2::Costmap& costmap,
      double dt) override {
    local_plan_ = srf::nodes::nav2::simulate(pose, speed_.value(), 0.0, 1.0, 0.1);  // 뷰어용
    return {speed_.value(), 0.0};
  }
  std::string type() const override { return "my_pkg::MyController"; }
 private:
  srf::Parameter<double> speed_;
};

auto registry = srf::nodes::nav2::builtin_controllers();
registry.add("my_pkg::MyController", [] { return std::make_unique<MyController>(); });
// ControllerServer(context, local, name, params, registry)
```

`controller.hpp` 에 `closest_index`, `to_robot`, `blocked`, `distance_to_path`, `simulate`, `wrap_angle` 도우미가 있습니다.

## ROS 2 Nav2 와 같은 점 · 다른 점

- **같다**: 플러그인 이름 문자열, 주요 파라미터 이름 · 기본값(TurtleBot3 값 기준), `configure(parent, name)` 에서 부모 노드를 받는 계약.
- **다르다**:
  - 모두 **단순화한 재구현**입니다. 예: RPP 의 비용 기반 감속(`use_cost_regulated_linear_velocity_scaling`) 없음, DWB critic 은 고정 6종(플러그인 목록 아님), MPPI 는 후보마다 잡음 하나를 시퀀스 전체에 더하고(시점별 잡음 아님) 모션 모델은 차동 구동만.
  - 충돌 검사는 footprint 가 아니라 **로봇 중심점** vs 팽창된 costmap(253 이상) 입니다.
  - Rotation Shim 의 회전 충돌 검사는 회전 중 로봇 **자리 칸 하나**만 봅니다.

## 주의 · 한계

- RPP · DWB 의 "끝점 근처면 회전만" 분기는 controller_server 의 `xy_goal_tolerance`(기본 0.25) 가 먼저 처리하므로, 플러그인 값(`goal_dist_tol`, `xy_goal_tolerance` 기본 0.2)이 서버 값보다 작으면 사실상 쓰이지 않습니다.
- Rotation Shim 은 방향 차를 **경로 첫 점 기준**으로 잽니다. bt_navigator 가 `replanning_period` 마다 로봇 위치에서 새 경로를 보내므로 보통 문제없지만, 재계획 없이 긴 경로를 주면 주행 중 방향 판단이 틀어질 수 있습니다.
- MPPI 의 `dt` 인자는 쓰지 않고 `model_dt` 로 굴립니다.

## 관련 문서

- [nav2 개요](README.md) · [controller_server](controller_server.md) · [costmap](costmap.md)
- [노드 목록](../README.md)

## 소스 위치

- [`engine/include/srf/nodes/nav2/controllers/`](../../../../engine/include/srf/nodes/nav2/controllers/) — `controller.hpp`(베이스 · 레지스트리 · 도우미) 와 각 플러그인 헤더
- [`engine/core/nodes/nav2/controllers/`](../../../../engine/core/nodes/nav2/controllers/) — 구현, `controller_plugins.cpp`(기본 레지스트리)
- [`engine/tests/test_nav2.cpp`](../../../../engine/tests/test_nav2.cpp) — 플러그인 단독 테스트
