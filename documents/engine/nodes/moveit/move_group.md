# move_group — MoveGroup 노드

> **한 줄 요약**: `robot_description` 으로 팔 체인을 만들고, `move_action` goal 을 IK → 궤적 계획 → 컨트롤러 실행으로 처리하며, 뷰어용 상태 · 미리보기 토픽을 냅니다.

## 언제 쓰나

- 팔을 **좌표나 관절 각으로** 움직이는 상위 노드(집기 · 놓기 등)가 필요할 때. 실제 앱에서는 pick_place 노드가 `move_action` 을 부릅니다.
- 계획된 궤적을 화면에서 **앞뒤로 넘겨 보며(scrub)** 확인하고 싶을 때.

## 동작 그림

```mermaid
stateDiagram-v2
  [*] --> Waiting: 생성
  Waiting --> Ready: robot_description 수신<br/>→ 체인 · 플러그인 준비
  Ready --> Ready: joint_states 수신 (현재 관절 갱신)
  Ready --> Planning: move_action goal (busy 아님)
  Planning --> Ready: 실패 (INVALID_GOAL / PLANNING_FAILED)<br/>또는 plan_only 완료
  Planning --> Executing: 컨트롤러가 goal 수락
  Executing --> Ready: 컨트롤러 SUCCESSFUL → NONE
  Executing --> Ready: 컨트롤러 실패 → CONTROLLER_FAILED
  Executing --> Ready: 취소 → CANCELLED
  Executing --> Ready: arm_status 에 오류 → arm_stop 발행, 컨트롤러 취소
```

## 동작 원리

1. **체인 만들기**: `robot_description`(URDF 문자열)이 오면 `base_link` → `tip_link` 사이에서 `joint_names` 4개를 찾아 `ArmChain` 을 만들고, 관절 한계를 `lower_limits` · `upper_limits` 로 덮어씁니다. 그다음 세 플러그인을 만들고 초기화합니다. 같은 URDF 가 다시 오면 무시합니다.
2. **현재 관절**: `joint_states` 에서 `joint_names` 4개를 모두 찾았을 때만 현재 값으로 씁니다 (하나라도 없으면 "모름"). `gripper_left_joint` 가 있으면 그리퍼 값도 기억합니다.
3. **팔 오류**: `arm_status` 문자열의 `err=a,b,c,d,e;` 부분을 읽어 하나라도 0 보다 크면 "오류 상태"입니다. 실행 중에 오류가 생기면 `arm_stop` 을 내고 컨트롤러 goal 을 취소합니다. 오류 상태에서는 새 goal 이 `INVALID_GOAL` 로 거절됩니다.
4. **목표 정하기** (goal 필드 우선순위):
   1. `preset` 이 `home` 또는 `stow` → 고정 관절 값
   2. `joint_goal` 이 4개 → 관절 한계 안인지 확인
   3. 그 밖 → `target_pose` 의 위치와 자세의 **pitch 만** 써서 IK (`z < min_tcp_z` 면 거절). yaw 는 팔 구조상 위치로 정해지므로 쓰지 않습니다.
5. **계획**: planner 플러그인에 현재 관절 → 목표 관절, `cartesian` 여부와 속도 · 가속 한계를 넘깁니다.
6. **실행**: 궤적을 `JointTrajectory` 로 바꿉니다. 관절 이름은 `joint_names` + **`gripper_left_joint`**, 각 점의 그리퍼 값은 goal 의 `grip`(0~0.03 m 로 자름, 음수면 지금 그리퍼 값). controller_manager 플러그인으로 보내고, 10 ms 마다 상태를 보며 0.1 s 마다 피드백을 냅니다.
7. **뷰어 토픽**: 0.05 s 타이머가 실행 중 진행 위치를, 1 s 타이머가 상태 · 미리보기를 냅니다. 목표가 아직 없으면 지금 TCP 를 목표 마커로 삼아 `moveit_target_pose` 를 냅니다 (뷰어에서 끌어 옮길 손잡이).

### 프리셋 관절 값 (rad)

| 이름 | joint1 | joint2 | joint3 | joint4 |
|---|---|---|---|---|
| `home` | 0.5 | −1.75 | 1.35 | 0.8 |
| `stow` | 0.0 | −1.75 | 1.344 | 0.9023 |

OpenMANIPULATOR-X 기준 값이 코드에 고정돼 있습니다.

## 인터페이스

### 액션 (서버)

`move_action` — `moveit_msgs/MoveGroup` (SRF 축소판). **실행 중(busy)이면 goal 을 거절**합니다.

| goal 필드 | 타입 | 사용 |
|---|---|---|
| `target_pose` | PoseStamped | 손끝 위치 (`base_link` 기준) + pitch (프레임 변환 안 함) |
| `joint_goal` | double[] | 4개일 때 관절 목표 |
| `preset` | string | `"home"` · `"stow"` (가장 우선) |
| `cartesian` | bool (`true`) | TCP 직선 계획 요청 |
| `plan_only` | bool (`false`) | 궤적만 돌려주고 실행 안 함 |
| `grip` | double (`-1`) | 그리퍼 목표 (m, 0~0.03), 음수 = 지금 값 유지 |
| `planner_id` · `controller` | string | **무시** |

