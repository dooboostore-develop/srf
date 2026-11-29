# 피어 통신 (PeerNetwork) — 로봇끼리, 프로세스끼리 말하는 법

> 한 줄 요약: **주소 하나만 적으면** 프로세스·기기·로봇끼리 토픽·서비스·액션·파라미터를 TCP 로 주고받는다.
> DDS 도, 설정 파일도, 미들웨어 설치도 없다. 받은 토픽은 다른 피어에게 중계되어 **로봇 무리 전체로 퍼지고**,
> 고리로 연결돼도 **메시지마다 한 번씩만** 도착한다.

```cpp
srf::net::PeerNetworkOptions network;
network.name = "robot1";
network.host = "0.0.0.0";              // 9000 에서 기다린다
network.port = 9000;
network.add_server("192.168.0.12", 9000);   // 그리고 이 로봇에 붙는다
srf::App app(create_nodes, network);    // 끝. 토픽·서비스·액션이 네트워크를 넘나든다
```

이 문서는 코드([`net_peer.cpp`](../engine/core/net/net_peer.cpp), [`net_protocol.hpp`](../engine/include/srf/net/net_protocol.hpp),
[`rpc.cpp`](../engine/core/net/rpc.cpp), [`topic_codec.hpp`](../engine/include/srf/net/topic_codec.hpp))를 그대로 따라 쓴다.
숫자(큐 크기, 시간 제한 …)는 모두 코드의 상수다.

**목차**

