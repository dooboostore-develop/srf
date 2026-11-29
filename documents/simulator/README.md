# 시뮬레이터 (simulator)

> **한 줄 요약**: 로봇 없이도 실기와 **같은 로봇 스택**을 돌리는 가벼운 2.5D 시뮬레이터. 코어는 호출자가 만든 `World` 와 로봇을 고정 주기로 돌리고, 화면이 읽을 **불변 스냅샷**만 만듭니다. 토픽 연결(`cmd_vel`, `scan` …)은 앱이 "하드웨어 스텁"으로 직접 붙입니다.

![시뮬레이터 진실 화면 — 미로 월드, TurtleBot3, 퍽, 잡음 없는 라이다(빨간 점)](../images/simulator-truth-view.png)

*`srf_simulator` 데모의 진실(truth) 화면. 왼쪽 위 HUD 는 시뮬레이션 시각·실제 자세·명령·바퀴 각도. 빨간 점은 잡음 없는 라이다.*

## 언제 쓰나

- 로봇이 없거나, 고장 날까 걱정 없이 내비게이션·SLAM·제어 노드를 돌려 볼 때
- 같은 시드로 **매번 같은 상황**을 만들어 회귀 테스트할 때 (`--seed`)
- 센서 잡음(엔코더 슬립, IMU 바이어스, 라이다 드롭아웃)을 켜고 끄며 알고리즘이 얼마나 버티는지 볼 때 (`--no-noise`)
- 진실(시뮬레이터)과 로봇이 믿는 것(EKF·지도)을 **나란히** 비교할 때

물리 엔진급 정확도(관절 동역학, 마찰 원뿔, 3D 충돌)가 필요하면 Gazebo/Isaac 같은 도구가 맞습니다. 이 시뮬레이터는 **바닥 위 원·상자 충돌 + 레이캐스트** 수준입니다.

## 그림 — 시뮬레이션 루프와 엔진 토픽

```mermaid
flowchart LR
  subgraph SIM["시뮬레이션 스레드 (SimulationRunner, 기본 100 Hz)"]
    direction TB
    POST["post() 로 예약된 작업<br/>(UI 에서 퍽 옮기기 등)"] --> STEP["World::step(dt)<br/>① 객체마다 tick()<br/>② 객체끼리 충돌<br/>③ 벽 밀어내기"]
    STEP --> LIS["listener<br/>· SimulatedTimeSource.set(world.time)<br/>· SnapshotRecorder.record()"]
  end
  subgraph ROBOT["TurtleBot (SimulatorRobot)"]
    TICK["tick(): 차동 구동 적분<br/>라이다 10 Hz · IMU 100 Hz 샘플<br/>(+ 잡음)"]
  end
  STEP -.-> TICK
  LIS --> STORE[("SnapshotStore<br/>shared_ptr&lt;const Snapshot&gt;")]
  STORE --> VIEW["Qt 진실 화면<br/>SimulatorWindow (33 ms)"]

  subgraph APP["데모 앱 접착제 (apps/demo)"]
    BR["RobotBridge 노드"]
    MP["MapPublisher 노드"]
  end
  TICK -- "scan / imu 콜백" --> BR
  BR -- "scan, imu, joint_states(50 Hz)" --> ENG(("SRF 엔진<br/>토픽"))
  ENG -- "cmd_vel" --> BR
  BR -- "set_command()" --> TICK
  MP -- "map (latched), tf_static map→odom,<br/>slam_status" --> ENG
  VIEW -- "W/A/S/D → cmd_vel" --> ENG
  ENG --> NODES["로봇 스택 (실기와 같은 노드)<br/>DiffDriveOdometry → odom<br/>Ekf → odometry/filtered, tf<br/>RobotStatePublisher → tf_static, robot_description"]
  ENG --> VIZ["뷰어 (Qt / Web / TUI)"]
```

핵심은 **두 세계가 분리**돼 있다는 것입니다.

