# map_catalog — 이름으로 지도 관리 (불러오기·저장·지우기·모드 전환·마지막 위치 기억)

> **한 줄 요약**: `maps_directory/<이름>/map.yaml` 형태의 지도들을 **이름으로** 불러오고·저장하고·지웁니다. 실제 파일 읽기/쓰기는 [map_server](map_server.md)·[map_saver](map_saver.md) 서비스에 맡기고, 그와 함께 [cartographer](cartographer.md) 모드 전환, [map_marker](map_marker.md) 마커 파일 연결, 출발 위치 알림(`initialpose`), **마지막 지도·위치 저장과 다시 켤 때 복원**까지 한 번에 처리합니다.

## 언제 쓰나

- 웹/Qt 뷰어의 "지도" 패널처럼 **지도 목록을 보여 주고 고르게** 하고 싶을 때.
- "지도 불러오기 = 지도 띄우기 + SLAM을 localization으로 + 마커 불러오기 + 출발 위치 알리기"를 서비스 하나로 하고 싶을 때.
- 로봇을 껐다 켜도 **마지막 지도와 마지막 위치에서** 바로 이어 일하게 하고 싶을 때 (`state_file`).

## 동작 그림

다른 노드와의 관계:

```mermaid
flowchart LR
    UI["뷰어 · LLM · 스크립트"] -- "map_catalog/load_map<br/>save_map · delete_map<br/>unload_map · set_slam_mode" --> MC[map_catalog]
    MC -- "map_server/load_map · unload_map" --> MS[map_server]
    MC -- "map_saver/save_map" --> SV[map_saver]
    MC -- "cartographer_node/set_parameters<br/>(mode)" --> CA[cartographer]
    MC -- "map_marker/load · save · clear" --> MM[map_marker]
    MC -- "initialpose<br/>(출발 마커 / 마지막 위치)" --> CA
    MC -- "map_list · map_name · map_status<br/>(String, 래치)" --> UI
    TF["tf (map → base_footprint)"] -. 위치 추적 .-> MC
    MC <-. "state_file (map.json)" .-> FS[(디스크)]
```

지도 불러오기 순서:

```mermaid
sequenceDiagram
    participant U as 호출자
    participant C as map_catalog
    participant S as map_server
    participant K as cartographer
    participant M as map_marker
    participant F as state_file
    U->>C: load_map {map_url: "office"}
    C->>C: 이름 검사 · maps/office/map.yaml 있나
    C->>S: load_map {"office/map.yaml"}
    S-->>C: RESULT_SUCCESS
    C->>K: set_parameters mode=localization
    C->>M: load {"maps/office/markers.yaml"}
    C->>F: {"map":"office", "pose":null} 저장
    C->>C: pose_settle 초 동안 위치 기록 멈춤
    C-->>K: initialpose ×6 (0.5초 간격)<br/>출발 마커 σ5cm·3° 또는 복원 위치 σ10cm·5°
    C-->>U: map_name="office", map_status="loaded office"
```

다시 켤 때 무엇을 불러오나 (`restore`):

```mermaid
flowchart TD
    A["노드 생성 1초 뒤<br/>(state_file 있고 restore ≠ off)"] --> B{startup_map 있나?}
    B -- 예 --> N[그 이름]
    B -- 아니오 --> C["state_file의 map"]
    N & C --> D{"maps/<이름>/map.yaml 있나?"}
    D -- 아니오 --> E[default_map]
    D -- 예 --> G[그 지도]
    E --> H{이름 있나?}
    H -- 아니오 --> X[아무것도 안 불러옴]
    H -- 예 --> G
    G --> P{"restore = map_and_pose 이고<br/>파일의 map이 같은 이름이고 pose가 있나?"}
    P -- 예 --> R["불러온 뒤 저장된 자세를 initialpose로<br/>σ 10 cm · 5°"]
    P -- 아니오 --> S["불러온 뒤 출발 마커(start_marker_role)를 initialpose로<br/>σ 5 cm · 3° (마커가 없으면 안 보냄)"]
```

## 동작 원리

### 지도 폴더 구조

```
maps_directory/            (비우면 현재 작업 폴더)
├── map.json               ← state_file 예 (선택)
├── office/
│   ├── map.yaml
│   ├── map.pgm
│   └── markers.yaml       ← map_marker가 읽고 씀
└── map_20261129_101500/   ← 이름 없이 저장하면 시각 이름
```