1. [전체 그림](#1-전체-그림)
2. [빠른 시작](#2-빠른-시작)
3. [연결의 일생 (라이프사이클)](#3-연결의-일생-라이프사이클)
4. [찾기 (디스커버리)](#4-찾기-디스커버리)
5. [보안](#5-보안)
6. [메시지 구성 (바이트 단위)](#6-메시지-구성-바이트-단위)
7. [무엇을 보내나 — 구독한 것만](#7-무엇을-보내나--구독한-것만)
8. [보내기 스케줄링 — 피어마다 두 줄의 큐](#8-보내기-스케줄링--피어마다-두-줄의-큐)
9. [로봇 무리 전체로 퍼지기 — 중계와 고리 막기](#9-로봇-무리-전체로-퍼지기--중계와-고리-막기)
10. [서비스 · 액션 · 파라미터 (RPC)](#10-서비스--액션--파라미터-rpc)
11. [메시지 종류별 처리 한눈에](#11-메시지-종류별-처리-한눈에)
12. [검증 — 무엇을 확인하고 버리나](#12-검증--무엇을-확인하고-버리나)
13. [스레드 구조와 종료 순서](#13-스레드-구조와-종료-순서)
14. [조절값 (PeerNetworkOptions)](#14-조절값-peernetworkoptions)
15. [진단과 문제 해결](#15-진단과-문제-해결)
16. [ROS 2 (DDS) 와 비교](#16-ros-2-dds-와-비교)
17. [한계](#17-한계)

---

## 1. 전체 그림

`Context` 하나에 `PeerNetwork` 하나. 같은 프로세스 안의 노드끼리는 네트워크를 전혀 거치지 않고(복사 없이 포인터로) 주고받고,
**다른 프로세스가 구독한 토픽만** TCP 로 나간다.

```mermaid
flowchart LR
  subgraph R1["로봇 1 (Raspberry Pi) — srf_app"]
    direction TB
    N1["노드들<br/>lidar · nav2 · coordinator"] <-->|"같은 프로세스: 복사 없음"| T1["TopicRegistry<br/>ServiceRegistry"]
    T1 <--> P1["PeerNetwork<br/>listen :9000"]
  end
  subgraph PC["PC — 웹 뷰어 · srf CLI · AI"]
    direction TB
    P2["PeerNetwork"] <--> T2["TopicRegistry"] <--> N2["viz web 게이트웨이<br/>srf topic echo"]
  end
  subgraph R2["로봇 2"]
    direction TB
    P3["PeerNetwork<br/>listen :9000"] <--> T3["TopicRegistry"] <--> N3["노드들"]
  end
  P2 <== "TCP (프레임)" ==> P1
  P3 <== "TCP (프레임)" ==> P1
  P1 -. "UDP 9099 비콘 (1초마다)" .-> PC
  P3 -. "UDP 9099 비콘" .-> PC
```

- **연결은 TCP**: 순서가 보장되고 잃지 않는다. 연결 하나 위에 토픽·서비스·액션·파라미터·제어 메시지가 모두 프레임으로 섞여 다닌다.
- **누가 서버인지는 중요하지 않다**: `host` 를 주면 기다리고, `servers` 를 주면 붙는다. 붙은 뒤에는 두 쪽이 **똑같은 피어**다
  (양쪽 다 발행·구독·서비스 제공을 한다).
- **둘 다 비우면** 네트워크 없이 프로세스 안에서만 돈다 (`local-only`).

## 2. 빠른 시작

### 로봇 (기다리는 쪽)

```cpp
srf::net::PeerNetworkOptions network;
network.name = "robot";
network.host = "0.0.0.0";   // 모든 인터페이스에서
network.port = 9000;
network.token = std::getenv("SRF_TOKEN") ? std::getenv("SRF_TOKEN") : "";   // 선택: 같은 토큰을 가진 피어만
srf::App app(create_nodes, network);
```

### PC (붙는 쪽)

```cpp
srf::net::PeerNetworkOptions network;
network.name = "pc";
network.add_server("192.168.0.12", 9000);         // 끊기면 1초마다 다시 붙는다
network.receive_remap["cmd_vel"] = "cmd_vel_teleop";   // 원격 cmd_vel 을 이쪽에서는 다른 이름으로
srf::App app(create_nodes, network);
```

### 명령줄로 바로 보기

```bash
srf discover                                 # 같은 네트워크의 SRF 앱 목록 (UDP 비콘)
srf topic list --robot auto                  # 하나뿐인 로봇에 자동으로 붙어 토픽 목록
srf topic echo scan --robot 192.168.0.12:9000
srf service call prompt/submit "캔 넣어" --robot 192.168.0.12:9000 --timeout 60
SRF_TOKEN=... srf topic hz odom --robot auto  # 토큰을 건 로봇
```

자세한 명령은 [`tools/srf-cli.md`](tools/srf-cli.md).

## 3. 연결의 일생 (라이프사이클)

```mermaid
stateDiagram-v2
  [*] --> 연결: connect() 성공 / accept()
  연결 --> hello교환: 양쪽이 바로 __hello 를 보낸다
  hello교환 --> 거절: 버전이 다름 · 토큰 설정이 한쪽만 · hello 전에 데이터
  hello교환 --> 인증: 토큰을 쓴다
  hello교환 --> ready: 토큰 없음
  인증 --> ready: HMAC 이 맞다
  인증 --> 거절: 토큰이 틀림
  ready --> ready: 토픽 · RPC · 액션 이벤트 · 구독/서비스 목록 갱신
  ready --> 끊김: 소켓 오류 · 상대 종료 · 보내기 실패
  거절 --> 끊김
  끊김 --> 정리: 읽기·쓰기 스레드 join (reaper)
  정리 --> [*]
  끊김 --> 연결: servers 에 있던 상대면 1초 뒤 다시 connect
```

### 핸드셰이크 (sequence)

```mermaid
sequenceDiagram
  participant A as 피어 A (붙는 쪽)
  participant B as 피어 B (기다리는 쪽)
  A->>B: TCP connect
  par 양쪽이 동시에
    A->>B: __hello  version=4, nonce=Na(128비트), auth=1, name=pc
    B->>A: __hello  version=4, nonce=Nb, auth=1, name=robot
  end
  Note over A,B: 버전이 다르면 바로 끊는다<br/>"상대 v3, 이쪽 v4 — 같은 srf 버전으로 빌드하라"
  A->>B: __auth  hex(HMAC-SHA256(token, Nb))
  B->>A: __auth  hex(HMAC-SHA256(token, Na))
  Note over A,B: 각자 자기 nonce 로 계산해 상수 시간 비교 → 맞으면 ready
  A->>B: __discover (내 토픽 목록: 이름 TAB 타입)
  A->>B: __subscribe (내가 구독한 토픽)
  A->>B: __services (내가 제공하는 서비스)
  B->>A: (같은 세 가지)
  B-->>A: 래치 토픽 재전송 (A 가 구독한 것 중 B 가 기억하는 마지막 값들)
  Note over A,B: 이제부터 구독한 토픽만 오간다
```

- **ready 전에는** `__hello` · `__auth` 말고는 아무것도 받지 않는다. 다른 프레임이 오면 "인증 전에 데이터를 보냈다"로 끊는다.
- **ready 가 되는 순간** 세 목록(토픽·구독·서비스)을 보내고, 이후에는 **바뀔 때마다** 다시 보낸다
  (새 구독이 생기면 `__subscribe`, 서비스가 생기거나 없어지면 `__services`).
- **재연결**: `servers` 에 적은 상대는 끊기면 1초마다 다시 붙는다. 붙으면 핸드셰이크부터 다시 — 래치 토픽(지도, 로봇 모델)도
  다시 받는다. 기다리는 쪽은 새 연결을 그냥 받는다.
- **끊김 처리**: 읽기 스레드가 실패를 보면 소켓을 `shutdown` 하고(쓰기 스레드를 깨움) 피어를 "은퇴" 목록에 넣는다.
  reaper 스레드가 두 스레드를 join 한 뒤 목록에서 지우고, 그때 fd 를 닫는다 (쓰는 중인 스레드가 재사용된 fd 번호에 쓰는 일이 없게).

## 4. 찾기 (디스커버리)

기다리는 앱(`host` 지정)은 **1초마다 UDP 9099** 로 비콘을 보낸다 — 브로드캐스트(255.255.255.255) 한 번, 같은 기계용 loopback 한 번.

```
srf-beacon
version=4
name=robot
port=9000
auth=1
```

```mermaid
flowchart LR
  R["로봇: announce_loop<br/>1초마다"] -- "UDP 브로드캐스트 :9099" --> L["srf discover / --robot auto<br/>1.5초 동안 듣기"]
  R -- "UDP 127.0.0.1:9099" --> L
  L --> D["이름+포트로 중복 합치기<br/>(loopback 보다 실제 주소를 남김)"]
  D --> C["TCP 로 붙기"]
```

- `srf discover` 는 1.5초 동안 비콘을 모아 이름·주소·포트·버전·토큰 필요 여부를 보여 준다.
- `--robot auto` 는 찾은 앱이 **하나뿐일 때** 그 주소로 붙는다.
- 끄려면 `announce = false`, 포트를 바꾸려면 `discovery_port`.
- **연결 뒤의 토픽 찾기**: 피어마다 `__discover`(토픽 이름 → 타입)를 받아 둔다. `srf topic list`·`srf bag record -a` 는
  `request_remote_topics()` 로 `__discover_request` 를 보내 최신 목록을 다시 받는다.

## 5. 보안

| 위협 | SRF 의 대응 |
|---|---|
| 아무나 붙어서 명령(`cmd_vel`)을 보낸다 | **토큰 (선택)**: 양쪽에 같은 `token`. HMAC-SHA256 챌린지-응답 |
| 엿들은 응답을 다시 써먹는다 (replay) | 연결마다 새 128비트 nonce (`random_hex(16)`) — 지난 응답은 다른 nonce 에 맞지 않는다 |
| 토큰 자체를 엿듣는다 | 토큰은 **절대 네트워크로 나가지 않는다** — HMAC 결과만 |
| 비교 시간으로 토큰을 알아낸다 (timing attack) | 상수 시간 비교 (`srf::hash::equal`) |
| 한쪽만 토큰을 설정해 조용히 인증 없이 붙는다 | 토큰 설정이 다르면 **거절** ("상대가 토큰을 요구한다" / "상대에 토큰이 설정되어 있지 않다") |
| 다른 버전이 프레임을 잘못 해석한다 | hello 에 프로토콜 버전, 다르면 분명한 메시지와 함께 끊음 |
| 거대한 길이로 메모리를 터뜨린다 | 프레임 길이 ≤ 4 MiB (`kMaxFrame`), 조각 모으기도 같은 상한 |
| 느린 상대가 발행자를 영원히 막는다 | 보내기 큐 상한(4096개·64 MiB) + 버릴 수 없는 프레임은 2초까지만 기다림 ([8장](#8-보내기-스케줄링--피어마다-두-줄의-큐)) |

```mermaid
sequenceDiagram
  participant A as A (token=T)
  participant B as B (token=T)
  B->>A: hello (nonce = Nb)
  A->>A: h = HMAC-SHA256(T, Nb)
  A->>B: __auth h   (T 는 보내지 않는다)
  B->>B: equal(h, HMAC-SHA256(T, Nb)) — 상수 시간
  B-->>A: (맞으면 ready, 틀리면 "토큰이 맞지 않는다" 로 끊음)
```

**하지 않는 것 — 정직하게**: 통신 내용은 **암호화하지 않는다 (TLS 아님)**. 토큰은 "우연히·함부로 붙는 것"을 막는 접근 제어다.
남이 볼 수 있는 망(공용 WiFi, 인터넷)에서는 WireGuard·Tailscale·SSH 터널 같은 암호화된 길 위에서 쓴다.

```bash
# 로봇과 PC 가 같은 토큰 (환경 변수로 — 코드·로그에 남기지 않는다)
export SRF_TOKEN=$(openssl rand -hex 16)
```

## 6. 메시지 구성 (바이트 단위)

모든 정수는 **리틀 엔디안**. TCP 위에는 **프레임**만 흐른다.

### 6.1 프레임

```
┌──────────────┬──────────┬──────────────┬───────────────┬──────────┬─────────────────────┐
│ u32 length   │ u8 type  │ u16 topic_len│ topic (UTF-8) │ u8 kind  │ payload             │
│ (뒤 전체 길이) │          │              │               │          │ (type 마다 다르다)   │
└──────────────┴──────────┴──────────────┴───────────────┴──────────┴─────────────────────┘
  length ≤ 4 MiB (kMaxFrame)          topic: 토픽 이름 · 서비스 이름 · 제어 이름 (__hello …)
```

| type | 이름 | 쓰는 곳 | payload |
|---:|---|---|---|
| 1 | `kFrameTopic` | 웹 게이트웨이 → 브라우저 | 메시지 |
| 2 | `kFramePublish` | 브라우저 → 웹 게이트웨이 (명령) | 메시지 |
| 3 | `kFramePeerTopic` | **피어 토픽** | 15바이트 헤더 + 메시지 ([6.2](#62-피어-토픽-헤더-15-바이트)) |
| 4 | `kFramePeerControl` | 피어 제어 | 글자 (줄 단위) ([6.4](#64-제어-메시지)) |
| 5 | `kFrameRpcRequest` | 서비스 요청 | RPC 봉투 ([6.5](#65-rpc-봉투)) |
| 6 | `kFrameRpcResponse` | 서비스 응답 | RPC 봉투 |
| 7 | `kFrameActionEvent` | 액션 피드백·결과 | 액션 이벤트 ([6.6](#66-액션-이벤트)) |
| 8 | `kFramePeerFragment` | 큰 프레임의 조각 | 조각 헤더 + 원래 payload 일부 ([6.7](#67-조각)) |

브라우저(WebSocket)는 같은 정의에서 `length` 만 뺀 body 를 쓴다 — 한 군데([`net_protocol.hpp`](../engine/include/srf/net/net_protocol.hpp))에서만
번호를 정해 겹치지 않게 한다.

### 6.2 피어 토픽 헤더 (15 바이트)

```
┌────────────┬───────────────┬────────────────────┬──────────┬──────────────────┐
│ u16 depth  │ u8 durability │ u64 origin         │ u32 seq  │ 메시지 (kind 코덱) │
│ 0=KEEP_ALL │ 1=latched     │ 처음 발행자 ID      │ 그 안 순번 │                  │
└────────────┴───────────────┴────────────────────┴──────────┴──────────────────┘
```

- **depth · durability = 발행자의 QoS 그대로**. 받는 쪽은 토픽 이름으로 QoS 를 추측하지 않고 이 값으로 다시 발행한다.
  보내기 큐도 이 depth 만큼만 같은 토픽을 쌓는다 ([8장](#8-보내기-스케줄링--피어마다-두-줄의-큐)).
- **origin · seq** = 처음 발행한 프로세스의 무작위 64비트 ID 와 그 프로세스 안의 순번. 중계해도 바뀌지 않는다 ([9장](#9-로봇-무리-전체로-퍼지기--중계와-고리-막기)).

### 6.3 kind — 메시지 타입 번호

| kind | 타입 | kind | 타입 |
|---:|---|---:|---|
| 1 | Twist | 11 | Log (rosout) |
| 2 | String | 12 | PoseStamped |
| 3 | TFMessage | 13 | PoseWithCovarianceStamped |
| 4 | LaserScan | 14 | Empty |
| 5 | Imu | 15 | Bool |
| 6 | Odometry | 16 | Rpc (RPC·액션 프레임) |
| 7 | JointState | 17 | Image |
| 8 | OccupancyGrid | 18 | ParameterEvent |
| 9 | Path | 19 | MapMarkers |
| 10 | DiagnosticArray | **64~255** | **사용자 타입** |

kind 1~63 은 SRF 예약. 내 메시지는 64~255 중 하나로 **한 번 등록**하면 네트워크·bag·웹이 모두 안다 (피어끼리 같은 번호여야 한다):

```cpp
struct BatteryState { double voltage = 0; double percent = 0; };
SRF_MESSAGE_NAME(BatteryState, "my_robot/BatteryState")
srf::net::register_topic_type<BatteryState>(
    64,
    [](srf::net::RpcWriter& w, const BatteryState& m) { w.f64(m.voltage); w.f64(m.percent); },
    [](srf::net::RpcReader& r, BatteryState& m) { m.voltage = r.f64(); m.percent = r.f64(); return true; });
```

코덱이 없는 타입은 **로컬에서는 그대로** 돌고, 원격이 그 토픽을 구독하면 한 번 경고한다 ("토픽 코덱이 없어 원격으로 보내지 않는다").

### 6.4 제어 메시지

`type=4`, `topic` 이 제어 이름, payload 는 `\n` 으로 나눈 글자.

| topic | 내용 | 언제 |
|---|---|---|
| `__hello` | `srf` / `version=` / `nonce=` / `auth=0\|1` / `name=` | 연결 직후 양쪽 |
| `__auth` | `hex(HMAC-SHA256(token, 상대 nonce))` | 토큰을 쓸 때 hello 뒤 |
| `__discover` | 줄마다 `토픽 TAB 타입이름` | ready 직후, 요청 받을 때 |
| `__discover_request` | (없음) | 최신 토픽 목록이 필요할 때 |
| `__subscribe` | 줄마다 구독한 토픽 (receive_remap 의 원래 이름 포함) | ready 직후, 구독이 바뀔 때마다 |
| `__services` | 줄마다 제공하는 서비스 이름 | ready 직후, 서비스가 바뀔 때마다 |

### 6.5 RPC 봉투

```
u32 request_id · u8 status (0 요청 · 1 성공 · 2 오류) · str request_type · str response_type ·
u32 payload_len · payload (요청/응답 메시지) · str error            (str = u32 길이 + 바이트)
```

### 6.6 액션 이벤트

```
str goal_id · u8 has_feedback · u8 has_result · u32 len · feedback · u32 len · result · u8 status
```
토픽 이름이 `<액션>/_action/event` 라서, 액션 이름으로 코덱(goal·feedback·result 인코더)을 찾는다.

### 6.7 조각

```
u32 id · u32 offset · u32 total · u8 원래 type · 원래 payload[offset, offset+64KiB)
```
`fragment_threshold` 를 넘는 프레임만. 받는 쪽은 순서대로(TCP) 이어 붙이고, offset 이 어긋나면 그 조각 묶음을 버린다.

## 7. 무엇을 보내나 — 구독한 것만

```mermaid
flowchart TD
  P["노드가 publish(topic, msg, qos)"] --> L["같은 프로세스 구독자에게 전달<br/>(복사 없음)"]
  P --> H["PeerNetwork 발행 훅"]
  H --> Q1{"이 토픽을 구독한 피어가 있나?<br/>(__subscribe 목록)"}
  Q1 -- "없다 · 래치도 아니다" --> X["끝 — 직렬화도 하지 않는다"]
  Q1 -- "있다 / 래치" --> Q2{"코덱이 있나? (kind)"}
  Q2 -- "없다" --> W["(원격이 구독했으면) 한 번 경고"]
  Q2 -- "있다" --> E["한 번만 인코딩 → shared_ptr 프레임"]
  E --> C["래치면 마지막 depth 개 기억<br/>(나중에 붙는 피어용)"]
  E --> S["구독한 피어마다 같은 프레임을 큐에<br/>(복사 없이 공유)"]
```

- **아무도 안 보면 공짜**: 구독한 피어가 없으면 인코딩조차 하지 않는다. 카메라를 켜 놔도 뷰어가 안 보면 네트워크는 0.
- **한 번 인코딩, 여러 피어**: 프레임은 `shared_ptr` 로 공유된다 — 피어가 열이어도 직렬화는 한 번.
- **아직 목록을 못 받은 피어**(`__discover` 전)에게는 일단 보낸다 — 붙자마자 오는 값을 놓치지 않게.
- **래치(TransientLocal)**: 지도·로봇 모델·`tf_static` 처럼 늦게 붙어도 받아야 하는 값. 발행자 depth 만큼 마지막 프레임을
  기억했다가, 피어가 그 토픽을 **새로 구독하는 순간** 다시 보낸다. `tf_static` 처럼 발행자마다 다른 메시지도 depth 안에서 모두 남는다.
- **receive_remap**: 원격 `cmd_vel` 을 이쪽에서는 `cmd_vel_teleop` 으로 받는다 (구독할 때는 원래 이름을 달라고 알린다).

## 8. 보내기 스케줄링 — 피어마다 두 줄의 큐

피어마다 **읽기 스레드 하나, 쓰기 스레드 하나**, 그리고 보내기 큐가 두 줄 있다.

```mermaid
flowchart LR
  subgraph 발행 스레드
    F["프레임"] --> D{"큐가 비었고<br/>≤ 64 KiB 이고<br/>직전 직접 쓰기 후 20 µs 지났나?"}
  end
  D -- "예 (빠른 길)" --> NB["논블로킹으로 바로 소켓에<br/>(쓰기 스레드를 깨우는 지연 없음)"]
  NB -- "소켓 버퍼가 차 다 못 씀" --> PEND["남은 바이트 = pending<br/>(가장 먼저 나간다)"]
  D -- "아니오" --> K{"KEEP_LAST 이고<br/>같은 토픽이 depth 개 대기 중?"}
  K -- "예" --> DROP["가장 오래된 것 버림"] --> PUSH
  K -- "아니오" --> PUSH{"크기 > fragment_threshold<br/>또는 같은 토픽이 bulk 에 있음?"}
  PUSH -- "작다" --> SMALL["작은 줄 (queue)"]
  PUSH -- "크다" --> BULK["큰 줄 (bulk)"]
  subgraph 쓰기 스레드 루프
    W1["1. pending"] --> W2["2. 작은 줄 전부 (최대 256개, sendmsg 한 번)"] --> W3["3. 큰 줄에서 64 KiB 조각 하나"]
  end
  SMALL --> W2
  BULK --> W3
  PEND --> W1
```

규칙을 하나씩:

| 규칙 | 왜 |
|---|---|
| **KEEP_LAST 토픽은 발행자 depth 만큼만 대기** — 넘으면 가장 오래된 것을 버린다 | 속도 명령(`QOS_COMMAND`, depth 1)은 **최신 하나만** 나간다. 느린 링크에서 옛 명령이 줄 서지 않는다 |
| **토픽마다 따로 센다** | 여러 발행자가 쓰는 `tf` 가 서로를 덮어쓰지 않는다 |
| **큐 전체 상한 4096 프레임 · 64 MiB** — 차면 버릴 수 있는 것(KEEP_LAST)부터, 큰 줄 먼저 버린다 | 상대가 느려도 메모리가 끝없이 늘지 않는다 |
| **버릴 수 없는 것(KEEP_ALL 토픽·RPC·제어)은 발행자를 최대 2초 기다리게** — 그래도 자리가 없으면 버리고 경고 | ROS 의 reliable KEEP_ALL 처럼 잃지 않으려 하되, 죽은 상대가 발행자를 영원히 막지는 않는다 |
| **작은 프레임은 모아서 `sendmsg` 한 번** (헤더만 모으고 payload 는 복사하지 않음) | 시스템 호출 수를 줄인다 |
| **빠른 길**: 큐가 비었으면 발행 스레드가 직접 논블로킹으로 쓴다. 단 직전 직접 쓰기 후 20 µs 안이면 큐로 (몰아 보내는 중) | 한 메시지 지연은 최소로, 몰아칠 때는 묶어서 |
| **큰 프레임 조각내기 (선택)**: `fragment_threshold` 초과는 64 KiB 조각으로, 루프마다 "작은 것 전부 → 조각 하나" | 1 MiB 카메라 이미지를 보내는 중에도 `cmd_vel` 은 조각 하나만큼만 기다린다 |
| 같은 토픽이 이미 큰 줄에 있으면 뒤에 선다 | 같은 토픽의 순서는 지킨다 |
| `TCP_NODELAY` · 보내기 시간 제한 1초 · `socket_send_buffer`(선택) | 작은 명령을 Nagle 이 붙잡지 않게. 커널 버퍼를 줄이면 큰 데이터 뒤에서 덜 기다린다 |

느린 링크 측정 (100 Mbps, 카메라 10 fps): 조각 + 작은 소켓 버퍼를 켜면 명령 왕복 **p99 87 ms → 30 ms** (대신 중앙값 0.15 → 19 ms).
그래서 기본은 꺼짐 — WiFi 로봇에서 켠다. [측정](benchmarks/README.md#느린-링크에서-큰-메시지와-명령).

## 9. 로봇 무리 전체로 퍼지기 — 중계와 고리 막기

받은 토픽은 로컬에 다시 발행되고, 그 발행이 **보낸 피어를 뺀 다른 피어들에게** 다시 나간다. 그래서 직접 붙지 않은 로봇에게도 닿는다.

```mermaid
flowchart LR
  subgraph 사슬
    A1((A)) -->|"발행"| B1((B)) -->|"중계"| C1((C))
  end
  subgraph 별
    H((허브)) --- X((로봇1))
    H --- Y((로봇2))
    H --- Z((로봇3))
  end
```

로봇1 이 발행하면 허브가 받아 로봇2·로봇3 에게 중계한다 (로봇1 에게는 되돌려 보내지 않는다).

### 고리에서는? — 한 번씩만

연결이 고리(A–B–C–A)를 이루면 같은 메시지가 두 길로 온다. 그대로 중계하면 **끝없이 돈다**. 그래서 프레임마다
**처음 발행자 ID(`origin`, 프로세스마다 무작위 64비트)와 순번(`seq`)** 을 싣고:

```mermaid
sequenceDiagram
  participant A
  participant B
  participant C
  A->>B: m (origin=A, seq=7)
  A->>C: m (origin=A, seq=7)
  Note over B: 처음 본다 → 로컬 발행 → C 로 중계
  Note over C: 처음 본다 → 로컬 발행 → B 로 중계
  B->>C: m (origin=A, seq=7)  ← 원래 ID·순번 그대로
  C->>B: m (origin=A, seq=7)
  Note over B,C: 이미 본 (A, 7) → 버림 (duplicates_dropped += 1)
  Note over A: 혹시 A 로 돌아와도 origin == 나 → 버림
```

- 피어마다 origin 별로 **최근 4096 개의 순번**을 기억한다 (`kSeenPerOrigin`). 그보다 늦게 돌아오는 중복은 없다고 본다.
- `PeerNetwork::duplicates_dropped()` 로 버린 수를 볼 수 있다. 고리가 없으면 0, 있으면 늘지만 **끝없이 늘지는 않는다**.
- 시험: [`net_peer_relay_chain_and_ring_deliver_once`](../engine/tests/test_net.cpp) — 사슬·고리에서 메시지 3개가 각 프로세스에
  정확히 3개씩, 고리에서 버린 사본 6개, 그 뒤로 늘지 않음.
- 같은 토픽만 보낸 피어에게 되돌려 보내지 않는다 — 그 메시지로 생긴 **응답·상태는 보낸 피어에게도** 간다
  (예: 원격 명령을 받고 낸 `status` 토픽).

> 중계되는 것은 **토픽**이다. 서비스·액션은 **직접 붙은 피어까지(한 홉)** — [10장](#10-서비스--액션--파라미터-rpc).

## 10. 서비스 · 액션 · 파라미터 (RPC)

서비스를 부르는 코드는 로컬이든 원격이든 같다: `context.services().call<Req, Res>(name, request)`.

```mermaid
sequenceDiagram
  participant N as 노드 (PC)
  participant PA as PeerNetwork (PC)
  participant PB as PeerNetwork (로봇)
  participant S as 서비스 서버 (로봇)
  N->>PA: call("map_catalog/save_map", req)
  Note over PA: 로컬에 서버가 없다 → 원격으로
  Note over PA: __services 광고에서 이 이름을 가진 피어를 고른다<br/>(아직 광고를 못 받은 피어가 있으면 그쪽에도)
  PA->>PB: RpcRequest (request_id=42, 타입 이름, payload)
  PB->>PB: RPC 워커 큐 (최대 256, 넘치면 오래된 요청 버림)
  PB->>S: 타입 확인 → 로컬 호출
  S-->>PB: 응답
  PB-->>PA: RpcResponse (request_id=42, status=ok)
  PA-->>N: 응답 (rpc_timeout_sec 기본 5초 안에)
```

- **타입 안전**: 요청·응답 타입 이름을 같이 보내고, 받는 쪽은 자기 서비스의 타입과 다르면 `service request type mismatch` 로 오류를 돌려준다.
  등록되지 않은 응답 타입이면 `service response type is not registered`.
- **시간 제한**: `rpc_timeout_sec` (기본 5초). LLM 처럼 느린 서비스는 늘린다 (`srf service call … --timeout 60`).
  늦게 온 응답은 조용히 버린다.
- **액션**: `ActionServer`·`ActionClient` API 그대로. 네트워크에서는 `<액션>/send_goal`·`<액션>/cancel_goal` **서비스** +
  `<액션>/_action/event` **이벤트 프레임**(피드백·결과)으로 간다. 액션 이름마다 코덱(goal·feedback·result)이 등록돼 있어야 원격으로 간다.
- **파라미터**: `<노드>/get_parameters`·`set_parameters` 같은 표준 파라미터 서비스가 같은 길로 간다 (웹 뷰어의 파라미터 패널).
- **한 홉**: 피어는 **자기 프로세스의 서비스만** 광고하고, 원격에서 온 요청은 로컬 서버가 없으면 무시한다. 액션 이벤트도
  네트워크에서 받은 것은 다시 내보내지 않는다. 서비스를 쓰려면 그 서버를 가진 프로세스에 직접 붙는다.

## 11. 메시지 종류별 처리 한눈에

| 종류 | 누구에게 | 큐 | 잃을 수 있나 | 중계 | 늦게 붙으면 |
|---|---|---|---|---|---|
| 토픽 KEEP_LAST (센서·명령) | 구독한 피어 | 토픽마다 depth 개, 넘치면 오래된 것 버림 | 예 (최신이 이김) | 예 (origin·seq 로 한 번씩) | 못 받음 |
| 토픽 KEEP_ALL | 구독한 피어 | 버리지 않음, 큐가 차면 발행자 최대 2초 대기 | 상대가 2초 넘게 막히면 | 예 | 못 받음 |
| 토픽 래치 (지도·모델·tf_static) | 구독한 피어 | KEEP_LAST 와 같음 | 예 | 예 | **다시 보냄** (depth 개) |
| 서비스 요청·응답 | 서비스를 광고한 피어 | 버리지 않음 (2초 대기) | 시간 제한(5초) | 아니오 (한 홉) | — |
| 액션 goal·cancel | 서비스처럼 | | | 아니오 | — |
| 액션 피드백·결과 | 연결된 모든 피어 | 버리지 않음 | | 아니오 | — |
| 제어 (`__hello` …) | 그 피어 | 버리지 않음 | | 아니오 | 재연결 때 다시 |
| 큰 프레임 (`> fragment_threshold`) | | 큰 줄, 64 KiB 조각 | KEEP_LAST 면 큰 것부터 버림 | 예 | |

## 12. 검증 — 무엇을 확인하고 버리나

| 확인 | 실패하면 |
|---|---|
| 프로토콜 버전 (hello) | 끊음 + "상대 vX, 이쪽 vY — 같은 srf 버전으로 빌드하라" |
| hello·auth 전에 다른 프레임 | 끊음 ("인증 전에 데이터를 보냈다" / "프로토콜 버전을 알리지 않았다") |
| 토큰 설정이 양쪽 같은가, HMAC 이 맞는가 | 끊음 |
| 프레임 길이 ≤ 4 MiB, 토픽 길이가 프레임 안에 들어가나 | 그 연결을 끊음 (읽기 실패) |
| 피어 토픽 헤더 15바이트 이상 | 프레임 버림 |
| 이미 본 (origin, seq) · 내 origin | 프레임 버림 (`duplicates_dropped`) |
| kind 에 코덱이 있나, 디코드 성공 | 프레임 버림 |
| 토픽 타입이 로컬과 같은가 | 처음 쓴 타입으로 고정 — 다르면 예외 (로컬 규칙과 같음) |
| 서비스 요청·응답 타입 | 오류 응답 |
| 조각 순서 (offset) · 총 길이 ≤ 4 MiB | 그 조각 묶음 버림 |

## 13. 스레드 구조와 종료 순서

```mermaid
flowchart TB
  subgraph PeerNetwork
    ACC["accept 스레드<br/>(host 를 줬을 때, poll 200 ms)"]
    CON["connect 스레드<br/>(servers 하나당 하나, 끊기면 1초 뒤 재연결)"]
    ANN["announce 스레드<br/>(UDP 비콘 1초)"]
    RPC["RPC 워커<br/>(받은 서비스 요청을 차례로 실행)"]
    REAP["reaper<br/>(끊긴 피어의 스레드 join)"]
    subgraph 피어마다
      RD["읽기 스레드<br/>프레임 읽기 → on_frame"]
      WR["쓰기 스레드<br/>pending → 작은 줄 → 조각 하나"]
    end
  end
  HOOK["발행 훅 (발행한 스레드에서)<br/>인코딩 · 큐에 넣기 · 빠른 길 직접 쓰기"] --> WR
```

- 받은 토픽은 **읽기 스레드에서** 로컬로 다시 발행된다 (구독 콜백은 노드의 실행 줄로 간다 — [엔진 개념](engine/README.md)).
- **종료 순서** (`shutdown`): 발행·구독·서비스 훅 해제 → 기다리던 RPC 를 "PeerNetwork 종료" 로 깨움 → RPC 워커 → accept·announce 스레드 →
  리슨 소켓 닫기 → 모든 피어 `close` → connect 스레드 → 모든 스레드가 끝날 때까지 기다림 → 피어 은퇴·join.

## 14. 조절값 (PeerNetworkOptions)

| 이름 | 기본 | 뜻 |
|---|---|---|
| `name` | `"srf"` | 비콘·hello 에 실리는 이름 (`srf discover` 에 보인다) |
| `host` | `""` | 기다릴 주소. 비우면 들어오는 연결을 받지 않는다 (`"0.0.0.0"` = 모든 인터페이스) |
| `port` | `0` | 기다릴 포트. 0 이면 임시 포트 (`port()` 로 확인) |
| `servers` | `[]` | 붙을 상대 `"host:port"` (`add_server(host, port)`) |
| `receive_remap` | `{}` | 원격 토픽 이름 → 로컬 이름 |
| `rpc_timeout_sec` | `5.0` | 원격 서비스 응답을 기다리는 시간 |
| `token` | `""` | 접근 토큰. 양쪽이 같아야 붙는다 |
| `fragment_threshold` | `0` (끔) | 이보다 큰 프레임은 64 KiB 조각으로 (예: `128 * 1024`) |
| `socket_send_buffer` | `0` (OS 기본) | 커널 송신 버퍼 (예: `128 * 1024`, 조각과 같이 켠다) |
| `announce` | `true` | 1초마다 UDP 비콘 |
| `discovery_port` | `9099` | 비콘 포트 |

## 15. 진단과 문제 해결

| 증상 | 확인 |
|---|---|
| 로봇이 안 보인다 | `srf discover` — 비콘이 오나? 다른 서브넷이면 브로드캐스트가 안 넘어간다 → 주소를 직접 `--robot host:port` |
| "프로토콜 버전이 다르다" | 양쪽을 같은 srf 커밋으로 빌드 |
| "상대가 토큰을 요구한다" / "토큰이 맞지 않는다" | `SRF_TOKEN` 을 양쪽 같게 |
| 토픽이 안 온다 | `srf topic list --robot …` 에 있나? 내 프로세스가 **구독**했나? 사용자 타입이면 양쪽에 `register_topic_type` (같은 kind)? 로그의 "토픽 코덱이 없어" 경고 |
| 서비스 timeout | 서버를 가진 프로세스에 **직접** 붙었나 (한 홉)? 느린 서비스면 `rpc_timeout_sec` / `--timeout` |
| 명령이 늦다 (카메라와 같이) | WiFi 면 `fragment_threshold` + `socket_send_buffer` 를 같이 켠다 |
| "보내기 큐가 가득 차 KEEP_ALL 프레임을 버린다" | 상대가 2초 넘게 못 받는다 — 링크·상대 CPU 확인 |
| 고리 구성에서 트래픽이 많다 | 정상: 같은 메시지가 여러 길로 와서 버려진다 (`duplicates_dropped`). 줄이려면 별 구성으로 |
| 무엇이 오가는지 보고 싶다 | `SRF_PEER_DEBUG=1` (구독 목록 로그), `srf topic hz/echo`, `srf bag record -a` |

## 16. ROS 2 (DDS) 와 비교

| | SRF PeerNetwork | ROS 2 (DDS) |
|---|---|---|
| 설정 | 주소 하나 (`host` / `servers`) | DDS 벤더·도메인 ID·QoS XML·멀티캐스트 망 설정 |
| 찾기 | UDP 비콘 + 직접 주소 | SPDP/SEDP 멀티캐스트 (망에 따라 막힘) |
| 전송 | TCP 하나에 모든 것 | UDP(RTPS) + 재전송, 토픽마다 엔드포인트 |
| 구독 안 하면 | 직렬화도 안 함 | 발행자 쪽 직렬화는 함 |
| QoS 전달 | 프레임마다 depth·latch | 엔드포인트 매칭 (맞지 않으면 조용히 안 옴) |
| 여러 기기로 퍼짐 | 중계 + (origin, seq) 로 한 번씩 | 모든 참가자가 서로 직접 (N² 연결) |
| 버전 불일치 | 연결 직후 분명한 오류 | 조용히 안 맞음 |
| 접근 제어 | 토큰 (HMAC 챌린지) | SROS2 (인증서·권한 XML) |
| 암호화 | 없음 (VPN 위에서) | SROS2 로 가능 |

같은 기계·같은 컨테이너에서 잰 프로세스 사이 왕복(64 B)은 **SRF 54 µs vs ROS 2 245 µs**, 손실 없는 처리량(1 KiB)은
**0.97 M msg/s vs 0.002 M msg/s** ([전체 표와 측정 방법](benchmarks/README.md)).

## 17. 한계

- **암호화 없음** — 토큰은 접근 제어일 뿐. 공용망에서는 VPN·SSH 터널 위에서.
- **메시지 하나 ≤ 4 MiB** (`kMaxFrame`, 조각도 같은 상한). 더 큰 데이터(포인트클라우드 원본 등)는 나눠 보낸다.
- **IPv4 로 기다린다** (리슨 소켓 AF_INET). 붙는 쪽은 `getaddrinfo` 로 IPv6 주소에도 붙을 수 있다.
- **비콘은 브로드캐스트** — 같은 서브넷에서만 보인다. 다른 망은 주소를 직접.
- **서비스·액션은 한 홉** — 중계되지 않는다.
- **중복 판정 창 4096** — 한 origin 이 순번 4096 개를 지나는 동안 돌아오지 않은 아주 늦은 사본은 다시 받을 수 있다 (현실의 고리 지연에서는 생기지 않는다).

---

관련 문서: [엔진 개념 (토픽·QoS·실행 모델)](engine/README.md) · [srf 명령](tools/srf-cli.md) · [녹화·재생](tools/bag.md) ·
[웹 뷰어 (브라우저 프레임)](viz/web.md) · [ROS 2 브리지](bridges/ros2.md) · [성능](benchmarks/README.md)

소스: [`engine/include/srf/net/`](../engine/include/srf/net/) · [`engine/core/net/`](../engine/core/net/) · 시험 [`engine/tests/test_net.cpp`](../engine/tests/test_net.cpp)
