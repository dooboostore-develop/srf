# map_marker — 지도 위 마커·구역 (한 노드, 한 메시지)

> **한 줄 요약**: 지도 위의 **마커**(이름 붙은 3D 자세 + 크기)와 **구역**(다각형 기둥·상자·구)을 한 메시지 `srf_msgs/MapMarkers`로 모아 `map_markers` 토픽(래치)에 내고, 실행 중 어느 노드든 서비스로 추가·수정·삭제할 수 있게 합니다. 지도 폴더의 `markers.yaml`과 묶여 저장·불러오기됩니다.

## 언제 쓰나

- "바구니 앞", "충전기", "출발 위치"처럼 **이름으로 찾을 자리**를 지도에 적어 두고 작업 로직에서 쓰고 싶을 때.
- "이 통로는 못 들어감(keepout)", "여기선 0.12 m/s 이하(speed)" 같은 **구역 규칙**을 주고 싶을 때 — nav2 costmap의 `keepout_filter`·`speed_filter`가 이 토픽을 읽습니다.
- 카메라로 찾은 물건처럼 **잠깐만 있는 마커**(`lifetime`, `persistent=false`)를 다른 노드와 공유하고 싶을 때.

ROS 2에서는 RViz Marker(그리기만)·Nav2 costmap filter(마스크 이미지)·collision_monitor 다각형·waypoint YAML로 흩어진 것을 하나로 모은 SRF 전용 노드입니다.

![지도 마커·구역 (웹 Viz)](../../images/map_markers.png)

## 동작 그림

```mermaid
flowchart LR
    W["웹 Viz 패널 · 작업 로직 · 검출 노드"] -- "map_marker/upsert · remove · set" --> MM[map_marker]
    MC[map_catalog] -- "map_marker/load · save · clear" --> MM
    MM <--> F[("maps/지도이름/markers.yaml")]
    MM -- "map_markers<br/>(srf_msgs/MapMarkers, 래치)" --> CM["costmap keepout/speed 필터"]
    MM -- "map_markers" --> V["뷰어 · bag · 다른 노드"]
```

마커 하나의 일생:

```mermaid
stateDiagram-v2
    [*] --> 메모리: upsert (새 이름)
    메모리 --> 메모리: upsert (같은 이름 → 덮어씀)
    메모리 --> 파일에도: persistent=true 이고 autosave 이고 지금 파일이 있음
    메모리 --> [*]: remove / clear / set
    메모리 --> [*]: lifetime 초 지남 (0.5초마다 검사)
    파일에도 --> [*]: remove (파일도 다시 씀)
```

## 동작 원리

### 메시지

```cpp
struct MapMarker {            // 이름 붙은 자세
  std::string name;           // 고유 (같은 이름으로 넣으면 갱신)
  std::string kind;           // 자유 문자열
  std::string frame_id = "map";
  std::string owner;          // 책임지는 노드 (비면 사람이 만든 것)
  Pose pose;
  Vector3 scale;              // 크기 (0이면 점)
  std::vector<KeyValue> properties;  // 자유 키-값 (category=can, capacity=5, role=start …)
  double lifetime = 0.0;      // > 0 이면 그 시간 뒤 사라짐 (초)
  bool persistent = true;     // false면 파일에 저장 안 함
};
struct MapZone {              // 3D 영역
  std::string name, kind, frame_id = "map", owner;
  std::string shape = "polygon";     // "polygon" | "box" | "sphere"
  std::vector<Point> polygon;        // polygon: 바닥 다각형 3점 이상
  double min_z = 0.0, max_z = 0.0;   // polygon 높이 범위 (둘 다 0이면 높이 제한 없는 2D)
  Pose pose;                         // box·sphere 중심 (box는 방향 포함)
  Vector3 size;                      // box: 변 길이, sphere: x = 반지름
  std::vector<KeyValue> properties;
  double lifetime = 0.0;
  bool persistent = true;
};
struct MapMarkers { Header header; std::vector<MapMarker> markers; std::vector<MapZone> zones; };
```

`kind`는 자유지만, 엔진이 뜻을 아는 구역 kind는 두 가지입니다.

| zone kind | 누가 읽나 | 뜻 |
|---|---|---|
| `keepout` | costmap `keepout_filter` | 못 들어감 |
| `speed` | costmap `speed_filter` → controller | `properties.speed_limit`(m/s) 이하로 |

### 서비스 동작