- **목록**: `list_period`초마다 `maps_directory` 아래에서 `map.yaml`이 든 폴더 이름을 정렬해 모으고, 바뀌었을 때만 `map_list`(한 줄에 하나)로 냅니다.
- **이름 규칙**: 비어 있지 않고, `.`·`..`가 아니며, `/`·`\`가 없어야 합니다. 요청에 `office/map.yaml`(불러오기·지우기)이나 `office/map`(저장)처럼 접미사가 붙어 와도 떼고 이름만 씁니다.

### 서비스별 동작

| 서비스 | 하는 일 |
|---|---|
| `load_map` | `map_server/load_map` → 성공하면 cartographer `mode=localization` → 마커 `load` → 상태 파일에 지도 이름 저장 → `pose_settle` 동안 위치 기록 멈춤 → 출발 위치 알림 → `map_name` 발행 |
| `save_map` | 이름이 비면 `map_YYYYMMDD_HHMMSS` → `map_saver/save_map`(`<이름>/map`) → 마커 `save`(`<이름>/markers.yaml`) → 이 이름을 **지금 지도**로 → 상태 파일 저장 |
| `delete_map` | 폴더를 통째로 지움. 지금 불러온 지도였으면 `map_server/unload_map` → `mode=idle` → 마커 `clear` → 상태 파일의 지도 비움 |
| `unload_map` | `map_server/unload_map` → `mode=idle` → 마커 `clear` → 상태 파일의 지도 비움 (폴더는 남김) |
| `set_slam_mode` | `mapping`/`localization`/`idle`만 받음. cartographer의 `mode` 파라미터를 바꿈. `mapping`으로 바꾸면 **옛 지도 마커를 비우고**(새 지도는 좌표계가 다르므로), 불러온 지도가 있었으면 `map_server`에서 내리고, 상태 파일의 지도를 비움 |

`map_status`에는 `"ready"`, `"loaded office"`, `"saved office"`, `"map not found: …"`, `"load failed: …"`, `"slam mode: mapping"` 같은 마지막 결과가 래치로 나갑니다.

### 출발 위치 알림 (`start_marker_role`)

지도를 불러올 때(서비스로 부르든 복원이든) `<지도>/markers.yaml`에서 `properties.role`이 `start_marker_role`(기본 `start`)인 마커를 찾아, 그 자세를 `initialpose`로 냅니다.

- 공분산: **σ 5 cm · 3°** (`cov[0] = cov[7] = 0.05²`, `cov[35] = (3°)²`). 지도에 적어 둔 위치는 정확하다고 보고, cartographer가 이 범위 안에서만 맞추게 합니다 ([cartographer 탐색 범위](cartographer.md#3-다시-맞추기-relocalization--탐색-범위-넓히기)).
- 지도를 막 바꾼 직후엔 odom TF가 늦을 수 있어 **0.5초마다 6번** 같은 값을 다시 보냅니다 (같은 자리라 반복해도 무해).
- `start_marker_role`을 `""`로 하면 끕니다. 마커가 없으면 보내지 않습니다.

### 영속 — `state_file` (예: `maps/map.json`)

`state_file`을 주면 켜집니다 (비우면 이 기능 전체가 꺼짐). 파일 내용:

```json
{"map": "office", "pose": {"x": 2.6, "y": 0.1, "yaw": 0.0, "frame": "map"}, "pose_source": "tracked", "updated": "2026-11-29 10:15:00"}
```

| 필드 | 뜻 |
|---|---|
| `map` | 지금 지도 이름 (없으면 `""`) |
| `pose` | 마지막 위치 (`map` 좌표계). 지도가 바뀌면 `null`로 비움 — 다른 지도의 좌표는 뜻이 없으므로 |
| `pose_source` | `initialpose`(사람·노드가 알린 위치) / `tracked`(TF로 따라가며 적은 위치) / `restored`(복원한 위치) |
| `updated` | 저장한 벽시계 시각 |

**언제 바로 저장하나**

- 지도 `load` · `save` · `unload` · `delete`, `mapping` 전환 (지도 이름이 바뀜)
- `initialpose`를 받았을 때 (지도가 불러와져 있고 `frame_id`가 `map_frame`일 때) → 그 뒤 `pose_settle`초 동안 TF 기록 멈춤
- 움직일 때: `pose_save_period`초마다 TF `map_frame → robot_base_frame`을 보고, 마지막 저장 위치에서 `pose_save_distance` 이상 움직였거나 `pose_save_angle` 이상 돌았으면 저장 (`pose_source=tracked`)
- 지도를 불러온 직후와 `initialpose` 직후 `pose_settle`초 동안은 위치 추정이 자리 잡는 중이라 TF 위치를 적지 않습니다.

저장은 임시 파일(`.tmp`)에 쓰고 이름을 바꿉니다 — 쓰다가 전원이 꺼져도 앞 파일이 남습니다.

**켤 때 복원** (`restore`, 노드 생성 1초 뒤 — map_server·cartographer가 다 뜬 다음)

| `restore` | 불러올 지도 | 위치 |
|---|---|---|
| `map_and_pose` (기본) | `startup_map` > 파일의 `map` > `default_map` | 파일의 `pose`를 `initialpose`로, **σ 10 cm · 5°** (꺼진 동안 밀렸을 수 있어 출발 마커보다 넓게). 파일의 지도와 같은 지도일 때만 |
| `map` | 같음 | 지도의 출발 마커로 (시뮬레이터처럼 켤 때마다 로봇이 출발점에 다시 놓이는 경우) |
| `off` | 불러오지 않음 | — |

`startup_map`은 파일 내용보다 우선(강제)이고, 고른 이름의 폴더가 없으면 `default_map`으로 넘어갑니다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 출력 | `map_list_topic` 값 (기본 `map_list`) | `std_msgs/String` | `QOS_LATCHED` | 지도 이름들 (줄바꿈 구분) |
| 출력 | `map_name_topic` 값 (기본 `map_name`) | `std_msgs/String` | `QOS_LATCHED` | 지금 지도 이름 (없으면 `""`) |
| 출력 | `map_status_topic` 값 (기본 `map_status`) | `std_msgs/String` | `QOS_LATCHED` | 마지막 결과 |
| 출력 | `initialpose` | `geometry_msgs/PoseWithCovarianceStamped` | `QOS_DEFAULT` | 출발 마커 / 복원 위치 |
| 입력 (`state_file`일 때) | `initialpose` | `geometry_msgs/PoseWithCovarianceStamped` | `QOS_DEFAULT` | 위치 기록 |
| 입력 (`state_file`일 때) | `tf`, `tf_static` | `tf2_msgs/TFMessage` | `QOS_TF` / `QOS_TF_STATIC` | 위치 추적 |

### 서비스 (제공)

| 이름 | 요청 → 응답 |
|---|---|
| `<노드이름>/load_map` | `nav2::LoadMapRequest{map_url=이름}` → `nav2::LoadMapResponse{result}` |
| `<노드이름>/save_map` | `nav2::SaveMapRequest{map_url=이름, …}` → `nav2::SaveMapResponse{result}` |
| `<노드이름>/delete_map` | `nav2::DeleteMapRequest{map_url=이름}` → `nav2::DeleteMapResponse{result, message}` |
| `<노드이름>/unload_map` | `std_msgs/Empty` → `std_msgs/Empty` |
| `<노드이름>/set_slam_mode` | `std_msgs/String{mapping\|localization\|idle}` → `std_msgs/Bool` |

### 서비스 (부르는 쪽)

`<map_server>/load_map`, `<map_server>/unload_map`, `<map_saver>/save_map`, `<cartographer_node>/set_parameters`, `<map_marker>/load|save|clear`. 없으면 해당 단계만 실패하고 로그를 남깁니다 (마커 노드가 없으면 경고 한 번).

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `maps_directory` | string | `""` | | 지도 폴더 (비우면 현재 작업 폴더) |
| `map_frame` | string | `"map"` | | |
| `list_period` | double | `1.0` | > 0 | 목록 갱신 주기 (초) |
| `map_server` | string | `"map_server"` | | map_server 노드 이름 |
| `map_saver` | string | `"map_saver"` | | map_saver 노드 이름 |
| `map_list_topic` | string | `"map_list"` | | |
| `map_name_topic` | string | `"map_name"` | | |
| `map_status_topic` | string | `"map_status"` | | |
| `cartographer_node` | string | `"cartographer_node"` | | 모드를 바꿀 노드 |
| `map_marker` | string | `"map_marker"` | | 마커 노드 이름 (`""`면 묶지 않음) |
| `start_marker_role` | string | `"start"` | | 출발 마커 `role` (`""`면 끔) |
| `state_file` | string | `""` | | 영속 파일 경로 (`""`면 영속 끔) |
| `restore` | string | `"map_and_pose"` | `map_and_pose`·`map`·`off` | 켤 때 복원 |
| `startup_map` | string | `""` | | 켤 때 강제로 불러올 지도 |
| `default_map` | string | `""` | | 불러올 것이 없을 때 지도 |
| `robot_base_frame` | string | `"base_footprint"` | | 위치 추적 좌표계 |
| `pose_save_period` | double | `1.0` | > 0 | 위치 확인 주기 (초) |
| `pose_save_distance` | double | `0.05` | > 0 | 이만큼 움직이면 저장 (m) |
| `pose_save_angle` | double | `3°` (0.0524 rad) | > 0 | 이만큼 돌면 저장 (rad) |
| `pose_settle` | double | `5.0` | ≥ 0 | load·initialpose 뒤 위치 기록 멈춤 (초) |

## 사용 예

```cpp
#include "srf/nodes/cartographer.hpp"
#include "srf/nodes/map/map_catalog.hpp"
#include "srf/nodes/map/map_marker.hpp"
#include "srf/nodes/map/map_saver.hpp"
#include "srf/nodes/map/map_server.hpp"

