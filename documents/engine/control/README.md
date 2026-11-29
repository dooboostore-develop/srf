# control — 하드웨어 제어 계층 (ros2_control 대응)

> **한 줄 요약**: 하드웨어 하나를 **이름 붙은 값(state/command interface)** 으로 내보내는 `Control`, 그 값을 주기마다 읽고 쓰는 **컨트롤러(`Controller`)**, 둘을 이어 수명 주기 · 충돌 · 주기를 관리하는 **`ControllerManager` / `ControlManager`** 로 이뤄진 ros2_control 축소판입니다.

## 언제 쓰나

- 모터 보드 · 팔 · 바퀴 같은 **실제 장치를 SRF 에 붙일 때** — `Control` 하나만 구현하면 관절 상태 발행 · 궤적 실행 · 차동 구동 · 수동 명령 컨트롤러를 그대로 씁니다.
- 같은 관절을 **궤적 실행(JTC)과 수동 조종(forward) 사이에서 바꿔 가며** 써야 할 때 (`switch_controller`).

## 구성 한눈에 보기

| 이름 | 하는 일 | 문서 |
|---|---|---|
| `Control` | 하드웨어 어댑터 — interface 내보내기, `read()` · `write()` | 이 문서 |
| `ControlManager` | 여러 `Control` 을 **각자의 read/write 주기**로 돌리는 실시간 루프 (+ 제어 훅) | 이 문서 |
| `ControllerManager` | 노드. 컨트롤러를 만들고 · 설정 · 활성화 · 전환, `update()` 루프, 서비스 4개 | 이 문서 |
| `JointStateBroadcaster` | position(+velocity, effort) state → `joint_states` | [joint_state_broadcaster.md](joint_state_broadcaster.md) |
| `JointTrajectoryController` | `FollowJointTrajectory` 액션 → position command 보간 | [joint_trajectory_controller.md](joint_trajectory_controller.md) |
| `ForwardCommandController` | `JointState` 토픽 → position command 그대로 | [forward_command_controller.md](forward_command_controller.md) |
| `DiffDriveController` | `cmd_vel` → 바퀴 velocity command, 바퀴 position → `odom` | [diff_drive_controller.md](diff_drive_controller.md) |

## 전체 그림

```mermaid
flowchart LR
  subgraph HW["Control (하드웨어 어댑터, 프로젝트가 구현)"]
    SI["state interfaces<br/>joint1/position<br/>wheel_left_joint/position …"]
    CI["command interfaces<br/>joint1/position<br/>wheel_left_joint/velocity …"]
  end
  subgraph CM["ControllerManager (노드)"]
    JSB["joint_state_broadcaster"]
    JTC["joint_trajectory_controller"]
    FWD["arm_command_controller<br/>(forward, 보통 inactive)"]
    DD["diff_drive_controller"]
  end
  SI --> JSB -- "joint_states" --> OUT1["move_group · robot_state_publisher"]
  SI --> JTC
  SI --> DD -- "odom" --> OUT2["ekf"]
  MV["move_group"] -- "follow_joint_trajectory" --> JTC
  TEL["뷰어 슬라이더"] -- "arm_joint_command" --> FWD
  NAV["nav2 → … → cmd_vel"] --> DD
  JTC --> CI
  FWD --> CI
  DD --> CI
```

`StateInterface` · `CommandInterface` 는 `shared_ptr` 로 **하드웨어와 컨트롤러가 같은 객체를 공유**합니다. 값은 `std::atomic<double>` 이라 하드웨어 루프와 컨트롤러가 다른 스레드에서 읽고 써도 안전합니다. 이름은 `<관절>/<종류>` (`position`, `velocity`, `effort`) 규칙을 씁니다.

## Control — 하드웨어 어댑터

```cpp
class Control {
  virtual bool on_init(const ControlInfo& info);   // info = {name, type, group}
  virtual bool on_activate();
  virtual bool on_deactivate();
  virtual std::vector<std::shared_ptr<StateInterface>>   export_state_interfaces() = 0;
  virtual std::vector<std::shared_ptr<CommandInterface>> export_command_interfaces() = 0;
  virtual bool read(double time, double period) = 0;    // 장치 → state
  virtual bool write(double time, double period) = 0;   // command → 장치
};
```

```mermaid
stateDiagram-v2
  [*] --> Created
  Created --> Initialized: on_init(ControlInfo)
  Initialized --> Active: on_activate()
  Active --> Active: read() → (컨트롤러 update) → write()
  Active --> Inactive: on_deactivate()
  Inactive --> [*]
```

SRF 엔진에는 기본 `Control` 구현이 없습니다. 프로젝트가 만들고(예: OpenCR 보드, 시뮬레이터), 물리 연결의 시작 · 정지는 `srf::hardware::Hardware` 가 따로 맡습니다.