- **`upsert`**: 들어온 마커·구역마다 **이름이 같으면 덮어쓰고 없으면 추가**합니다. `lifetime > 0`이면 만료 시각을 잡고, 0이면 만료를 지웁니다. 하나라도 `persistent`면 자동 저장합니다.
- **`remove`**: 이름 목록(쉼표나 줄바꿈 구분, 앞뒤 공백 무시)을 마커·구역 **양쪽에서** 지웁니다. 하나라도 지웠으면 `true`.
- **`set`**: 전부 비우고 요청 내용으로 바꾼 뒤 자동 저장합니다 (빈 목록도 파일에 반영).
- **`clear`**: 전부 비우고 **지금 파일과의 연결도 끊습니다** (지도를 내릴 때). 파일은 건드리지 않습니다.
- **`load`**: 그 경로를 읽어 바꾸고 지금 파일로 기억합니다. **파일이 없으면 빈 목록**(새 지도)으로 성공합니다. 형식 오류면 `false`.
- **`save`**: 경로가 비면 지금 파일에 씁니다. 지금 파일도 없으면 `false`. 쓴 경로가 지금 파일이 됩니다.
- **자동 저장(`autosave`)**: 켜져 있고 지금 파일이 있으면, persistent 항목을 넣거나 지울 때마다 바로 파일에 씁니다. 지도를 아직 불러오지 않았으면(지금 파일 없음) 메모리에만 두고, 나중에 [map_catalog](map_catalog.md)가 지도를 저장할 때 같이 저장됩니다.
- **만료**: 0.5초마다 `lifetime`이 지난 항목을 지웁니다.
- 바뀔 때마다 전체 목록을 `header.frame_id = frame_id`, 지금 시각으로 래치 발행합니다.

### 파일 형식 (`markers.yaml`)

```yaml
# srf map markers (map_marker). 단위: m, rad. 자세 = position + orientation[x,y,z,w]
markers:
  - name: bin_can
    kind: drop
    position: [7.6, 2.9, 0.1]      # 2개(x, y)만 써도 됨
    yaw: 0                          # 또는 orientation: [x, y, z, w]
    scale: [0.3, 0.3, 0.5]
    properties: {category: can, capacity: 5}
zones:
  - name: walkway
    kind: keepout
    polygon: [[0, 7.2], [24, 7.2], [24, 8.2], [0, 8.2]]
    z: [0, 2.0]                     # 선택: 높이 범위
  - name: near_mat
    kind: speed
    polygon: [[3, 3], [5, 3], [5, 5], [3, 5]]
    properties: {speed_limit: 0.12}
  - name: conveyor_space
    kind: info
    shape: box
    position: [13, 12, 1.2]
    size: [9.4, 0.8, 0.7]
```

- 손으로 써도 됩니다. 모르는 키나 최상위 키(`markers`/`zones` 외)는 오류이며 몇 번째 항목인지 알려 줍니다.
- 저장은 persistent 항목만, 임시 파일에 쓰고 이름 바꾸기로 합니다. `lifetime`은 파일에 저장되지 않습니다. 저장할 때 방향은 `orientation: [x, y, z, w]`로 씁니다.

### 도우미 함수 (작업 로직·costmap에서)

| 함수 | 하는 일 |
|---|---|
| `find_marker(markers, name)` / `find_zone(markers, name)` | 이름으로 찾기 (없으면 `nullptr`) |
| `zones_at(markers, x, y, kind = "")` | (x, y)를 덮는 구역들 (바닥 투영) |
| `zone_contains(zone, x, y, z = nullopt)` | 점이 구역 안인가. `z`가 없으면 바닥 투영(2D) |
| `zone_footprint(zone)` | 바닥 투영 다각형 (box는 8꼭짓점의 볼록 껍질, sphere는 24각형) |
| `speed_limit_at(markers, x, y)` | 덮는 `speed` 구역의 `speed_limit` 중 가장 작은 값 |
| `marker_property(props, key)` / `marker_property_number(props, key)` | properties 값 읽기 |
| `load_markers(path)` / `save_markers(m, path)` / `markers_to_yaml` / `markers_from_yaml` | 파일 |

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 출력 | `topic_name` 값 (기본 `map_markers`) | `srf_msgs/MapMarkers` | `QOS_LATCHED` | 지금 마커·구역 전부 |

### 서비스

