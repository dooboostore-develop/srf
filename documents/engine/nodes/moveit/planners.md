# planners — 팔 궤적 계획기 (Cartesian · JointSpace)

> **한 줄 요약**: 시작 관절 → 목표 관절 사이를 **손끝 직선(Cartesian)** 또는 **관절 공간 보간** 으로 잇고, 사다리꼴 속도 프로파일로 시간을 매긴 궤적을 만드는 MoveGroup 플러그인입니다.

## 언제 쓰나

| 등록 이름 (`planner.plugin`) | 클래스 | 이럴 때 |
|---|---|---|
| `srf_moveit/CartesianPlanner` | `CartesianPlanner` | **기본값.** goal 의 `cartesian=true` 면 손끝이 곧게 움직여야 할 때(집기 접근 · 들어 올리기). `cartesian=false` 면 관절 공간 |
| `srf_moveit/JointSpacePlanner` | `JointSpacePlanner` | goal 과 상관없이 **항상 관절 공간** (가장 빠르고 확실, 손끝 경로는 곡선) |

## 동작 그림

```mermaid
flowchart TD
  R["PlanningRequest<br/>start, goal, cartesian, 속도·가속 한계, sample_time"] --> C{"cartesian?"}
  C -- 아니오 --> J["관절 공간 계획"]
  C -- 예 --> K["Cartesian 계획<br/>TCP 를 직선으로, pitch 도 선형으로<br/>sample_time 마다 IK (fast, 직전 해를 seed)"]
  K -- "IK 실패 · 너무 김(>4000 점)<br/>· 6번 줄여도 한계 초과" --> J2["관절 공간으로 대체<br/>fallback = true"]
  K -- "관절 속도/가속 한계 넘음" --> SL["TCP 속도·가속을 줄여 다시 (최대 6번)"]
  SL --> K
  K --> OK["Trajectory (cartesian=true)"]
  J --> OK2["Trajectory (cartesian=false)"]
  J2 --> OK3["Trajectory (fallback=true, note=이유)"]
```

## 동작 원리

- **관절 공간**: 가장 많이 움직이는 관절의 변화량으로 사다리꼴(가속 → 등속 → 감속) 시간을 구하고, 모든 관절을 같은 비율로 보간합니다 (동시에 출발 · 도착). `sample_time` 간격의 점들이 나오고, 마지막 점은 정확히 목표입니다. 결과 최대 관절 속도가 한계의 1.08 배를 넘으면 실패입니다.
- **Cartesian**: 시작 · 목표 관절의 FK 로 TCP 두 점과 pitch 두 값을 얻고, "거리 + 0.15 × pitch 변화" 를 사다리꼴로 시간 매겨 점마다 IK 합니다. 관절 속도가 한계의 1.05 배, 가속이 1.25 배를 넘으면 TCP 속도 · 가속을 줄여 다시 샘플합니다.
- `Trajectory` 에는 점(관절 4개 + 시각), TCP 경로(뷰어 `moveit_path` 용), 길이, `cartesian` · `fallback` · `note` 가 들어 있습니다. MoveGroup 은 대체되면 상태 글에 "Cartesian 실패 → joint-space 대체" 를 붙입니다.

## 인터페이스 (플러그인 계약)

```cpp
struct PlanningRequest {
  std::array<double,4> start{}, goal{};
  bool cartesian = true;
  double max_joint_speed = 0.35, max_joint_accel = 1.0, sample_time = 0.05;
  double cartesian_speed = 0.08, cartesian_accel = 0.25;
};
struct PlanningResult { bool success = false; manipulation::Trajectory trajectory; std::string error; };

class MoveItPlannerPlugin {
  virtual bool initialize(Node& node, const std::string& name, const manipulation::ArmChain& chain,
                          const manipulation::PlanOptions& options);
  virtual PlanningResult plan(const PlanningRequest& request) = 0;
  virtual std::string type() const = 0;
 protected:
  PlanningResult run(const PlanningRequest& request, bool cartesian) const;  // 기본 구현 (위 알고리즘)
};
```

요청의 한계값은 MoveGroup 파라미터(`max_joint_speed`, `max_joint_accel`, `sample_time`, `cartesian_speed`, `cartesian_accel`)에서 매번 채워집니다 ([move_group.md](move_group.md#파라미터)). 플러그인 자체 파라미터 · 토픽은 없습니다. TCP 직선 샘플 간격 등 나머지 `PlanOptions` 는 코드 기본값입니다.

## 사용 예

```cpp
// 항상 관절 공간으로
srf::moveit::MoveGroup mg(context, "move_group",
                          {{"planner.plugin", std::string("srf_moveit/JointSpacePlanner")}});

// 직접 만들기: 기본 run() 을 감싸 시간을 늘린다
class SlowPlanner final : public srf::moveit::MoveItPlannerPlugin {
 public:
  srf::moveit::PlanningResult plan(const srf::moveit::PlanningRequest& request) override {
    auto slow = request;
    slow.max_joint_speed *= 0.5;
    return run(slow, request.cartesian);
  }
  std::string type() const override { return "my_pkg/SlowPlanner"; }
};
auto planners = srf::moveit::builtin_planners();
planners.add("my_pkg/SlowPlanner", [] { return std::make_unique<SlowPlanner>(); });
// MoveGroup(context, name, params, builtin_kinematics(), planners)
```

## ROS 2 MoveIt 와 같은 점 · 다른 점

- **같다**: 계획기를 `PlannerManager` 같은 플러그인으로 분리, Cartesian 경로 요청 개념(`computeCartesianPath`), 시간 파라미터화된 `JointTrajectory` 결과.
- **다르다**: 샘플링 기반 계획(OMPL) · 최적화(CHOMP) 가 없고, **장애물 · 자기 충돌을 보지 않는** 보간 계획뿐입니다. Cartesian 실패 시 자동으로 관절 공간으로 바꿉니다 (MoveIt 은 실패를 돌려줌).

## 주의 · 한계

- 관절 공간 경로는 손끝이 곡선으로 움직여 **물체나 바닥에 닿을 수 있습니다.** 충돌 검사가 없으니 경유점은 상위 노드가 정하세요.
- `fallback` 이 일어나도 `success` 는 참입니다. 직선이 꼭 필요하면 결과의 `trajectory.fallback` / 상태 글을 확인하세요 (`move_action` 결과에는 이 플래그가 없습니다).

## 관련 문서

- [moveit 개요](README.md) · [move_group](move_group.md) · [kinematics](kinematics.md) · [controllers](controllers.md)
- [노드 목록](../README.md)

## 소스 위치

- [`engine/include/srf/nodes/moveit/planners/`](../../../../engine/include/srf/nodes/moveit/planners/) · [`engine/core/nodes/moveit/planners/`](../../../../engine/core/nodes/moveit/planners/)
- [`engine/core/manipulation/arm_chain.cpp`](../../../../engine/core/manipulation/arm_chain.cpp) — `plan_trajectory`, `plan_joint`, `plan_cartesian`