## 두 가지 실행 방식

```mermaid
flowchart TB
  subgraph A["① ControllerManager 가 하드웨어를 소유"]
    direction LR
    A1["ControlRegistry 에서<br/>hardware.plugin 으로 생성"] --> A2["on_init · on_activate<br/>한 번 read"]
    A2 --> A3["타이머 1/update_rate:<br/>read → 활성 컨트롤러 update → write"]
  end
  subgraph B["② ControlManager 가 하드웨어를 돌림 (실기 앱)"]
    direction LR
    B1["ControlManager.add(control, name,<br/>read_period, write_period)"] --> B2["set_control_hook(<br/>cm.update(time, period), period)"]
    B2 --> B3["전용 스레드 (steady clock):<br/>마감된 read 들 → 훅 → 마감된 write 들"]
    B4["ControllerManager(…, Control&)<br/>타이머 없음, update(time, period) 만"] -.-> B2
  end
```

| | ① 소유 모드 | ② 외부 모드 |
|---|---|---|
| 생성자 | `ControllerManager(ctx, name, params, ControlRegistry, controllers)` | `ControllerManager(ctx, name, params, Control&, controllers)` |
| 하드웨어 lifecycle | ControllerManager 가 `on_init` · `on_activate` · (소멸 시) `on_deactivate` | ControlManager 가 `start()` · `stop()` 에서 |
| read / write 주기 | `update_rate` 하나로 같이 | Control 마다 따로 (`write_period=0` 이면 write 안 함) |
| 컨트롤러 update | 같은 타이머 | ControlManager 훅이 `update(time, period)` 호출 |
| `hardware.plugin` | **필수** (비면 예외) | 쓰지 않음 |

### ControlManager

| 함수 | 설명 |
|---|---|
| `add(control, name, read_period, write_period)` | 시작 전에만. 이름 중복 · `read_period ≤ 0` · `write_period < 0` 이면 `false` |
| `set_control_hook(hook, period)` | `hook(time, period)` 를 `period` 마다 (read 와 write 사이) |
| `start(run_loop = true)` | 모든 Control 에 `on_init({name, "control", "srf"})` · `on_activate`. `run_loop` 면 스레드 시작 |
| `poll(time)` | 한 번 돌리기 (`run_loop=false` 로 시험할 때). 실패 개수 반환 |
| `stop()` | 스레드 정지, 역순으로 `on_deactivate` |
| `read_failures()` · `write_failures()` · `hook_failures()` · `missed()` | `false` 반환 · 예외 횟수, 마감을 놓친 횟수 |

마감을 놓치면 밀린 만큼 몰아서 돌리지 않고 "지금 + 주기"로 다음 마감을 잡습니다.

## ControllerManager

### 컨트롤러 수명 주기

```mermaid
stateDiagram-v2
  [*] --> Unconfigured: load_controller<br/>(registry.create + on_init)
  Unconfigured --> Inactive: configure_controller<br/>(on_configure)
  Inactive --> Active: switch_controller start<br/>(충돌 검사 → on_activate)
  Active --> Inactive: switch_controller stop<br/>(on_deactivate)
  Inactive --> Finalized: 노드 소멸 (on_cleanup)
  Active --> Finalized: 노드 소멸 (on_deactivate → on_cleanup)
```

생성자에서 `controller_plugins` 의 이름마다 **load → configure** 하고, `<이름>.auto_activate`(기본 `true`)인 것들을 한 번에 `switch_controller(start, {}, strict)` 합니다. load · configure 가 실패하면 생성자가 예외를 던집니다.

### command interface 독점 (claim)

```mermaid
flowchart LR
  S["start 요청: arm_command_controller"] --> Q{"그 컨트롤러의 command_interface_names() 중<br/>다른 Active 컨트롤러가 쓰는 것이 있나?"}
  Q -- 예 --> N["활성화 실패 (오류 로그)"]
  Q -- 아니오 --> Y["on_activate → Active"]
```

JTC 와 forward 컨트롤러가 같은 `joint1/position` 을 쓰므로 둘을 동시에 켤 수 없습니다. 바꿀 때는 **한 번의 요청으로 stop 과 start 를 함께** 보냅니다 (stop 을 먼저 처리함). JSB 처럼 command 를 쓰지 않는 컨트롤러는 언제나 켤 수 있습니다.

### update 루프

활성(Active) 컨트롤러만 `update(time, period)` 를 받습니다. `time` 은 노드 시계 `now()` 입니다 (외부 모드에서 훅이 넘긴 `time` 은 쓰지 않고 `now()` 를 다시 읽음 — `cmd_vel` 수신 시각과 같은 시간축을 쓰기 위해).