| 피드백 | 값 |
|---|---|
| `state` | `"executing"` |
| `progress` | 경과 / 궤적 길이 (0~1) |

| 결과 `error_code` | 값 | 언제 |
|---|---|---|
| `NONE` | 0 | 성공 (plan_only 포함) |
| `UNKNOWN` | 1 | URDF 체인 · joint_states 대기 중 |
| `INVALID_GOAL` | 2 | 팔 오류, 관절 한계 밖, 바닥 아래, IK 실패 |
| `PLANNING_FAILED` | 3 | 계획기 실패 |
| `CONTROLLER_FAILED` | 4 | 컨트롤러가 거절 · 실패, 이미 실행 중 |
| `CANCELLED` | 5 | 취소 |

결과의 `trajectory` 에는 계획된 `JointTrajectory` 가 들어 있습니다.

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 | `robot_description` | `std_msgs/String` | `QOS_LATCHED` | URDF |
| 입력 | `joint_states` | `sensor_msgs/JointState` | `QOS_DEFAULT` | 현재 관절 |
| 입력 | `arm_status` | `std_msgs/String` | `QOS_DEFAULT` | `err=…;` 부분만 읽음 (`x`·빈칸 = 모름) |
| 출력 | `moveit_status` | `std_msgs/String` | `QOS_DEFAULT` | 사람이 읽는 상태 글 ("Plan OK: …", "Execute: 1.20 / 3.00 s (40%)") |
| 출력 | `moveit_state` | `std_msgs/String` | `QOS_DEFAULT` | `tcp=x,y,z;pitch=도;grip=mm;points=N;duration=s;index=i;executing=0/1;has_plan=0/1;err=0/1` |
| 출력 | `moveit_arm` | `nav_msgs/Path` | `QOS_DEFAULT` | 미리보기 자세의 링크 변환들 (`base_link` 기준) |
| 출력 | `moveit_path` | `nav_msgs/Path` | `QOS_DEFAULT` | 계획된 TCP 경로 (바뀔 때만) |
| 출력 | `moveit_target_pose` | `geometry_msgs/PoseStamped` | `QOS_DEFAULT` | 목표 손끝 자세 |
| 출력 | `arm_stop` (파라미터) | `std_msgs/Empty` | `QOS_DEFAULT` | 실행 중 팔 오류 시 비상 정지 |

### 서비스

| 이름 | 요청 → 응답 | 설명 |
|---|---|---|
| `<노드 이름>/scrub` (기본 `move_group/scrub`) | `std_msgs/String`(점 번호) → `std_msgs/Bool` | 계획된 궤적의 i 번째 자세를 `moveit_arm` 으로 보여 줌. 실행 중 · 계획 없음이면 `false` |

### 액션 (클라이언트) · 서비스 (클라이언트)

- `controller_manager.action` (기본 `joint_trajectory_controller/follow_joint_trajectory`) — SimpleControllerManager 가 부름 ([controllers.md](controllers.md)).

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `base_link` | string | `"base_link"` | | 체인 시작 링크 · 출력 프레임 |
| `tip_link` | string | `"end_effector_link"` | | 체인 끝 (TCP) |
| `joint_names` | string[] | `["joint1","joint2","joint3","joint4"]` | 4개여야 함 (아니면 오류 로그) | |
| `lower_limits` | double[] | `[-π, -2.2, -2.0, -2.0]` | 4개 | 관절 하한 (URDF 값을 덮어씀) |
| `upper_limits` | double[] | `[π, 2.2, 2.0, 2.2]` | 4개 | 관절 상한 |
| `max_joint_speed` | double | `0.35` | > 0 | rad/s |
| `max_joint_accel` | double | `1.0` | > 0 | rad/s² |
| `cartesian_speed` | double | `0.08` | > 0 | TCP m/s |
| `cartesian_accel` | double | `0.25` | > 0 | TCP m/s² |
| `sample_time` | double | `0.05` | > 0 | 궤적 점 간격 (s) |
| `min_tcp_z` | double | `0.02` | | 이보다 낮은 손끝 목표는 거절 (m) |
| `arm_stop_topic` | string | `"arm_stop"` | | |
| `kinematics.plugin` | string | `"srf_moveit/ArmChainKinematics"` | | |
| `planner.plugin` | string | `"srf_moveit/CartesianPlanner"` | | |
| `controller_manager.plugin` | string | `"srf_moveit/SimpleControllerManager"` | | |
| `controller_manager.action` | string | `"joint_trajectory_controller/follow_joint_trajectory"` | | SimpleControllerManager 가 체인 준비 때 선언 |
| `controller_manager.switch_service` | string | `"controller_manager/switch_controller"` | | 아래 "주의" 참고 |
| `controller_manager.trajectory_controller` | string | `"joint_trajectory_controller"` | | |
| `controller_manager.manual_controller` | string | `"arm_command_controller"` | | |

