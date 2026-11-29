# controllers — 궤적 실행 플러그인 (SimpleControllerManager)

> **한 줄 요약**: MoveGroup 이 만든 `JointTrajectory` 를 정해진 이름의 `FollowJointTrajectory` 액션(기본 `joint_trajectory_controller/follow_joint_trajectory`)으로 보내고, 취소를 대신해 주는 플러그인입니다.

## 언제 쓰나

- MoveGroup 이 계획한 궤적을 [JointTrajectoryController](../../control/joint_trajectory_controller.md) 로 실행할 때 (자동).
- 궤적을 다른 곳(시뮬레이터 직접 · 다른 액션 이름 · 여러 컨트롤러로 나눠 보내기)으로 보내고 싶으면 이 플러그인을 바꿉니다.

## 동작 그림

```mermaid
sequenceDiagram
  participant MG as move_group
  participant SCM as SimpleControllerManager
  participant JTC as joint_trajectory_controller
  MG->>SCM: initialize(node, "controller_manager", joint_names)
  Note over SCM: 파라미터 controller_manager.action 선언<br/>ActionClient 생성
  MG->>SCM: send(JointTrajectory)
  SCM->>JTC: send_goal(trajectory, goal_time_tolerance=0.5)
  JTC-->>SCM: 수락 / 거절
  SCM-->>MG: ClientGoalHandle (거절·예외면 nullptr)
  MG->>SCM: cancel(handle)  (취소 · 팔 오류 시)
  SCM->>JTC: cancel_goal
```

## 동작 원리

- `initialize` 에서 `<name>.action` 파라미터(=`controller_manager.action`)를 읽어 그 이름의 액션 클라이언트를 만듭니다. 넘겨받은 관절 이름은 보관만 하고 쓰지 않습니다.
- `send` 는 goal 의 `goal_time_tolerance` 를 **0.5 s 로 고정**해 보냅니다 (JTC 는 이 값 대신 자기 파라미터를 씀). 보내다 예외가 나면 `nullptr`.
- MoveGroup 은 handle 의 `accepted()` · `status()` · `result()` 로 진행과 결과를 봅니다.

## 인터페이스

### 플러그인 계약

```cpp
class MoveItControllerManagerPlugin {
  virtual bool initialize(Node& node, const std::string& name, const std::vector<std::string>& joints) = 0;
  virtual std::shared_ptr<FollowJointTrajectoryHandle> send(const msgs::control::JointTrajectory& trajectory) = 0;
  virtual bool cancel(const std::shared_ptr<FollowJointTrajectoryHandle>& handle) = 0;
  virtual std::string type() const = 0;
};
```

### 액션 (클라이언트)

| 이름 | 타입 |
|---|---|
| `controller_manager.action` 값 | `control_msgs/FollowJointTrajectory` |

### 파라미터 (MoveGroup 노드에 선언)

| 이름 | 타입 | 기본값 | 설명 |
|---|---|---|---|
| `controller_manager.action` | string | `"joint_trajectory_controller/follow_joint_trajectory"` | 보낼 액션 이름 |

등록 이름: `srf_moveit/SimpleControllerManager` (`builtin_controller_managers()`).

## 사용 예

```cpp
srf::moveit::MoveGroup mg(context, "move_group",
    {{"controller_manager.plugin", std::string("srf_moveit/SimpleControllerManager")},
     {"controller_manager.action", std::string("arm_controller/follow_joint_trajectory")}});
```

controller_manager 쪽 JTC 이름이 `arm_controller` 이고 `action_name` 이 기본(`follow_joint_trajectory`)이면 액션 이름은 `arm_controller/follow_joint_trajectory` 입니다.

## ROS 2 MoveIt 와 같은 점 · 다른 점

- **같다**: `moveit_simple_controller_manager` 처럼 "정해진 액션 이름으로 FollowJointTrajectory 를 보낸다".
- **다르다**: 컨트롤러 목록 · 관절 매핑(`controller_names`, `joints`) YAML 이 없고 **액션 하나**만 씁니다. 궤적을 관절별로 나눠 여러 컨트롤러로 보내지 않습니다. 컨트롤러 활성화 · 전환도 하지 않습니다.

## 주의 · 한계

- 궤적의 관절 이름은 MoveGroup 이 `joint_names` + `gripper_left_joint` 로 만듭니다. JTC 의 `joints` 에 있는 관절이 궤적에 하나라도 없으면 JTC 가 `INVALID_TRAJECTORY` 로 끝냅니다 (그리퍼 관절도 JTC 에 넣어야 하는 이유).
- JTC 가 비활성(inactive)이면 goal 이 거절됩니다. 플러그인은 전환을 해 주지 않습니다 ([move_group 주의](move_group.md#주의--한계)).

## 관련 문서

- [moveit 개요](README.md) · [move_group](move_group.md)
- [JointTrajectoryController](../../control/joint_trajectory_controller.md) · [control 개요](../../control/README.md)
- [노드 목록](../README.md)

## 소스 위치

- [`engine/include/srf/nodes/moveit/controllers/`](../../../../engine/include/srf/nodes/moveit/controllers/) · [`engine/core/nodes/moveit/controllers/`](../../../../engine/core/nodes/moveit/controllers/)