### 서비스

| 이름 | 요청 | 응답 |
|---|---|---|
| `<노드>/list_controllers` | (없음) | `name[]`, `type[]`, `state[]` (`unconfigured` · `inactive` · `active` · `finalized`) |
| `<노드>/load_controller` | `name` | `ok`, `message` (`"loaded"` / `"load failed"`) |
| `<노드>/configure_controller` | `name` | `ok`, `message` |
| `<노드>/switch_controller` | `start_controllers[]`, `stop_controllers[]`, `strictness`(0 = best effort, 1 = strict), `start_asap`, `timeout` | `ok`, `message` (`"switched"` / `"switch failed"`) |

- strict(≠0): 없는 이름이나 활성화 실패가 있으면 **그 자리에서 `false`**. 이미 처리한 stop · start 는 되돌리지 않습니다.
- best effort(0): 없는 stop 은 건너뛰고, start 실패가 있어도 나머지는 계속, 하나라도 실패하면 `ok=false`.
- `start_asap` · `timeout` 은 무시합니다.
- C++ 에서는 `load_controller()`, `configure_controller()`, `switch_controller(start, stop, strictness=1)`, `state_of(name)`(없으면 `Finalized`), `controller_names()`, `state_interfaces()`, `command_interfaces()` 를 바로 부를 수 있습니다.

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `update_rate` | double | `50.0` | > 0 | 소유 모드의 루프 주기 (Hz), 컨트롤러 `period` = 1/값 |
| `hardware.plugin` | string | `""` | 소유 모드에서 필수 | `ControlRegistry` 에 등록한 이름 |
| `hardware.name` | string | `"controller_manager_hardware"` | | `ControlInfo.name` |
| `controller_plugins` | string[] | `[]` | | 시작할 때 load 할 컨트롤러 **이름** 목록 |
| `<이름>.type` | string | (필수) | 레지스트리에 있어야 함 | 아래 표의 타입 문자열 |
| `<이름>.auto_activate` | bool | `true` | | 시작할 때 켤지 |
| `<이름>.*` | | | | 각 컨트롤러 파라미터 (문서 참고) |

### 기본 컨트롤러 (`builtin_controllers()`)

| `<이름>.type` | 클래스 | claim 하는 command |
|---|---|---|
| `joint_state_broadcaster/JointStateBroadcaster` | `JointStateBroadcaster` | 없음 |
| `joint_trajectory_controller/JointTrajectoryController` | `JointTrajectoryController` | `<joint>/position` 들 |
| `forward_command_controller/ForwardCommandController` | `ForwardCommandController` | `<joint>/position` 들 |
| `diff_drive_controller/DiffDriveController` | `DiffDriveController` | `<left>/velocity`, `<right>/velocity` |

## 사용 예

### ① 소유 모드 (테스트 · 시뮬레이터)

```cpp
#include "srf/control/controller_manager.hpp"

srf::control::ControlRegistry hardware;
hardware.add("my_robot/ArmSystem", [] { return std::make_unique<ArmSystem>(); });

srf::control::ControllerManager manager(
    context, "controller_manager",
    {{"update_rate", 50.0},
     {"hardware.plugin", std::string("my_robot/ArmSystem")},
     {"controller_plugins", std::vector<std::string>{"joint_state_broadcaster", "joint_trajectory_controller",
                                                     "arm_command_controller"}},
     {"joint_state_broadcaster.type", std::string("joint_state_broadcaster/JointStateBroadcaster")},
     {"joint_trajectory_controller.type", std::string("joint_trajectory_controller/JointTrajectoryController")},
     {"joint_trajectory_controller.joints", std::vector<std::string>{"joint1", "joint2", "joint3", "joint4"}},
     {"arm_command_controller.type", std::string("forward_command_controller/ForwardCommandController")},
     {"arm_command_controller.joints", std::vector<std::string>{"joint1", "joint2", "joint3", "joint4"}},
     {"arm_command_controller.auto_activate", false}},
    hardware);

// 수동 조종으로 바꾸기
(void)manager.switch_controller({"arm_command_controller"}, {"joint_trajectory_controller"});
```

### ② 외부 모드 (실기 앱, `srf-recycling-ws` 엔진과 같은 방식)

```cpp
#include "srf/control/control_manager.hpp"

auto cm = std::make_unique<srf::control::ControllerManager>(
    context, "controller_manager", controller_params, *opencr_control);   // Control&

srf::control::ControlManager controls;
(void)controls.add(*opencr_control, "opencr_control", /*read*/ 0.01, /*write*/ 0.01);
controls.set_control_hook([&](double t, double p) { cm->update(t, p); }, /*period*/ 0.01);
(void)controls.start();
```

