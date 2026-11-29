# map_io — 지도 파일(yaml + PGM) 읽기·쓰기 함수

> **한 줄 요약**: nav2 `map_server` 형식의 지도 파일(`map.yaml` + 8비트 `map.pgm`)을 `OccupancyGrid`로 읽고(`load_map`), 다시 파일로 씁니다(`save_map`). 노드가 아니라 **함수 두 개**입니다.

## 언제 쓰나

- [map_server](map_server.md)·[map_saver](map_saver.md)·[map_catalog](map_catalog.md)가 안에서 씁니다.
- 내 노드·도구·테스트에서 지도 파일을 직접 읽거나 쓰고 싶을 때.
- ROS 2(nav2)에서 만든 지도를 SRF로, SRF에서 만든 지도를 ROS 2로 옮길 때 — 형식이 같습니다.

## 동작 그림

```mermaid
flowchart LR
    Y["map.yaml<br/>image · resolution · origin<br/>negate · free/occupied_thresh"] --> L[load_map]
    P["map.pgm<br/>(P5, 8비트)"] --> L
    L --> G["nav_msgs/OccupancyGrid<br/>0 / 100 / -1"]
    G --> S[save_map]
    S --> Y2[경로.yaml]
    S --> P2[경로.pgm]
```

픽셀 ↔ 칸 값 변환:

```mermaid
flowchart TD
    PX["픽셀 p (0~255)"] --> O["점유도 = (255 − p)/255<br/>(negate=1이면 p/255)"]
    O --> C1{"> occupied_thresh?"}
    C1 -- 예 --> W["100 (벽)"]
    C1 -- 아니오 --> C2{"< free_thresh?"}
    C2 -- 예 --> F["0 (빈 곳)"]
    C2 -- 아니오 --> U["-1 (모름)"]
```

## 동작 원리

### `load_map(yaml_path, frame_id = "map", stamp = 0.0)`

1. yaml을 [`srf::yaml`](../README.md#srfutil-도우미)로 읽습니다. 필요한 키:
   - `image` (문자열, **yaml 파일 기준 상대 경로**) — 필수
   - `resolution` (> 0) — 필수
   - `origin: [x, y, yaw]` (숫자 3개) — 필수
   - `mode` — 없으면 `trinary`. `trinary`가 아니면 오류
   - `negate` (기본 0), `free_thresh` (기본 0.196), `occupied_thresh` (기본 0.65)
2. PGM은 **P5, 최댓값 255**만 읽습니다 (`#` 주석 허용).
3. PGM의 맨 윗줄이 지도의 가장 큰 y가 되도록 위아래를 뒤집어 넣습니다 (ROS 규약: 칸 인덱스 = `y * width + x`, 원점은 왼쪽 아래).
4. 각 픽셀을 위 그림대로 100 / 0 / −1로 바꿉니다.
5. `info.origin.orientation`에는 yaml의 yaw가 들어갑니다. `header.frame_id`, `header.stamp`, `info.map_load_time`은 인자 값입니다.

오류는 모두 `MapIoError`(파일 없음, 형식 틀림, 숫자 아님 …)로 던집니다.

### `save_map(grid, path_without_extension, free_thresh = 0.196, occupied_thresh = 0.65)`

1. 크기가 0이거나 `data` 길이가 `width × height`와 다르면 `MapIoError`.
2. 부모 폴더가 없으면 만듭니다.
3. `<경로>.pgm`: 칸 값 → 픽셀
   - −1 → 205 (회색, 모름)
   - `≥ occupied_thresh × 100` → 0 (검정, 벽)
   - `≤ free_thresh × 100` → 254 (흰색, 빈 곳)
   - 그 사이 → 205
4. `<경로>.yaml`: `image`(파일 이름만), `mode: trinary`, `resolution`, `origin: [x, y, yaw]`, `negate: 0`, `occupied_thresh`, `free_thresh`.
5. 쓴 yaml 경로를 돌려줍니다.

## 인터페이스

```cpp
namespace srf::nodes {
class MapIoError : public std::runtime_error;

msgs::OccupancyGrid load_map(const std::string& yaml_path, const std::string& frame_id = "map", double stamp = 0.0);
std::string save_map(const msgs::OccupancyGrid& grid, const std::string& path_without_extension,
                     double free_thresh = 0.196, double occupied_thresh = 0.65);
}
```

파일 형식 예:

```yaml
image: office.pgm
mode: trinary
resolution: 0.05
origin: [-10.0, -5.0, 0.0]
negate: 0
occupied_thresh: 0.65
free_thresh: 0.196
```

## 사용 예

```cpp
#include "srf/nodes/map/map_io.hpp"

try {
  srf::msgs::OccupancyGrid grid = srf::nodes::load_map("maps/office/map.yaml", "map", node.now());
  // ... 지도 고치기 ...
  const std::string written = srf::nodes::save_map(grid, "maps/office_edited/map");
} catch (const srf::nodes::MapIoError& error) {
  std::fprintf(stderr, "지도 오류: %s\n", error.what());
}
```

## ROS 2 와 다른 점

- `mode: trinary`만 지원합니다 (`scale`, `raw` 없음).
- PNG 등 다른 이미지 형식은 없고 8비트 P5 PGM만 읽고 씁니다.
- 지도 파일 형식 자체는 nav2와 같아 서로 그대로 읽힙니다.

## 주의 · 한계

- yaml 파서는 SRF의 YAML 부분집합입니다 (여러 줄 문자열, 앵커 등은 오류).
- `origin`의 yaw는 메시지에 담기지만, [cartographer](cartographer.md)의 격자 변환 등 SRF 안 소비자 일부는 회전을 무시합니다. 회전 없는 지도(yaw 0)를 쓰세요. (헤더 주석에는 "읽을 때 무시한다"고 적혀 있으나 실제 코드는 orientation에 yaw를 넣습니다.)
- 저장할 때 `free_thresh`와 `occupied_thresh` 사이의 확률은 모두 "모름"이 됩니다 — 원래 확률 값은 보존되지 않습니다.

## 관련 문서

- [map_server](map_server.md) · [map_saver](map_saver.md) · [map_catalog](map_catalog.md)

## 소스 위치

- [`engine/include/srf/nodes/map/map_io.hpp`](../../../engine/include/srf/nodes/map/map_io.hpp)
- [`engine/core/nodes/map/map_io.cpp`](../../../engine/core/nodes/map/map_io.cpp)
- 테스트: [`engine/tests/test_map_io.cpp`](../../../engine/tests/test_map_io.cpp)