| | 진실 (시뮬레이터 코어) | 로봇이 아는 것 (SRF 토픽) |
|---|---|---|
| 누가 만드나 | `World`, `SimulatorRobot` | 앱의 하드웨어 스텁(`RobotBridge`) + 로봇 노드 |
| 잡음 | 없음 | 스텁/로봇 모델이 입힘 |
| 보는 곳 | `SimulatorWindow` (진실 화면) | `VizWindow` / 웹 / TUI |
| 토픽을 아나 | **모름** (srf 토픽과 무관) | 안다 |

## 데모 실행 — `srf_simulator`

TurtleBot3 Waffle Pi 를 미로 월드에 놓고, 실기와 같은 노드(오도메트리·EKF·robot_state_publisher)를 붙인 데모입니다. 진실 화면과 [Qt 뷰어](../viz/qt.md) 두 창이 뜹니다.

```bash
cmake -S srf -B build -DCMAKE_BUILD_TYPE=Release -DSRF_BUILD_EXAMPLES=ON   # Qt6 필요
cmake --build build --target srf_simulator -j
./build/simulator/srf_simulator                       # 두 창 + 키보드 주행
./build/simulator/srf_simulator --server 9000         # 다른 기기(웹 뷰어, srf 명령)가 붙을 수 있게
```

![같은 데모의 Qt 뷰어 — 로봇이 낸 토픽(지도·스캔·TF·URDF)만으로 그린 화면](../images/viz-qt-3d.png)

*같은 순간의 Qt 뷰어. 진실 화면과 달리 로봇이 토픽으로 낸 것(지도, 잡음 섞인 스캔, EKF 자세, URDF)만 그립니다.*

| 옵션 | 기본 | 뜻 |
|---|---|---|
| `--server PORT` | 끔 | PeerNetwork 로 `0.0.0.0:PORT` 대기. [웹 뷰어](../viz/web.md)·[srf 명령](../tools/srf-cli.md)·[TUI](../viz/tui.md)가 여기에 붙습니다 |
| `--pucks N` | 10 | 흩뿌릴 퍽 수 (+ 집을 수 있는 가는 원기둥 1개가 따로 생김) |
| `--seed N` | 42 | 퍽 배치·잡음 난수 시드 |
| `--no-noise` | (잡음 켬) | 센서 잡음 끄기 |
| `--zoom DIST` | — | 두 화면의 카메라 거리 |
| `--duration SEC` | 무한 | 이 시간 뒤 종료 |
| `--screenshot PATH` | — | `duration`(기본 4초) 뒤 Qt 뷰어 창을 PNG 로 저장하고 종료 |
| `--screenshot-sim PATH` | — | 같은 방식으로 진실 화면을 저장 |
| `--headless` | — | `--duration` 을 안 주면 4초 뒤 끝나게 함 (아래 "주의" 참고) |
| `-h`, `--help` | | 사용법 |

스크린샷 모드나 `--duration` 이 있으면 로봇이 처음부터 `v=0.16, w=0.28` 로 돌며 움직입니다 (위 그림이 그렇게 찍은 것).

```bash
# 이 문서의 그림을 다시 찍는 방법
./build/simulator/srf_simulator --duration 8 --screenshot viz.png --screenshot-sim truth.png
```

### 진실 화면 조작

| 입력 | 동작 |
|---|---|
| `W/A/S/D`, 화살표 | 주행 (`cmd_vel` 토픽으로 발행 — 로봇을 직접 만지지 않음) |
| `Q` / `Z` | 주행 속도 ×1.25 / ÷1.25 (0.25~4배) |
| `F` | 로봇 따라가기 켜기/끄기 |
| `L` | 라이다 표시 켜기/끄기 |
| `C` 또는 `R` | 카메라 초기화 |
| 드래그 / 휠 | 회전 / 줌 |
| `Alt`+드래그 | 퍽 옮기기 (`Alt+Shift` 는 높이) |
| `Esc` | 창 닫기 |

### 데모가 내는 토픽

