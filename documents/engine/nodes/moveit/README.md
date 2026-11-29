# moveit — 팔 움직임 계획 · 실행 (MoveGroup)

> **한 줄 요약**: `move_action` 으로 "손끝을 여기로" 또는 "관절을 이 각도로"를 받으면, URDF 에서 만든 팔 체인으로 **IK → 궤적 계획 → JointTrajectoryController 실행** 까지 하는 MoveIt `move_group` 의 축소판입니다.

## 언제 쓰나

- 4축 팔(OpenMANIPULATOR-X 같은 구조)의 **손끝(TCP) 위치 · 아래로 숙인 각도(pitch)** 로 목표를 주고 싶을 때.
- 관절 목표 · 프리셋 자세(`home`, `stow`)로 **시간이 매겨진 부드러운 궤적**을 만들어 실행하고 싶을 때.
- 실행하지 않고 **궤적만 받아** 미리보기 · 검사하고 싶을 때 (`plan_only`).

## 구성 한눈에 보기

| 문서 | 내용 |
|---|---|
| [move_group.md](move_group.md) | `MoveGroup` 노드 — `move_action`, 토픽, `scrub` 서비스, 파라미터 |
| [kinematics.md](kinematics.md) | 기구학 플러그인 — `ArmChainKinematics` (URDF 체인 · 수치 IK/FK) |
| [planners.md](planners.md) | 계획기 플러그인 — `CartesianPlanner` (직선, 실패 시 관절 공간 대체), `JointSpacePlanner` |
| [controllers.md](controllers.md) | 실행 플러그인 — `SimpleControllerManager` (FollowJointTrajectory 로 보냄) |

## 전체 그림

```mermaid
flowchart LR
  subgraph IN["입력"]
    RD[["robot_description<br/>(URDF 문자열, latch)"]]
    JS[["joint_states"]]
    AS[["arm_status<br/>('err=…')"]]
  end

  subgraph MG["move_group (MoveGroup)"]
    CH["ArmChain<br/>(URDF → base_link…tip_link 4관절)"]
    K["kinematics 플러그인<br/>ArmChainKinematics"]
    P["planner 플러그인<br/>CartesianPlanner / JointSpacePlanner"]
    C["controller_manager 플러그인<br/>SimpleControllerManager"]
  end

  RD --> CH
  CH --> K & P
  JS --> MG
  AS --> MG
  CLIENT["클라이언트"] -- "move_action" --> MG
  C -- "joint_trajectory_controller/<br/>follow_joint_trajectory" --> JTC["JointTrajectoryController<br/>(control)"]
  JTC -- "position command" --> HW["하드웨어 (Control)"]
  HW -- "position state" --> JSB["JointStateBroadcaster"]
  JSB -- "joint_states" --> JS

  MG -- "moveit_status / moveit_state<br/>moveit_arm / moveit_path / moveit_target_pose" --> VIZ["뷰어"]
  VIZ -- "move_group/scrub (서비스)" --> MG
```

## move_action 한 번의 흐름

```mermaid
sequenceDiagram
  autonumber
  participant CL as 클라이언트
  participant MG as move_group
  participant K as kinematics
  participant P as planner
  participant CM as SimpleControllerManager
  participant JTC as joint_trajectory_controller

  CL->>MG: move_action (preset / joint_goal / target_pose)
  alt 이미 실행 중 (busy)
    MG-->>CL: goal 거절
  end
  MG->>MG: URDF 체인 · joint_states · arm 오류 확인
  alt target_pose
    MG->>K: search_position_ik(위치, pitch, seed=현재 관절)
    K-->>MG: 관절 목표
  end
  MG->>P: plan(start=현재, goal, cartesian)
  P-->>MG: Trajectory (시간 붙은 점들)
  alt plan_only
    MG-->>CL: result NONE + trajectory
  else 실행
    MG->>CM: send(JointTrajectory + gripper)
    CM->>JTC: follow_joint_trajectory
    loop 10 ms
      MG-->>CL: feedback (progress 0~1)
    end
    JTC-->>CM: SUCCESSFUL
    MG-->>CL: result NONE + trajectory
  end
```

## 플러그인 고르는 법

세 플러그인 모두 **파라미터 문자열 → 레지스트리** 로 고르고, 생성자 인자로 레지스트리를 바꿔 넣을 수 있습니다.

| 파라미터 | 기본값 | 기본 레지스트리 | 베이스 클래스 |
|---|---|---|---|
| `kinematics.plugin` | `srf_moveit/ArmChainKinematics` | `builtin_kinematics()` | `MoveItKinematicsPlugin` |
| `planner.plugin` | `srf_moveit/CartesianPlanner` | `builtin_planners()` | `MoveItPlannerPlugin` |
| `controller_manager.plugin` | `srf_moveit/SimpleControllerManager` | `builtin_controller_managers()` | `MoveItControllerManagerPlugin` |

플러그인은 `robot_description` 을 받아 체인을 만든 **뒤에** 만들어지고 `initialize(*this, "kinematics" | "planner" | "controller_manager", …)` 를 받습니다.

## ROS 2 MoveIt 와 같은 점 · 다른 점

| | MoveIt 2 | SRF |
|---|---|---|
| 액션 | `move_action` (`moveit_msgs/MoveGroup`, MotionPlanRequest 전체) | `move_action` — `target_pose` · `joint_goal` · `preset` · `cartesian` · `plan_only` · `grip` 만 |
| 로봇 모델 | URDF + SRDF, 임의 자유도 | URDF 에서 **관절 4개짜리 체인**만 (+ `gripper_left_joint`) |
| IK | KDL · TRAC-IK 등 플러그인 | 수치 IK (감쇠 최소제곱, 여러 시작점) — 위치 3 + pitch 1 |
| 계획 | OMPL · Pilz · CHOMP | TCP 직선 보간 또는 관절 공간 보간 (사다리꼴 속도) — **장애물 회피 없음** |
| 충돌 검사 · planning scene | 있음 | 없음 (`min_tcp_z` 바닥 높이 검사만) |
| 실행 | MoveItSimpleControllerManager → FollowJointTrajectory | 같은 구조 (`SimpleControllerManager`) |
| 플러그인 로딩 | pluginlib | 정적 레지스트리 |

## 관련 문서

- [노드 목록](../README.md)
- [control](../../control/README.md) — JointTrajectoryController · JointStateBroadcaster · controller_manager
- [nav2](../nav2/README.md) — 같은 플러그인 구조의 주행 스택

## 소스 위치

- [`engine/include/srf/nodes/moveit/`](../../../../engine/include/srf/nodes/moveit/) · [`engine/core/nodes/moveit/`](../../../../engine/core/nodes/moveit/)
- [`engine/include/srf/manipulation/arm_chain.hpp`](../../../../engine/include/srf/manipulation/arm_chain.hpp) · [`engine/core/manipulation/arm_chain.cpp`](../../../../engine/core/manipulation/arm_chain.cpp) — 체인 · IK · 궤적 계산 본체
- [`engine/include/srf/msgs/moveit_msgs.hpp`](../../../../engine/include/srf/msgs/moveit_msgs.hpp) — `MoveGroupGoal/Feedback/Result`, `MOVE_ACTION`
- [`engine/tests/test_control.cpp`](../../../../engine/tests/test_control.cpp) — `moveit_move_group_action_with_plugins`
