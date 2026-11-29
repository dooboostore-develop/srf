# map_server — 지도 파일을 `map` 토픽으로 띄우기

> **한 줄 요약**: yaml + PGM 지도 파일을 읽어 `map` 토픽(래치)으로 내고, 실행 중 `map_server/load_map`·`map_server/unload_map` 서비스로 바꾸거나 내립니다. nav2 `map_server`와 같은 역할입니다.

## 언제 쓰나

- 저장한 지도를 [cartographer](cartographer.md)(localization 모드)·nav2 costmap·뷰어에 주고 싶을 때.
- 실행 중 지도를 다른 것으로 바꾸고 싶을 때 — 단, 이름으로 지도를 관리하고 모드 전환·마커까지 같이 하려면 [map_catalog](map_catalog.md)가 이 서비스를 대신 불러 줍니다.

## 동작 그림

```mermaid
flowchart LR
    F["maps_directory/…/map.yaml + .pgm"] --> MS[map_server]
    CALL["map_server/load_map<br/>map_server/unload_map"] --> MS
    MS -- "map (래치)" --> C[cartographer]
    MS -- "map (래치)" --> N[costmap · 뷰어 · map_saver]
```

```mermaid
sequenceDiagram
    participant U as 호출자 (map_catalog 등)
    participant M as map_server
    participant T as map 토픽 (래치)
    U->>M: load_map {map_url: "office/map.yaml"}
    M->>M: 상대 경로면 maps_directory 기준으로
    alt 파일 없음
        M-->>U: RESULT_MAP_DOES_NOT_EXIST (1)
    else 형식 오류
        M-->>U: RESULT_INVALID_MAP_DATA (2)
    else 성공
        M->>T: OccupancyGrid 발행
        M-->>U: RESULT_SUCCESS (0)
    end
    U->>M: unload_map {}
    M->>T: 빈 지도 (0×0) 발행
```

## 동작 원리

1. **시작**: `yaml_filename`이 비어 있지 않으면 생성할 때 바로 읽어 발행합니다. 실패하면 error 로그만 남기고 노드는 그대로 뜹니다.
2. **경로**: 절대 경로는 그대로, 상대 경로는 `maps_directory / url`로 봅니다.
3. **읽기**: [map_io](map_io.md)의 `load_map(path, frame_id, now())`로 읽어 `topic_name` 토픽에 `QOS_LATCHED`로 냅니다. 래치라서 나중에 구독한 노드도 받습니다.
4. **결과 코드**: 파일 없음 → 1, `MapIoError` → 2, 그 밖의 예외 → 255, 성공 → 0.
5. **내리기**: `unload_map`은 크기 0×0인 빈 지도(해상도 0.05)를 같은 토픽에 냅니다. 구독자는 크기 0을 "지도 없음"으로 봅니다.

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 출력 | `topic_name` 값 (기본 `map`) | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` | 지도 |

### 서비스

| 이름 | 요청 → 응답 | 설명 |
|---|---|---|
| `<노드이름>/load_map` (기본 `map_server/load_map`) | `nav2::LoadMapRequest{map_url}` → `nav2::LoadMapResponse{result}` | 지도 읽어 발행 |
| `<노드이름>/unload_map` | `std_msgs/Empty` → `std_msgs/Empty` | 빈 지도 발행 |

`LoadMapResponse` 결과 값: `RESULT_SUCCESS=0`, `RESULT_MAP_DOES_NOT_EXIST=1`, `RESULT_INVALID_MAP_DATA=2`, `RESULT_INVALID_MAP_METADATA=3`(현재 쓰이지 않음), `RESULT_UNDEFINED_FAILURE=255`.

### 파라미터

| 이름 | 타입 | 기본값 | 설명 |
|---|---|---|---|
| `yaml_filename` | string | `""` | 시작할 때 띄울 지도 (생성 시에만) |
| `topic_name` | string | `"map"` | 발행 토픽 |
| `frame_id` | string | `"map"` | 지도 `header.frame_id` |
| `maps_directory` | string | `""` | 상대 경로의 기준 폴더 |

## 사용 예

```cpp
#include "srf/nodes/map/map_server.hpp"

nodes.push_back(std::make_unique<srf::nodes::MapServer>(
    context, "map_server",
    std::map<std::string, srf::ParamValue>{
        {"maps_directory", std::string("/home/robot/maps")},
        {"yaml_filename", std::string("office/map.yaml")},
    }));
```

다른 노드에서 지도 바꾸기:

```cpp
#include "srf/msgs/nav2_srv.hpp"

const auto response = call_service<srf::msgs::nav2::LoadMapRequest, srf::msgs::nav2::LoadMapResponse>(
    "map_server/load_map", srf::msgs::nav2::LoadMapRequest{"lab/map.yaml"});
if (response.result != srf::msgs::nav2::LoadMapResponse::RESULT_SUCCESS) { /* ... */ }
```

C++에서 바로 부를 수도 있습니다: `server.load("lab/map.yaml")`, `server.unload()`.

## ROS 2 와 다른 점

- 라이프사이클 노드가 아닙니다. 만들면 바로 동작합니다.
- `unload_map` 서비스가 따로 있습니다 (nav2에는 없음) — 빈 지도를 래치로 내서 구독자에게 "지도 없음"을 알립니다.
- `maps_directory`로 상대 경로 기준을 정할 수 있습니다.
- `map_metadata` 토픽은 없습니다.

## 주의 · 한계

- 서비스 이름은 노드 이름을 따릅니다 (`<노드이름>/load_map`). 노드 이름을 바꾸면 [map_catalog](map_catalog.md)의 `map_server` 파라미터도 같이 바꿔야 합니다.
- 지도 형식 제약(trinary, P5)은 [map_io](map_io.md)를 보세요.

## 관련 문서

- [map_io](map_io.md) · [map_saver](map_saver.md) · [map_catalog](map_catalog.md)
- [cartographer](cartographer.md)

## 소스 위치

- [`engine/include/srf/nodes/map/map_server.hpp`](../../../engine/include/srf/nodes/map/map_server.hpp)
- [`engine/core/nodes/map/map_server.cpp`](../../../engine/core/nodes/map/map_server.cpp)
- [`engine/include/srf/msgs/nav2_srv.hpp`](../../../engine/include/srf/msgs/nav2_srv.hpp)