| 토픽 | 타입 | 누가 | 주기 |
|---|---|---|---|
| `scan` | `sensor_msgs/LaserScan` (360빔, 0.12~3.5 m) | RobotBridge | 10 Hz |
| `imu` | `sensor_msgs/Imu` | RobotBridge | 100 Hz |
| `joint_states` | `sensor_msgs/JointState` (바퀴) | RobotBridge | 50 Hz |
| `cmd_vel` (구독) | `geometry_msgs/Twist` | RobotBridge | — |
| `map` | `nav_msgs/OccupancyGrid` (0.05 m) | MapPublisher | latched |
| `slam_status` | `std_msgs/String` = `localization` | MapPublisher | latched |
| `tf_static` | `map → odom` + URDF 고정 관절 | MapPublisher, robot_state_publisher | latched |
| `robot_description` | URDF 문자열 | robot_state_publisher | latched |
| `odom` | `nav_msgs/Odometry` | diff_drive_odometry (바퀴 엔코더) | |
| `odometry/filtered`, `tf` | EKF 결과 (odom + IMU 각속도) | ekf_filter_node | |

시간은 `SimulatedTimeSource` 를 씁니다. 매 스텝 월드 시각이 엔진 시계가 되므로, 노드의 `now()` 와 타이머가 시뮬레이션 시간을 따릅니다.

## 센서

| 센서 | 구현 | 잡음 (`noisy=true`) |
|---|---|---|
| 라이다 (LDS-01) | `World::ray_distances()` — 벽 상자 + 센서 높이에 걸치는 원기둥 객체에 레이캐스트. 360빔, 10 Hz, 0.12~3.5 m, 마운트 x=-0.064 m · 높이 0.132 m | 거리 σ 0.01 m, 드롭아웃 1% |
| IMU (MPU-9250) | 몸체 각속도·가속도, 100 Hz | 자이로 σ 0.01 + 바이어스 0.005 + 바이어스 랜덤워크, 가속도 σ 0.05 + 바이어스 0.02 |
| 바퀴 엔코더 | 바퀴 각도 (4096 틱 양자화) → `joint_states` | 좌우 슬립 σ 0.05, 스케일 -1% / +1.5% |
| 카메라 | **없음** | — |

라이다는 객체의 높이를 봅니다: 센서 높이보다 낮은 퍽은 라이다에 안 보이고, 들고 있는 물체(`held`)·로봇에 실린 물체(`on_robot`)도 안 보입니다.

## 구조 · 동작 원리

```mermaid
classDiagram
  class World {
    +add_wall(Wall)
    +add(unique_ptr~WorldObject~, pose?) WorldObject*
    +step(dt)
    +ray_distance(x, y, angle, height)
    +ray_distances(x, y, angles, height, out)
    +push_out(x, y, radius)
    +walls() / objects() / time()
  }
  class WorldObject {
    pose, radius, height, z
    mass, friction
    is_static, movable, graspable, held, on_robot
    sides, color
    +tick(time, dt)
    +kind() string
  }
  class SimulatorRobot {
    <<abstract>>
    +state() RobotState
  }
  class Simulator {
    +Simulator(Context&, World&, SimulatorRobot&, SimulatorOptions)
    +start() / stop()
    +runner() SimulationRunner&
    +snapshots() SnapshotStore&
  }
  class SimulationRunner {
    +add_listener(fn)
    +post(fn)
    +step_once()
  }
  class SnapshotStore {
    +set(shared_ptr~const SimulatorSnapshot~)
    +latest()
  }
  World "1" o-- "*" WorldObject
  WorldObject <|-- SimulatorRobot
  SimulatorRobot <|-- TurtleBot
  WorldObject <|-- Puck
  WorldObject <|-- BoxObstacle
  WorldObject <|-- CylinderObstacle
  World <|-- MazeWorld
  World <|-- RoomWorld
  Simulator --> World
  Simulator --> SimulationRunner
  Simulator --> SnapshotStore
```

