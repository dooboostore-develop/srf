# 도구 (tools)

로봇 코드를 한 줄도 바꾸지 않고, 밖에서 붙어 **보고 · 녹화하고 · 부르는** 명령줄 도구 모음입니다.

| 문서 | 한 줄 요약 |
|---|---|
| [srf-cli.md](srf-cli.md) | `srf` 명령 전체 — `topic list/hz/echo`, `service call`, `discover`, `bag …`, 공통 옵션 |
| [bag.md](bag.md) | `srf bag` 자세히 — MCAP 녹화·재생·내보내기·보고서, 앱 안에서 녹화(`srf::bag::Recorder`)·재생(`Player`) |

```mermaid
flowchart LR
  subgraph PC["내 PC / 노트북"]
    CLI["srf (명령 하나)<br/>topic · service · bag · discover"]
    FILE[("run1.mcap")]
  end
  subgraph ROBOT["로봇 (SRF 앱, --port 9000)"]
    NODES["노드들<br/>scan · odom · tf · rosout …"]
  end
  CLI <-- "PeerNetwork (TCP)" --> NODES
  CLI -- "bag record" --> FILE
  FILE -- "bag play" --> CLI
  ROBOT -. "UDP 알림 (discover)" .-> CLI
```

## 관련 문서

- [피어 네트워크](../peer-network.md) — `srf` 가 로봇에 붙는 방법 (TCP, 토큰, 자동 발견)
- [엔진 개념](../engine/README.md) — 토픽 · 서비스 · QoS
- [뷰어 (viz)](../viz/README.md) — 화면으로 보고 싶을 때

## 소스 위치

- `tools/srf/` — `srf` 실행 파일 (`main.cpp`, `common.*`, `topic/`, `service/`, `bag/`)
- `tools/srf/bag/` — 녹화·재생 라이브러리 `srf::bag`
