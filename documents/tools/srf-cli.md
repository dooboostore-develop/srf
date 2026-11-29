# srf — 명령줄 도구

> **한 줄 요약**: 실행 파일 하나(`srf`)로 로봇의 토픽을 보고(`topic`), 서비스를 부르고(`service`), 녹화·재생하고(`bag`), 같은 네트워크의 로봇을 찾습니다(`discover`). `ros2 topic` / `ros2 bag` 과 같은 모양입니다.

## 언제 쓰나

- 로봇이 지금 무슨 토픽을 내는지, 몇 Hz 로 오는지 빠르게 볼 때
- SSH 없이 PC 에서 로봇 로그(`rosout`)를 실시간으로 볼 때
- LLM 프롬프트처럼 문자열 서비스를 터미널에서 불러 볼 때 (`srf service call prompt/submit "캔 넣어"`)
- 주행 데이터를 파일로 남기고 다시 틀 때 ([bag.md](bag.md))

**로봇 코드는 바꿀 필요가 없습니다.** 로봇 앱이 PeerNetwork 로 대기(`--port 9000` 같은 옵션)만 하면, `srf` 는 그 로봇에 피어로 붙습니다.

## 그림

```mermaid
sequenceDiagram
  participant U as 터미널
  participant S as srf (피어 "srf_topic")
  participant R as 로봇 SRF 앱
  U->>S: srf topic hz scan --robot 192.168.0.10:9000
  S->>R: TCP 연결 (+ --token 이 있으면 인증)
  S->>R: 원격 토픽 목록 요청
  R-->>S: scan → sensor_msgs/LaserScan …
  S->>R: scan 구독
  loop 매 메시지
    R-->>S: scan (SRF 바이너리)
  end
  S-->>U: scan: 10.00 Hz (min 98.1 ms, max 101.1 ms, n=10)
```

## 설치

`srf` 는 srf 를 빌드하면 함께 나옵니다 (CMake 대상 `srf_cli`, 실행 파일 이름 `srf`).

```bash
cmake -S srf -B srf/build -DCMAKE_BUILD_TYPE=Release
cmake --build srf/build --target srf_cli -j          # → srf/build/tools/srf/srf
cmake --install srf/build --prefix ~/.local          # → ~/.local/bin/srf
```

- 끄기: `-DSRF_BUILD_TOOLS=OFF` (명령만 빼고 라이브러리 `srf::bag` 은 남음).
- PATH 에 넣지 않았다면 전체 경로로 부릅니다: `./srf/build/tools/srf/srf topic list`

## 명령 한눈에

```text
srf topic list                       로봇의 토픽과 타입
srf topic hz TOPIC                   수신 주기 (1초마다)
srf topic echo TOPIC                 메시지 출력 (rosout 은 로그 형식)
srf service call NAME [TEXT]         String 요청·응답 서비스 호출
srf discover [--seconds N]           같은 네트워크의 SRF 앱 찾기
srf bag record [-a | TOPIC...] -o FILE   녹화      ┐
srf bag play FILE...                     재생      │  자세히: bag.md
srf bag info FILE...                     요약      │
srf bag export FILE... --format …        내보내기  │
srf bag report FILE... [-o report.html]  보고서    ┘
srf -h | --help                      사용법
```

### 공통 옵션

| 옵션 | 기본값 | 뜻 |
|---|---|---|
| `--robot HOST:PORT` | 환경 변수 `SRF_ROBOT`, 없으면 `127.0.0.1:9000` | 붙을 로봇. **`auto`** 를 주면 같은 네트워크에서 알림(UDP)을 보내는 SRF 앱을 2초 동안 찾아, **딱 하나**면 거기에 붙습니다 (여러 대면 목록을 보여 주고 끝남) |
| `--token TOKEN` | 환경 변수 `SRF_TOKEN` | 로봇이 토큰 인증을 걸었을 때 |
| `--timeout SEC` | 5 | 서비스(RPC) 응답을 기다리는 시간. LLM 처럼 느린 서비스는 늘립니다 |