- **`World`** — 축에 평행한 벽 상자(`Wall`)와 객체들. `step(dt)` 는 ① 모든 객체의 `tick()` ② 원-원 충돌(움직이는 물체끼리 밀기) ③ 벽 밀어내기 순서. srf 토픽과 무관합니다.
- **`WorldObject`** — 바닥 위 원기둥/각기둥 하나. `sides` 가 3·4·6·32 면 삼각·사각·육각·원 모양으로 그려지고, 0 이면 스냅샷에 안 넣습니다.
- **`SimulatorRobot`** — `WorldObject` + `state()` (명령, 관절, 진실 라이다, 화면용 3D 조각 `RobotVisual`). 로봇은 스스로 움직이므로 `movable=false`.
- **`SimulationRunner`** — 월드를 고정 간격으로 실시간에 맞춰 돌리는 스레드. **월드는 이 스레드만 만집니다.** 다른 스레드(UI 등)는 `post(task)` 로 예약하면 다음 스텝 앞에 실행됩니다.
- **`Simulator`** — `World&` + `SimulatorRobot&` 을 받아 Runner 와 `SnapshotRecorder` 를 잇습니다. 로봇을 먼저 `World::add()` 로 넣지 않으면 생성자에서 예외. `SimulatorOptions::step_hz` 기본 100.
- **불변 스냅샷** — 매 스텝 `SimulatorSnapshot`(시각, 로봇 자세·명령·바퀴, 객체 목록, 진실 라이다, RobotVisual)을 새로 만들어 `shared_ptr<const …>` 로 교체합니다. 화면(Qt 스레드)은 `latest()` 로 포인터만 받아 읽으므로 시뮬레이션을 막지 않고, 찢어진 값을 볼 일도 없습니다.
- **Qt 진실 화면** — `SimulatorWindow`(별도 라이브러리 `srf::simulator_qt`)가 33 ms 마다 최신 스냅샷을 QPainter 로 그립니다. 코어는 Qt 를 모릅니다. 옆 패널(`QWidget`)을 주입할 수 있습니다.
- **헤드리스** — `srf::simulator`(코어)와 `srf::simulator_assets` 는 Qt 없이 빌드됩니다. 화면 없이 테스트·학습에 쓸 때는 코어만 링크해 `Simulator` 를 돌리면 됩니다 (`simulator/tests/test_sim.cpp` 가 그렇게 합니다).

| CMake 대상 | 내용 | 의존 |
|---|---|---|
| `srf::simulator` | World / Runner / Snapshot / Simulator | `srf::core` (Qt 없음) |
| `srf::simulator_assets` | MazeWorld, RoomWorld, Puck, Box/CylinderObstacle, TurtleBot | `srf::simulator` |
| `srf::simulator_qt` | SimulatorWindow (진실 화면) | Qt6 |
| `srf_simulator` | 데모 앱 | 위 + `srf::viz`, `SRF_BUILD_EXAMPLES=ON` |

## 확장하기 — 내 월드 · 내 로봇

### 월드 만들기

```cpp
#include "srf/simulator/world.hpp"
#include "srf/simulator/objects/obstacle.hpp"

class MyWorld final : public srf::simulator::World {
 public:
  MyWorld() {
    add_wall({0.0,  2.0, 2.0, 0.025, 0.25});   // center_x, center_y, half_x, half_y, height
    add_wall({0.0, -2.0, 2.0, 0.025, 0.25});
    add(std::make_unique<srf::simulator::CylinderObstacle>(0.15, 0.4, std::array{0.9, 0.3, 0.3}),
        srf::msgs::Pose2D{1.0, 0.5, 0.0});
  }
};
```

바로 쓰는 월드: `MazeWorld(puck_count, seed)` (4.48 × 6.37 m 미로 + 퍽), `RoomWorld(width, height, wall_height, wall_thickness)` (빈 사각 방).

### 로봇 만들기

