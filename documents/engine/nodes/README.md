# 기본 노드 목록

SRF 엔진(`srf_core`)에 들어 있는 노드들입니다. 모두 `srf::Node`를 상속한 C++ 클래스이고, `std::make_unique<…>(context, "이름", {{파라미터, 값}, …})`로 만들어 `srf::App`에 넘기면 됩니다. 노드·토픽·파라미터 같은 기본 개념은 [엔진 가이드](../README.md)를 먼저 보세요.

## 한눈에 보기 — 보통 이렇게 잇습니다

```mermaid
flowchart LR
    subgraph 위치추정["위치 추정"]
      JS[joint_states] --> DDO[diff_drive_odometry]
      DDO -- odom --> EKF[ekf]
      IMU[imu] --> EKF
      SCAN[scan] --> CARTO[cartographer]
      EKF -- "tf odom→base" --> CARTO
    end
    subgraph 지도["지도"]
      MC[map_catalog] --> MS[map_server]
      MC --> SV[map_saver]
      MC --> MM[map_marker]
      MC -- mode --> CARTO
      MS -- map --> CARTO
    end
    subgraph 주행["주행 명령"]
      NAV["navigator / nav2"] -- cmd_vel_nav --> MUX[twist_mux]
      TELEOP[teleop] -- cmd_vel_teleop --> MUX
      MUX --> VS[velocity_smoother] --> CM[collision_monitor] -- cmd_vel --> HW[하드웨어]
    end
    FE[frontier_explorer] -- navigate_to_pose --> NAV
    SCH[scheduler] -- "goal (액션)" --> TASK[작업 액션]
    RSP[robot_state_publisher] -- "tf / tf_static" --> CARTO
```

## 노드 표

### 위치 추정 · 좌표

| 노드 | 기본 이름 | 한 줄 요약 |
|---|---|---|
| [diff_drive_odometry](diff_drive_odometry.md) | `diff_drive_odometry` | `joint_states`의 바퀴 각을 적분해 `odom`과 `odom → base_footprint` TF를 냄 |
| [ekf](ekf.md) | `ekf_filter_node` | 오도메트리 + IMU를 2D 확장 칼만 필터로 섞어 `odometry/filtered`를 냄 (robot_localization) |
| [cartographer](cartographer.md) | `cartographer_node` | 2D SLAM: 스캔 매칭으로 `map → odom`, mapping/localization 모드, initialpose 공분산 → 탐색 범위 |
| [robot_state_publisher](robot_state_publisher.md) | `robot_state_publisher` | URDF로 `robot_description`·`tf_static`·관절 `tf`를 냄 |
| [tf_echo](tf_echo.md) | `tf_echo` | 두 좌표계 사이 변환을 주기적으로 로그에 찍음 (tf2_echo) |

### 지도

| 노드 / 모듈 | 기본 이름 | 한 줄 요약 |
|---|---|---|
| [map_server](map_server.md) | `map_server` | yaml+PGM 지도를 `map` 토픽(래치)으로, `load_map`·`unload_map` 서비스 |
| [map_saver](map_saver.md) | `map_saver` | `save_map` 서비스로 `map` 토픽을 yaml+PGM으로 저장 |
| [map_catalog](map_catalog.md) | `map_catalog` | 이름으로 지도 불러오기·저장·지우기, SLAM 모드 전환, 출발 마커, 마지막 지도·위치 영속·복원 |
| [map_marker](map_marker.md) | `map_marker` | 지도 위 마커·구역(keepout·speed …)을 한 메시지로, 추가·수정·삭제 서비스, `markers.yaml` |
| [map_io](map_io.md) | (함수) | `load_map` / `save_map` — nav2 지도 파일 형식 읽기·쓰기 |

### 주행 · 안전

| 노드 | 기본 이름 | 한 줄 요약 |
|---|---|---|
| [navigator](navigator.md) | `navigator` | 가벼운 내비게이션: `goal_pose`를 A*로 계획하고 따라가 `cmd_vel_nav`를 냄 |
| [twist_mux](twist_mux.md) | `twist_mux` | 여러 속도 명령 중 우선순위가 높고 살아 있는 것 하나만 통과, lock으로 막기 |
| [velocity_smoother](velocity_smoother.md) | `velocity_smoother` | 속도·가속도 한계로 명령을 부드럽게, 입력이 끊기면 0으로 |
| [resource_monitor](resource_monitor.md) | `resource_monitor` | 장비의 CPU·RAM·swap·온도·GPU 와 이 프로세스의 CPU·RSS 를 `diagnostics`(`Resources`)로 |
| [collision_monitor](collision_monitor.md) | `collision_monitor` | 라이다 + 로봇 주변 영역으로 마지막에 멈춤·감속·제한 |
| [frontier_explorer](frontier_explorer.md) | `explore` | `explore` 액션: 프론티어로 `navigate_to_pose`를 보내며 지도를 자동으로 채움 |

### 작업

| 노드 | 기본 이름 | 한 줄 요약 |
|---|---|---|
| [scheduler](scheduler.md) | `scheduler` | cron 시각에 String 액션으로 goal을 보냄, 작업 목록·회차 로그 파일 영속 |

### 큰 묶음 (따로 문서)

| 묶음 | 내용 |
|---|---|
| [nav2](nav2/README.md) | costmap, 전역 계획기(Navfn·Theta*·Smac), 지역 제어기(Pure Pursuit·DWB·MPPI·Rotation Shim), 행동 서버, 행동 트리 내비게이터 |
| [moveit](moveit/README.md) | 팔 동작 계획: 기구학, 데카르트·관절 공간 계획기, 실행 |
| [control](../control/README.md) | 하드웨어 제어: 컨트롤러 매니저, 관절 상태 발행, 궤적·순방향·차동 구동 컨트롤러 |

## 공통 규칙

- **이름**: 생성자 두 번째 인자. 서비스 이름은 대개 `<노드이름>/…`라서 이름을 바꾸면 서비스 이름도 바뀝니다.
- **파라미터**: 세 번째 인자 `std::map<std::string, srf::ParamValue>` 또는 `Context::Options::parameters`로 줍니다 (`Options` 쪽이 더 셉니다). 표에 "생성 시에만"이라고 적힌 것은 실행 중에 바꿔도 반영되지 않습니다.
- **모든 노드에 공통**: `log_level` 파라미터(`"INFO"` 기본)와 파라미터 서비스 5개(`<노드이름>/get_parameters` 등). [엔진 가이드: 파라미터](../README.md#파라미터)
- **스레드**: 구독·타이머 콜백은 노드 줄(Strand)에서 하나씩, 서비스 핸들러는 부른 쪽 스레드에서 돕니다. [엔진 가이드: 실행 모델](../README.md#실행기와-strand-실행-모델)

## 소스 위치

- 헤더: [`engine/include/srf/nodes/`](../../../engine/include/srf/nodes/)
- 구현: [`engine/core/nodes/`](../../../engine/core/nodes/)
- 테스트: [`engine/tests/`](../../../engine/tests/) (`test_nodes.cpp`, `test_map_nodes.cpp`, `test_map_marker.cpp`, `test_cartographer.cpp`, `test_explore.cpp`, `test_scheduler.cpp` …)