const std::string maps = "/home/robot/maps";
nodes.push_back(std::make_unique<srf::nodes::MapServer>(
    context, "map_server", std::map<std::string, srf::ParamValue>{{"maps_directory", maps}}));
nodes.push_back(std::make_unique<srf::nodes::MapSaver>(
    context, "map_saver", std::map<std::string, srf::ParamValue>{{"maps_directory", maps}}));
nodes.push_back(std::make_unique<srf::nodes::MapMarker>(context));
nodes.push_back(std::make_unique<srf::nodes::Cartographer>(
    context, "cartographer_node", std::map<std::string, srf::ParamValue>{{"mode", std::string("idle")}}));
nodes.push_back(std::make_unique<srf::nodes::MapCatalog>(
    context, "map_catalog",
    std::map<std::string, srf::ParamValue>{
        {"maps_directory", maps},
        {"state_file", maps + "/map.json"},   // 다시 켜면 마지막 지도·위치로
        {"default_map", std::string("office")},
    }));
```

다른 노드에서:

```cpp
#include "srf/msgs/nav2_srv.hpp"
namespace nav2 = srf::msgs::nav2;

call_service<srf::msgs::String, srf::msgs::Bool>("map_catalog/set_slam_mode", srf::msgs::String{"mapping"});
// ... 돌아다니며 지도 만들기 ...
nav2::SaveMapRequest save;
save.map_url = "warehouse";                // 비우면 map_YYYYMMDD_HHMMSS
call_service<nav2::SaveMapRequest, nav2::SaveMapResponse>("map_catalog/save_map", save);
call_service<nav2::LoadMapRequest, nav2::LoadMapResponse>("map_catalog/load_map", nav2::LoadMapRequest{"warehouse"});
```

출발 마커 (`maps/warehouse/markers.yaml`):

```yaml
markers:
  - name: home
    kind: pose
    position: [1.25, 0.0, 0.0]
    yaw: 0
    properties: {role: start}