| 이름 | 요청 → 응답 | 설명 |
|---|---|---|
| `<노드이름>/upsert` | `MapMarkers` → `Bool` | 추가·수정 |
| `<노드이름>/remove` | `String` (이름들) → `Bool` | 삭제 |
| `<노드이름>/set` | `MapMarkers` → `Bool` | 전부 바꾸기 |
| `<노드이름>/clear` | `Empty` → `Empty` | 전부 비우기 + 파일 연결 끊기 |
| `<노드이름>/load` | `String` (경로) → `Bool` | 파일에서 읽기 |
| `<노드이름>/save` | `String` (경로, 빈 값 = 지금 파일) → `Bool` | 파일에 쓰기 |

### 파라미터

| 이름 | 타입 | 기본값 | 설명 |
|---|---|---|---|
| `file` | string | `""` | 시작할 때 읽을 `markers.yaml` (있으면 읽고 지금 파일로) |
| `topic_name` | string | `"map_markers"` | 발행 토픽 |
| `frame_id` | string | `"map"` | 발행 메시지 `header.frame_id` |
| `autosave` | bool | `true` | persistent 항목 변경 시 지금 파일에 바로 쓰기 |

## 사용 예

노드 만들기:

```cpp
#include "srf/nodes/map/map_marker.hpp"
nodes.push_back(std::make_unique<srf::nodes::MapMarker>(context));   // 이름 "map_marker"
```

다른 노드에서 검출 결과를 10초짜리 일시 마커로 올리기:

```cpp
srf::msgs::MapMarkers update;
srf::msgs::MapMarker can;
can.name = "can_1";
can.kind = "detected";
can.pose.position = {3.2, 1.1, 0.0};
can.pose.orientation.w = 1.0;
can.properties = {{"category", "can"}};
can.lifetime = 10.0;
can.persistent = false;
update.markers.push_back(can);
call_service<srf::msgs::MapMarkers, srf::msgs::Bool>("map_marker/upsert", update);
```

구독해서 쓰기:

```cpp
subscribe<srf::msgs::MapMarkers>("map_markers", [this](const srf::msgs::MapMarkers& markers) {
  if (const auto* bin = srf::nodes::find_marker(markers, "bin_can")) { goal_ = bin->pose; }
  if (auto limit = srf::nodes::speed_limit_at(markers, x_, y_)) { max_speed_ = *limit; }
}, srf::QOS_LATCHED);   // 늦게 구독해도 지금 목록을 받으려면 래치로
```

같은 프로세스에서 노드 객체에 바로: `marker_node.upsert(update)`, `marker_node.remove({"can_1"})`, `marker_node.markers()`.

## ROS 2 와 다른 점

- ROS 2에는 같은 노드가 없습니다. 표시(RViz Marker), 금지 구역·속도 구역(Nav2 costmap filter의 마스크 이미지 + `costmap_filter_info_server`), 웨이포인트(YAML)를 **다각형 데이터 하나**로 대신합니다. 마스크 이미지를 따로 그릴 필요가 없습니다.
- 래치 토픽 하나라서 네트워크·bag 녹화·웹 뷰어가 모두 같은 데이터를 봅니다.

## 주의 · 한계

- 이름은 마커·구역 사이에서도 겹치지 않게 쓰세요. `remove`는 같은 이름을 양쪽에서 지웁니다.
- 마커 `frame_id`는 그대로 저장·발행될 뿐 변환하지 않습니다. 도우미 함수는 점과 구역이 같은 좌표계라고 가정합니다.
- 서비스는 호출한 스레드에서, 만료 타이머는 노드 줄에서 돌며 내부 목록은 뮤텍스로 보호됩니다.
- `persistent=true`이면서 `lifetime > 0`인 항목은 만료로 지워질 때 파일에서도 지워집니다.

## 관련 문서

- [map_catalog](map_catalog.md) — 지도와 마커 파일 묶기, `role=start` 출발 마커
- [nav2](nav2/README.md) — costmap `keepout_filter` / `speed_filter`
- [collision_monitor](collision_monitor.md) — 로봇 주변 실시간 안전 영역 (지도 구역과 별개)

## 소스 위치

- [`engine/include/srf/nodes/map/map_marker.hpp`](../../../engine/include/srf/nodes/map/map_marker.hpp)
- [`engine/core/nodes/map/map_marker.cpp`](../../../engine/core/nodes/map/map_marker.cpp)
- 메시지: [`engine/include/srf/msgs.hpp`](../../../engine/include/srf/msgs.hpp) (`MapMarker`, `MapZone`, `MapMarkers`)
- 테스트: [`engine/tests/test_map_marker.cpp`](../../../engine/tests/test_map_marker.cpp)