```bash
export SRF_ROBOT=192.168.0.10:9000      # 매번 --robot 을 안 써도 된다
export SRF_TOKEN=...                    # 토큰은 셸 기록에 남지 않게 환경 변수로
srf topic list
```

## 사용법

### `srf topic list`

로봇이 아는 토픽과 타입을 이름 순으로 보여 줍니다. 원격으로 보낼 수 없는 타입(코덱이 없는 타입)은 `(원격 전송 미지원)` 이 붙습니다.

```text
$ srf topic list --robot 127.0.0.1:9310
cmd_vel                          geometry_msgs/Twist
diagnostics                      diagnostic_msgs/DiagnosticArray
imu                              sensor_msgs/Imu
joint_states                     sensor_msgs/JointState
map                              nav_msgs/OccupancyGrid
odom                             nav_msgs/Odometry
odometry/filtered                nav_msgs/Odometry
parameter_events                 rcl_interfaces/ParameterEvent
robot_description                std_msgs/String
rosout                           rcl_interfaces/Log
scan                             sensor_msgs/LaserScan
tf                               tf2_msgs/TFMessage
tf_static                        tf2_msgs/TFMessage
...
```

(시뮬레이터 데모 `srf_simulator --server 9310` 에 붙어 실제로 찍은 출력, 일부 줄임)

### `srf topic hz TOPIC`

1초마다 그 1초 동안 받은 메시지로 주기·최소/최대 간격·개수를 찍습니다. 2개 미만이면 `no messages`.

```text
$ srf topic hz scan
scan: 10.00 Hz  (min 98.1 ms, max 101.1 ms, n=10)
scan: 10.00 Hz  (min 99.6 ms, max 100.4 ms, n=10)
scan: 9.60 Hz  (min 97.4 ms, max 134.8 ms, n=10)
```

### `srf topic echo TOPIC`

| 타입 | 출력 |
|---|---|
| `rcl_interfaces/Log` (`rosout`) | `[시각] [수준] [노드]: 메시지  (파일:줄)` |
| `std_msgs/String` | 문자열 그대로 |
| 그 밖 | `#번호 타입 (바이트 수)` — 내용은 [TUI 뷰어](../viz/tui.md)의 토픽 탭이나 `srf bag export` 로 봅니다 |

```bash
srf topic echo rosout        # 로봇 로그를 실시간으로 (KEEP_ALL 로 구독해 빠짐없이)
srf topic echo slam_status   # String 토픽
```

Ctrl+C 로 끝냅니다.

### `srf service call NAME [TEXT]`

**요청·응답이 둘 다 `std_msgs/String`** 인 서비스를 부르고 응답을 그대로 찍습니다. `TEXT` 가 여러 단어면 띄어쓰기로 이어 붙입니다.

```bash
srf service call prompt/submit "캔 넣어" --timeout 60     # 느린 LLM 서비스
srf service call scheduler/list '{}'                        # JSON 문자열을 주고받는 서비스
```

- 서비스가 없으면 `srf: NAME 호출 실패: no peer serves 'NAME'` 을 찍고 종료 코드 1.
- 다른 타입의 서비스(예: `SetBool`)는 이 명령으로 부를 수 없습니다.

### `srf discover [--seconds N]`

같은 네트워크에서 UDP 알림(비콘)을 보내는 SRF 앱을 `N`초(기본 2) 동안 모읍니다.

```text
$ srf discover
name                         address                protocol  auth
srf_simulator                192.168.0.23:9310             4  -

붙기: srf topic list --robot <address>   (하나뿐이면 --robot auto)
```

`auth` 가 `token` 이면 `--token` 이 필요합니다. 못 찾으면 종료 코드 1.

### `srf bag …`

녹화 · 재생 · 요약 · 내보내기 · 보고서는 [bag.md](bag.md) 에 옵션과 함께 정리했습니다. 요약:

| 명령 | 옵션 |
|---|---|
| `bag record [-a \| TOPIC...] -o FILE` | `--duration 10m`, `--compress`, `--max-size 500M`, `--max-duration 10m` (`-o` 대신 `--output`) |
| `bag play FILE...` | `--rate R`, `--loop`, `--topics a,b`, `--start-offset SEC` |
| `bag info FILE...` | — |
| `bag export FILE... --format jsonl\|csv\|foxglove -o OUT` | `--topics a,b` |
| `bag report FILE...` | `-o report.html` (기본 `report.html`) |

시간은 `30`(초) · `90s` · `10m` · `1h`, 크기는 `1000` · `64K` · `500M` · `1G` 로 씁니다.

## 구조 · 동작 원리

- `srf` 는 안에서 `srf::App` 하나를 만들고 **PeerNetwork 클라이언트**로 로봇에 붙습니다 (`--robot` 이 `servers` 가 됨). 로봇 입장에서는 그냥 피어 하나(`srf_topic`, `srf_service`, …)가 늘어난 것입니다.
- 연결은 5초 기다립니다. 못 붙으면 `로봇 HOST:PORT에 연결하지 못했다` 를 찍고 종료 코드 1.
- `hz` / `echo` 는 원격 토픽 목록에서 타입을 찾고(최대 10번 다시 요청), 그 타입의 토픽 코덱으로 구독합니다. 코덱이 없는 타입은 받을 수 없습니다 — 내 타입을 등록하는 법은 [bag.md › 내 메시지 타입도 녹화하기](bag.md#내-메시지-타입도-녹화하기).
- 인자 해석: 값 없는 플래그는 `-a`, `--loop`, `--compress`, `-h`, `--help` 이고, 나머지 `--옵션` 은 뒤에 값을 받습니다.

| 종료 코드 | 뜻 |
|---|---|
| 0 | 성공 (`hz`·`echo`·`record` 는 Ctrl+C 로 끝낸 경우 포함) |
| 1 | 연결 실패, 토픽·서비스 없음, 예외 |
| 2 | 사용법 오류 (인자 부족, 모르는 명령) |

## 확장하기

하위 명령 하나 = 파일 하나입니다. 새 명령을 넣으려면:

1. `tools/srf/<그룹>/<명령>.cpp` 에 `int my_command(const Args& args)` 를 만들고 (공용 함수는 `common.hpp`: `robot_address`, `peer_options`, `wait_connected`, `remote_topics`, `resolve` …)
2. `common.hpp` 에 선언, `main.cpp` 의 분기와 `kUsage` 에 한 줄
3. `tools/srf/CMakeLists.txt` 의 `srf_cli` 소스 목록에 추가

## 주의 · 한계

- `topic pub` (터미널에서 발행) 명령은 아직 없습니다. 조작은 [웹 뷰어](../viz/web.md)의 Teleop 이나 [TUI](../viz/tui.md)의 주행 탭을 씁니다.
- `topic echo` 는 `rosout`·String 외 타입은 내용을 풀어 보여 주지 않습니다.
- `service call` 은 String ↔ String 서비스 전용입니다.
- 액션의 내부 이벤트 토픽(`…/_action/event`)은 목록에 나오지만 원격 전송 미지원입니다.

## 관련 문서

- [bag.md](bag.md) — 녹화·재생 자세히
- [피어 네트워크](../peer-network.md) — 연결·토큰·자동 발견
- [엔진 개념](../engine/README.md) — 토픽·서비스·QoS
- [뷰어 (viz)](../viz/README.md)

## 소스 위치

- `tools/srf/main.cpp` — 사용법(`kUsage`)과 분기
- `tools/srf/common.hpp`, `common.cpp` — `--robot`/`--token`/`--timeout`, 연결, 원격 토픽
- `tools/srf/topic/` — `list.cpp`, `hz.cpp`, `echo.cpp`, `discover.cpp`
- `tools/srf/service/call.cpp`
- `tools/srf/bag/` — `record/play/info/export/report.cpp` + 라이브러리 `srf::bag`