### Control 직접 만들기

```cpp
class ArmSystem final : public srf::control::Control {
 public:
  ArmSystem() {
    for (const char* j : {"joint1", "joint2", "joint3", "joint4"}) {
      state_.push_back(std::make_shared<srf::control::StateInterface>(std::string(j) + "/position"));
      command_.push_back(std::make_shared<srf::control::CommandInterface>(std::string(j) + "/position"));
    }
  }
  std::vector<std::shared_ptr<srf::control::StateInterface>> export_state_interfaces() override { return state_; }
  std::vector<std::shared_ptr<srf::control::CommandInterface>> export_command_interfaces() override { return command_; }
  bool read(double, double) override { /* 장치에서 읽어 state_[i]->set(...) */ return true; }
  bool write(double, double) override { /* command_[i]->get() 을 장치로 */ return true; }
 private:
  std::vector<std::shared_ptr<srf::control::StateInterface>> state_;
  std::vector<std::shared_ptr<srf::control::CommandInterface>> command_;
};
```

### Controller 직접 만들기

`Controller` 를 상속해 `update()` · `type()` (필요하면 `on_init` · `on_configure` · `on_activate` · `on_deactivate` · `on_cleanup`, `command_interface_names()`)을 구현하고, `builtin_controllers()` 로 얻은 레지스트리에 `add` 해 생성자 마지막 인자로 넘깁니다. `on_init(ControllerContext&)` 에서 `context.node->declare_parameter(context.name + ".x", …)`, `context.state("j/position")`, `context.command("j/position")` 를 씁니다.

## ROS 2 ros2_control 과 같은 점 · 다른 점

| | ros2_control | SRF |
|---|---|---|
| 하드웨어 | `hardware_interface::SystemInterface` + URDF `<ros2_control>` 태그 | `Control` + `ControlRegistry`(소유) 또는 `Control&` 직접 전달. URDF 태그 없음 |
| interface 값 | 핸들(loaned interface) | `shared_ptr` 공유 + atomic |
| 컨트롤러 타입 이름 | `joint_trajectory_controller/JointTrajectoryController` … | **같다** |
| 서비스 | list / load / configure / switch / unload / list_hardware … | **list · load · configure · switch 4개** |
| claim | 활성 컨트롤러에 interface 를 빌려줌 (다른 컨트롤러는 접근 불가) | 활성화 때 이름 충돌만 검사. 모든 컨트롤러가 모든 interface 를 볼 수 있음 |
| lifecycle | rclcpp_lifecycle (cleanup → unconfigured 복귀 가능) | 4 상태, cleanup 은 소멸 때만, unload 없음 |
| 하드웨어별 주기 | 하나의 update_rate (최근 버전은 하드웨어별 rate) | ControlManager 로 Control 마다 read/write 주기 |

## 주의 · 한계

- claim 은 **약속**입니다. 컨트롤러는 `ControllerContext` 로 모든 interface 를 받으므로, `command_interface_names()` 에 적지 않은 interface 에 쓰면 막을 수 없습니다.
- `load_controller` 서비스로 새 컨트롤러를 띄우려면 `<이름>.type` 등 파라미터가 **생성자 파라미터 맵에 미리 있어야** 합니다 (없으면 빈 값으로 선언돼 실패).
- 외부 모드에서는 ControllerManager 가 생성자에서 `export_*_interfaces()` 를 부르므로, `Control` 은 `on_init` 전에도 interface 를 내보낼 수 있어야 합니다 (ControlManager 의 `start()` 는 그 뒤에 불림).
- 소유 모드의 update 는 노드 타이머(실행기 스레드)에서 돌아 실시간성이 보장되지 않습니다. 실기에서는 외부 모드를 쓰세요.

## 관련 문서

- [노드 목록](../nodes/README.md)
- [moveit](../nodes/moveit/README.md) — JTC 로 궤적을 보내는 쪽
- [nav2](../nodes/nav2/README.md) — `cmd_vel` 을 만드는 쪽
- [diff_drive_odometry](../nodes/diff_drive_odometry.md) — `joint_states` 만으로 오도메트리를 내는 독립 노드

## 소스 위치

- [`engine/include/srf/control/`](../../../engine/include/srf/control/) — `control.hpp` · `controller.hpp` · `controller_manager.hpp` · `control_manager.hpp` · 컨트롤러 헤더
- [`engine/core/control/`](../../../engine/core/control/) — 구현, `builtin_controllers()` 는 `controller_manager.cpp`
- [`engine/tests/test_control.cpp`](../../../engine/tests/test_control.cpp) — `control_manager_jsb_jtc_and_switch`
