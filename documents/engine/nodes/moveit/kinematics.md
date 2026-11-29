# kinematics — 기구학 플러그인 (ArmChainKinematics)

> **한 줄 요약**: URDF 에서 뽑은 4관절 팔 체인으로 "관절 각 → 손끝 위치(FK)"와 "손끝 위치 + 숙인 각 → 관절 각(IK)"을 계산하는 MoveGroup 플러그인입니다.

## 언제 쓰나

- MoveGroup 이 `target_pose` goal 을 관절 목표로 바꿀 때 (자동).
- 다른 팔 구조나 해석적 IK 를 쓰고 싶으면 이 플러그인을 **직접 만든 것으로 바꿉니다**.

## 동작 그림

```mermaid
flowchart TD
  Q["KinematicsQuery<br/>target (x,y,z) · pitch_down · seed · fast"] --> S["시작점 여러 개<br/>seed, seed+방향 추정, 대표 자세 7개"]
  S --> L["시작점마다 최대 260 번 반복<br/>수치 야코비안 (관절마다 1e-6 흔들기)<br/>감쇠 최소제곱 Δq = (JᵀJ + λ²I)⁻¹ Jᵀe, λ=0.02<br/>한 번에 최대 0.35 rad, 비용이 줄 때까지 반으로"]
  L --> C{"위치 오차 < 0.3 mm<br/>그리고 pitch 오차 < 3e-3 rad?"}
  C -- 예 --> R["관절 한계 안 해 중 가장 좋은 것"]
  C -- 아니오 --> L
  R --> OUT["KinematicsResult<br/>success · solution · error"]
```

## 동작 원리

- **체인**: MoveGroup 이 `robot_description` 을 받아 `ArmChain::from_urdf(robot, base_link, tip_link, joint_names)` 로 `base_link`→`tip_link` 사이 관절을 모으고, 이 중 `joint_names` 4개를 움직이는 관절로 씁니다. 관절 한계는 MoveGroup 의 `lower_limits`/`upper_limits` 로 덮어씁니다.
- **목표 자유도 4개**: 손끝 위치 3개 + **pitch_down**(접근축 +x 가 아래를 보는 각, 0 = 수평, + = 아래). 4축 팔이라 yaw 는 위치로 정해집니다. pitch 는 ±1.5 rad 로 자릅니다.
- **IK**: 위 그림처럼 여러 시작점에서 감쇠 최소제곱(Levenberg–Marquardt 계열)으로 풀고, 반복마다 관절 한계로 자릅니다. `fast=true` 면 seed 근처에서 해가 나오면 바로 돌려줍니다 (계획기의 직선 경로 샘플 · 드래그 미리보기용).
- **FK**: `get_position_fk(joints)` 는 체인의 TCP 위치(`ArmChain::tcp`)입니다.

## 인터페이스 (플러그인 계약)

```cpp
struct KinematicsQuery  { msgs::Vector3 target; double pitch_down = 0.0; std::array<double,4> seed{}; bool fast = false; };
struct KinematicsResult { bool success = false; std::array<double,4> solution{}; std::string error; };

class MoveItKinematicsPlugin {
  virtual bool initialize(Node& node, const std::string& name, const manipulation::ArmChain& chain);
  virtual KinematicsResult search_position_ik(const KinematicsQuery& query) const = 0;
  virtual msgs::Vector3 get_position_fk(const std::array<double,4>& joints) const = 0;
  virtual std::string type() const = 0;
};
```

| 등록 이름 | 클래스 | 파라미터 |
|---|---|---|
| `srf_moveit/ArmChainKinematics` | `ArmChainKinematics` | 없음 (MoveGroup 의 `kinematics.plugin` 으로 선택) |

토픽 · 서비스는 없습니다. `initialize` 의 `name` 은 `"kinematics"` 입니다 (파라미터를 선언한다면 `kinematics.*`).

## 사용 예

```cpp
class MyIk final : public srf::moveit::MoveItKinematicsPlugin {
 public:
  srf::moveit::KinematicsResult search_position_ik(const srf::moveit::KinematicsQuery& q) const override {
    srf::moveit::KinematicsResult r;
    // chain_ (const ArmChain*) 로 해석적 IK …
    r.success = chain_->ik(q.target, q.pitch_down, q.seed, r.solution, r.error, q.fast);
    return r;
  }
  srf::msgs::Vector3 get_position_fk(const std::array<double, 4>& j) const override { return chain_->tcp(j); }
  std::string type() const override { return "my_pkg/MyIk"; }
};

auto kinematics = srf::moveit::builtin_kinematics();
kinematics.add("my_pkg/MyIk", [] { return std::make_unique<MyIk>(); });
srf::moveit::MoveGroup mg(context, "move_group", {{"kinematics.plugin", std::string("my_pkg/MyIk")}},
                          kinematics);
```

## ROS 2 MoveIt 와 같은 점 · 다른 점

- **같다**: `kinematics_base` 처럼 IK/FK 를 플러그인으로 분리, `search_position_ik` / `get_position_fk` 라는 이름.
- **다르다**: 관절 수 4 고정(`std::array<double,4>`), 목표가 6D 자세가 아니라 위치 + pitch, 해석 · KDL 이 아닌 수치 IK, `robot_description` 파라미터 대신 토픽에서 받은 체인을 넘김.

## 주의 · 한계

- 4관절 팔 외에는 쓸 수 없습니다 (`ArmChain::valid()` 가 관절 4개를 요구).
- 수치 IK 라 해가 여러 개인 자세에서 seed 에 따라 다른 해가 나올 수 있습니다. MoveGroup 은 지금 관절을 seed 로 넘겨 가까운 해를 고르게 합니다.

## 관련 문서

- [moveit 개요](README.md) · [move_group](move_group.md) · [planners](planners.md)
- [노드 목록](../README.md)

## 소스 위치

- [`engine/include/srf/nodes/moveit/kinematics/`](../../../../engine/include/srf/nodes/moveit/kinematics/) · [`engine/core/nodes/moveit/kinematics/`](../../../../engine/core/nodes/moveit/kinematics/)
- [`engine/core/manipulation/arm_chain.cpp`](../../../../engine/core/manipulation/arm_chain.cpp) — `ArmChain::ik` · `fk` · `from_urdf`
