# SRF 문서

SRF(Simple Robot Framework)의 모든 문서는 이 폴더 하나에 있습니다. 처음이면 위에서부터 차례로 읽으면 됩니다.

```mermaid
flowchart LR
  START(["처음 왔다"]) --> README["저장소 README<br/>빠른 시작 · 첫 노드"]
  README --> ENGINE["엔진 개념<br/>Node · 토픽 · QoS · 실행 모델"]
  ENGINE --> NET["피어 통신<br/>로봇끼리 · 프로세스끼리"]
  ENGINE --> NODES["기본 노드<br/>SLAM · 지도 · 내비 · 팔 · 스케줄"]
  NET --> TOOLS["도구<br/>srf 명령 · 녹화"]
  NODES --> SIM["시뮬레이터"]
  NODES --> VIZ["뷰어<br/>웹 · Qt · 터미널"]
  NET --> BRIDGE["ROS 2 브리지"]
  ENGINE --> BENCH["성능 (vs ROS 2)"]
```

## 시작

| 문서 | 내용 |
|---|---|
| [저장소 README](../README.md) | 철학, 빠른 시작, 첫 노드, 무엇이 들어 있나 |
| [엔진 개념](engine/README.md) | Context · Node · 토픽과 QoS · 실행기와 노드별 실행 줄 · 타이머 · 파라미터 · 서비스 · 액션 · TF · URDF · 메시지 · 로그 · 확장 · 유틸 |
| [**피어 통신 (PeerNetwork)**](peer-network.md) | 로봇끼리·프로세스끼리: 찾기 · 연결 일생 · 보안 · 바이트 단위 메시지 · 보내기 스케줄링 · 전체로 퍼지기와 고리 막기 · 서비스·액션 · 검증 · ROS 2 비교 |

## 엔진 — 기본 노드

| 분야 | 문서 |
|---|---|
| 전체 목록 | [기본 노드 한눈에](engine/nodes/README.md) |
| 위치 · 지도 | [cartographer (SLAM)](engine/nodes/cartographer.md) · [ekf](engine/nodes/ekf.md) · [diff_drive_odometry](engine/nodes/diff_drive_odometry.md) · [map_server](engine/nodes/map_server.md) · [map_saver](engine/nodes/map_saver.md) · [map_catalog (마지막 지도·위치 영속)](engine/nodes/map_catalog.md) · [map_marker (마커·구역)](engine/nodes/map_marker.md) · [map_io](engine/nodes/map_io.md) |
| 탐사 · 주행 | [frontier_explorer](engine/nodes/frontier_explorer.md) · [navigator](engine/nodes/navigator.md) · [twist_mux](engine/nodes/twist_mux.md) · [velocity_smoother](engine/nodes/velocity_smoother.md) · [collision_monitor](engine/nodes/collision_monitor.md) |
| 내비게이션 (Nav2) | [개요](engine/nodes/nav2/README.md) · [bt_navigator](engine/nodes/nav2/bt_navigator.md) · [planner_server](engine/nodes/nav2/planner_server.md) · [controller_server](engine/nodes/nav2/controller_server.md) · [behavior_server](engine/nodes/nav2/behavior_server.md) · [costmap](engine/nodes/nav2/costmap.md) · [지역 제어기](engine/nodes/nav2/controllers.md) · [전역 계획기](engine/nodes/nav2/planners.md) |
| 팔 (MoveIt) | [개요](engine/nodes/moveit/README.md) · [move_group](engine/nodes/moveit/move_group.md) · [계획기](engine/nodes/moveit/planners.md) · [기구학](engine/nodes/moveit/kinematics.md) · [컨트롤러](engine/nodes/moveit/controllers.md) |
| 하드웨어 제어 | [개요 (Control · ControllerManager)](engine/control/README.md) · [joint_state_broadcaster](engine/control/joint_state_broadcaster.md) · [joint_trajectory_controller](engine/control/joint_trajectory_controller.md) · [forward_command_controller](engine/control/forward_command_controller.md) · [diff_drive_controller](engine/control/diff_drive_controller.md) |
| 로봇 모델 · TF | [robot_state_publisher](engine/nodes/robot_state_publisher.md) · [tf_echo](engine/nodes/tf_echo.md) |
| 스케줄 | [scheduler (crontab · 영속 · 회차 로그)](engine/nodes/scheduler.md) |

## 도구 · 시뮬레이터 · 뷰어 · 브리지

| 문서 | 내용 |
|---|---|
| [도구](tools/README.md) | [srf 명령 (topic · service · bag · discover)](tools/srf-cli.md) · [녹화·재생 (MCAP)](tools/bag.md) |
| [시뮬레이터](simulator/README.md) | 월드 · 로봇 · 센서 · 불변 스냅샷 · 진실 화면 · 헤드리스 |
| [뷰어](viz/README.md) | [웹](viz/web.md) · [Qt](viz/qt.md) · [터미널 (TUI)](viz/tui.md) |
| [브리지](bridges/README.md) | [ROS 2 브리지](bridges/ros2.md) |
| [성능](benchmarks/README.md) | SRF vs ROS 2 같은 조건 측정 · 측정 방법 · 결과 데이터 |

그림과 스크린샷은 [`images/`](images/) 에 있습니다.

## 문서 쓰는 규칙

- **코드가 기준**: 파라미터 이름·기본값·토픽·서비스는 코드(`declare_parameter`, `create_service` …)에서 그대로 옮긴다. 코드가 바뀌면 문서도 같은 커밋에서.
- **쉽게, 그림으로**: 한 줄 요약 → 언제 쓰나 → 그림(Mermaid) → 동작 원리 → 인터페이스 표 → 사용 예 → 주의·한계 → 관련 문서 → 소스 위치.
- **한곳에**: 문서는 `documents/` 에만. 각 디렉터리의 `README.md` 는 여기를 가리키는 한 줄만 둔다.