```cpp
#include "srf/simulator/robot.hpp"

class MyRobot final : public srf::simulator::SimulatorRobot {
 public:
  MyRobot() { radius = 0.2; height = 0.15; }
  void tick(double time, double dt) override {
    // 명령으로 pose 적분, 센서 샘플링 (World* world 로 레이캐스트: world->ray_distances(...))
  }
  srf::simulator::RobotState state() const override {
    srf::simulator::RobotState s;
    // s.scan_ranges, s.scan_pose, s.visuals(Box/Cylinder 조각) 채우기
    return s;
  }
};
```

### 엔진에 붙이기

```cpp
MyWorld world;
auto* robot = static_cast<MyRobot*>(world.add(std::make_unique<MyRobot>()));   // 먼저 월드에 넣는다

srf::simulator::Simulator simulator(app.context(), world, *robot);   // Context 가 SimulatedTimeSource 면 시계도 따라감
simulator.start();
auto snapshot = simulator.snapshots().latest();                     // 화면/텔레메트리용
```

토픽은 앱이 붙입니다. 실기와 같은 로봇 스택을 쓰려면, 실제 하드웨어 드라이버와 **같은 토픽 인터페이스**의 시뮬레이션용 스텁 노드를 만듭니다 — 데모의 `apps/demo/robot_bridge.cpp` 가 그 예입니다 (`cmd_vel` → `set_command`, 센서 콜백 → `scan`/`imu`, 타이머 → `joint_states`). 센서 잡음은 그 스텁(또는 로봇 모델)이 입히고, 진실 화면은 잡음 없는 스냅샷을 그립니다.

진실 화면에 패널을 붙이려면:

```cpp
auto* arm_panel = new ArmPanel(robot);  // 앱에서 만든 QWidget
srf::simulator::SimulatorWindow window(world.walls(), simulator.snapshots(), node, "cmd_vel", {arm_panel});
```

## 주의 · 한계

- **2.5D**: 충돌은 바닥 평면의 원(객체)·축 정렬 상자(벽)만. 회전한 벽, 경사, 관절 동역학은 없습니다.
- **카메라 센서 없음**: 라이다·IMU·바퀴 엔코더만 있습니다.
- 데모의 `--headless` 는 창을 숨기지 않습니다 (Qt 창은 그대로 뜨고, 종료 시간만 4초로 정함). 화면 없는 기기에서는 `QT_QPA_PLATFORM=offscreen` 을 쓰거나, 코어만 링크한 자기 앱을 만드세요.
- 데모는 SLAM 대신 지도를 미리 안다고 보고 `map → odom` 을 정적 TF 로 냅니다.
- `SimulationRunner` 자체의 기본 주기는 60 Hz 이고, `Simulator` 를 거치면 `SimulatorOptions::step_hz`(기본 100 Hz)를 씁니다.
- 실시간에 맞춰 돕니다. 스텝이 조금 밀리면 연달아 돌아 따라잡고, 250 ms 넘게 밀리면 따라잡지 않고 그 시간을 버립니다 (실시간보다 빠르게 돌리는 모드는 없음. 빠르게 돌리려면 `step_once()` 를 직접 부릅니다).

## 관련 문서

- [뷰어 (viz)](../viz/README.md) — 시뮬레이터에 붙여 보는 Qt / 웹 / TUI
- [srf 명령](../tools/srf-cli.md), [녹화·재생](../tools/bag.md) — 시뮬레이션 데이터를 녹화해 회귀 테스트
- [엔진 개념](../engine/README.md) — Context, 시간 소스, 노드
- [피어 네트워크](../peer-network.md) — `--server` 로 다른 기기와 잇기

## 소스 위치

- `simulator/include/srf/simulator/` — `world.hpp`, `robot.hpp`, `runner.hpp`, `snapshot.hpp`, `simulator.hpp`, `simulator_window.hpp`
- `simulator/core/` — 코어 구현 + Qt 진실 화면
- `simulator/worlds/`, `simulator/objects/`, `simulator/robots/turtlebot/` (URDF 포함) — 바로 쓰는 에셋
- `simulator/apps/demo/` — `srf_simulator` 데모 (`main.cpp`, `robot_bridge.*`, `map_publisher.*`)
- `simulator/tests/test_sim.cpp`