```

## ROS 2 와 다른 점

- ROS 2(nav2)에는 지도 목록·이름 관리 노드가 따로 없습니다. 이 노드는 nav2의 `map_server`/`map_saver` 서비스를 그대로 쓰면서 그 위에 "지도 = 폴더 하나(지도 + 마커)" 규칙을 얹은 SRF 전용 노드입니다.
- 마지막 지도·위치를 파일로 기억했다가 다시 켤 때 지도 선택과 초기 위치를 함께 이어 가는 기능(`state_file`)도 SRF 전용입니다.

## 주의 · 한계

- 서비스 핸들러는 호출한 스레드에서 다른 서비스를 동기로 부르며 진행합니다. 저장은 map_saver의 `save_map_timeout`만큼 걸릴 수 있습니다.
- 서비스 핸들러(호출 스레드)와 타이머(노드 줄)가 함께 상태를 만집니다. 목록·이름·상태와 영속 상태는 뮤텍스로 보호되지만, `settle_until_`처럼 보호 없이 쓰는 값도 있습니다 (코드 기준).
- 지도를 불러올 때 복원 위치를 `initialpose`로 알리면 그 메시지를 이 노드도 다시 받아 `pose_source`가 곧 `initialpose`로 바뀝니다 (의미상 같은 위치).
- `save_map` 직후 지도 이름이 바뀌면서 저장된 `pose`는 비워지고, 다음 위치 추적 주기에 다시 채워집니다.
- `delete_map`은 폴더를 통째로 지웁니다 (휴지통 없음).

## 관련 문서

- [map_server](map_server.md) · [map_saver](map_saver.md) · [map_io](map_io.md) · [map_marker](map_marker.md)
- [cartographer](cartographer.md) — 모드, initialpose 공분산 → 탐색 범위
- [scheduler](scheduler.md) — 같은 방식(파일 영속)의 다른 노드

## 소스 위치

- [`engine/include/srf/nodes/map/map_catalog.hpp`](../../../engine/include/srf/nodes/map/map_catalog.hpp)
- [`engine/core/nodes/map/map_catalog.cpp`](../../../engine/core/nodes/map/map_catalog.cpp)
- 테스트: [`engine/tests/test_map_marker.cpp`](../../../engine/tests/test_map_marker.cpp) (영속·복원), [`engine/tests/test_map_nodes.cpp`](../../../engine/tests/test_map_nodes.cpp)