## 사용 예

```cpp
#include "srf/nodes/moveit/move_group.hpp"

auto move_group = std::make_unique<srf::moveit::MoveGroup>(
    context, "move_group",
    std::map<std::string, srf::ParamValue>{
        {"base_link", std::string("base_link")},
        {"tip_link", std::string("end_effector_link")},
        {"joint_names", std::vector<std::string>{"joint1", "joint2", "joint3", "joint4"}},
        {"max_joint_speed", 0.35},
        {"cartesian_speed", 0.08},
        {"planner.plugin", std::string("srf_moveit/CartesianPlanner")},
        {"controller_manager.action", std::string("joint_trajectory_controller/follow_joint_trajectory")}});
```

goal 보내기:

```cpp
srf::ActionClient<srf::msgs::moveit::MoveGroupGoal, srf::msgs::moveit::MoveGroupFeedback,
                  srf::msgs::moveit::MoveGroupResult>
    client(context, srf::msgs::moveit::MOVE_ACTION);

srf::msgs::moveit::MoveGroupGoal goal;
goal.target_pose.pose.position = {0.20, 0.0, 0.10};                     // base_link 기준 (m)
goal.target_pose.pose.orientation = srf::tfmath::from_rpy(0.0, -0.5, 0.0);  // pitch 만 쓰인다: pitch_down = −rpy.pitch → 0.5 rad 아래로
goal.grip = 0.01;
auto result = client.send_goal(goal)->result(20.0);
auto move = std::any_cast<srf::msgs::moveit::MoveGroupResult>(result.result);
// move.error_code == MoveGroupResult::NONE ?
```

같은 `Context` 에 `robot_description` 을 내는 노드(robot_state_publisher 등)와, JTC · JSB 가 켜진 [controller_manager](../../control/README.md) 가 있어야 합니다.

## ROS 2 MoveIt 와 같은 점 · 다른 점

- **같다**: 액션 이름 `move_action`, "모델 → IK → 계획 → FollowJointTrajectory 실행" 구조, 기구학 · 계획기 · 컨트롤러 매니저를 플러그인으로 분리.
- **다르다**: [개요의 비교표](README.md#ros-2-moveit-와-같은-점--다른-점) 를 보세요. 특히 관절 4개 고정, 충돌 검사 없음, `planner_id` · `controller` 무시, 그리퍼 관절 이름 `gripper_left_joint` 고정.

## 주의 · 한계

- **`move_action` 은 컨트롤러 전환을 하지 않습니다.** `controller_manager.switch_service` · `trajectory_controller` · `manual_controller` 파라미터는 선언돼 있고 전환 코드(`ensure_trajectory_controller`)도 있지만, 이를 부르는 Execute 경로가 지금은 어디에도 연결돼 있지 않습니다. 수동 조종용 `arm_command_controller` 가 켜져 JTC 가 꺼져 있으면 JTC 가 goal 을 거절해 `CONTROLLER_FAILED` 가 납니다. 실행 전에 직접 `switch_controller` 로 JTC 를 켜 두세요.
- 헤더 주석은 "기존 Viz용 `moveit_*` 토픽"을 함께 제공한다고 하지만, 입력 토픽(`moveit_target`, `moveit_preset`, Plan · Execute · Cancel)은 처리 함수만 있고 **구독하지 않습니다**. 입력은 `move_action` 과 `scrub` 서비스뿐이고, `moveit_*` 은 출력만 나옵니다.
- `robot_description` 이 **다른 내용으로 두 번째** 오면 플러그인을 다시 초기화하면서 `controller_manager.action` 파라미터를 또 선언하려다 실패해 체인이 "준비 안 됨"이 됩니다. URDF 는 한 번만 내세요.
- goal 은 하나씩만 실행합니다. 실행 중 새 goal 은 거절되며(선점 없음), 바꾸려면 먼저 취소하세요.
- `target_pose.header.frame_id` 는 보지 않습니다. 항상 `base_link` 기준 좌표로 줍니다.

## 관련 문서

- [moveit 개요](README.md) · [kinematics](kinematics.md) · [planners](planners.md) · [controllers](controllers.md)
- [JointTrajectoryController](../../control/joint_trajectory_controller.md) · [노드 목록](../README.md)

## 소스 위치

- [`engine/include/srf/nodes/moveit/move_group.hpp`](../../../../engine/include/srf/nodes/moveit/move_group.hpp)
- [`engine/core/nodes/moveit/move_group.cpp`](../../../../engine/core/nodes/moveit/move_group.cpp)
- [`engine/include/srf/msgs/moveit_msgs.hpp`](../../../../engine/include/srf/msgs/moveit_msgs.hpp)
