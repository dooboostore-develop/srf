# map_saver — `map` 토픽의 지도를 파일로 저장

> **한 줄 요약**: `map_saver/save_map` 서비스를 받으면 `map` 토픽(래치)의 지도를 한 장 받아 yaml + PGM 파일로 저장합니다. nav2 `map_saver_server`와 같은 역할입니다.

## 언제 쓰나

- [cartographer](cartographer.md)로 만든 지도를 파일로 남기고 싶을 때.
- 이름으로 지도를 관리하려면 [map_catalog](map_catalog.md)의 `save`를 쓰세요 — 안에서 이 서비스를 부르고 마커·자세 저장까지 같이 합니다.

## 동작 그림

```mermaid
sequenceDiagram
    participant U as 호출자
    participant S as map_saver
    participant T as map 토픽 (래치)
    participant F as 파일
    U->>S: save_map {map_topic, map_url, image_format, map_mode, thresh}
    alt pgm/trinary가 아님
        S-->>U: result=false
    end
    S->>T: 래치 구독 (임시)
    T-->>S: 마지막 지도
    alt save_map_timeout 안에 못 받음
        S-->>U: result=false
    else 받음
        S->>F: <경로>.pgm + <경로>.yaml (map_io::save_map)
        S-->>U: result=true
    end
```

## 동작 원리

1. **형식 검사**: `image_format`이 `pgm`, `map_mode`가 `trinary`가 아니면 바로 실패합니다.
2. **지도 받기**: `map_topic`(비면 `map`)을 **래치 QoS로 잠깐 구독**합니다. 래치 토픽이라 이미 발행된 마지막 지도가 바로 들어옵니다. `save_map_timeout`초 안에 안 오면 실패합니다.
3. **경로**: `map_url`(비면 `map`)에서 `.yaml` 확장자가 있으면 뗍니다. 절대 경로는 그대로, 상대 경로는 `maps_directory / url`.
4. **문턱값**: 요청의 `free_thresh`/`occupied_thresh`가 0보다 크면 그 값, 아니면 파라미터 기본값을 씁니다.
5. **쓰기**: [map_io](map_io.md)의 `save_map`으로 `<경로>.pgm`, `<경로>.yaml`을 씁니다 (폴더가 없으면 만듦).

## 인터페이스

### 토픽

| 방향 | 이름 | 타입 | QoS | 설명 |
|---|---|---|---|---|
| 입력 (요청 중에만) | 요청의 `map_topic` (기본 `map`) | `nav_msgs/OccupancyGrid` | `QOS_LATCHED` | 저장할 지도 |

### 서비스

| 이름 | 요청 → 응답 | 설명 |
|---|---|---|
| `<노드이름>/save_map` (기본 `map_saver/save_map`) | `nav2::SaveMapRequest` → `nav2::SaveMapResponse{result}` | 저장 |

`SaveMapRequest` 필드와 기본값: `map_topic="map"`, `map_url="map"`, `image_format="pgm"`, `map_mode="trinary"`, `free_thresh=0.0`, `occupied_thresh=0.0`(0이면 파라미터 기본값).

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `save_map_timeout` | double | `2.0` | > 0 | 지도를 기다리는 시간 (초) |
| `free_thresh_default` | double | `0.196` | 0 < x < 1 | |
| `occupied_thresh_default` | double | `0.65` | 0 < x < 1 | |
| `maps_directory` | string | `""` | | 상대 경로 기준 |

## 사용 예

```cpp
#include "srf/msgs/nav2_srv.hpp"
#include "srf/nodes/map/map_saver.hpp"

nodes.push_back(std::make_unique<srf::nodes::MapSaver>(
    context, "map_saver", std::map<std::string, srf::ParamValue>{{"maps_directory", std::string("maps")}}));

// 다른 노드에서
srf::msgs::nav2::SaveMapRequest request;
request.map_url = "office/map";   // → maps/office/map.yaml + map.pgm
const auto response = call_service<srf::msgs::nav2::SaveMapRequest, srf::msgs::nav2::SaveMapResponse>(
    "map_saver/save_map", request);
```

## ROS 2 와 다른 점

- `pgm` + `trinary`만 저장합니다 (`png`, `scale`, `raw` 없음).
- 명령줄 `map_saver_cli`는 없고 서비스(또는 C++ `saver.save(request)`)로만 저장합니다.
- 라이프사이클 노드가 아닙니다.

## 주의 · 한계

- 서비스 핸들러는 호출한 스레드에서 돌고, 지도가 올 때까지 최대 `save_map_timeout`초 **그 스레드를 막습니다**.
- 이 노드 자신의 콜백(같은 줄) 안에서 `save()`를 부르면, 지도 콜백이 같은 줄 뒤에서 기다려 timeout이 납니다. 다른 노드나 서비스로 부르세요.
- 저장할 때마다 임시 구독을 하나 만들고 취소합니다. 취소된 구독 손잡이가 노드 안에 남아 있어 저장을 아주 많이 하면 조금씩 쌓입니다.

## 관련 문서

- [map_io](map_io.md) · [map_server](map_server.md) · [map_catalog](map_catalog.md)

## 소스 위치

- [`engine/include/srf/nodes/map/map_saver.hpp`](../../../engine/include/srf/nodes/map/map_saver.hpp)
- [`engine/core/nodes/map/map_saver.cpp`](../../../engine/core/nodes/map/map_saver.cpp)
