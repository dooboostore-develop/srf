# srf bag — 녹화 · 재생 · 분석

로봇에서 흐르는 토픽을 파일에 담고, 다시 틀고, 들여다봅니다. 파일은 공개 표준 **MCAP**이라 `mcap` CLI나 Foxglove 같은 도구로도 열립니다.

```bash
srf bag record -a -o run1.mcap --robot 192.168.0.10:9000   # 녹화 (Ctrl+C로 정지)
srf bag info run1.mcap                                      # 무엇이 담겼나
srf bag play run1.mcap --robot 127.0.0.1:9000 --rate 2      # 재생
```

로봇 코드는 바꿀 필요가 없습니다. 로봇 앱이 PeerNetwork로 대기(`--port 9000`)만 하면 됩니다.

> `srf` 의 다른 하위 명령(`topic`, `service`, `discover`)과 공통 옵션은 [srf-cli.md](srf-cli.md)에 있습니다.

```mermaid
flowchart LR
  R["로봇 SRF 앱"] -- "PeerNetwork" --> REC["srf bag record"]
  REC --> F[("run1.mcap<br/>(MCAP 표준)")]
  F --> INFO["srf bag info / report"]
  F --> EXP["srf bag export<br/>jsonl · csv · foxglove"]
  F --> PLAY["srf bag play"]
  PLAY -- "원래 시각 간격·QoS" --> R2["로봇 / 시뮬레이터 / 알고리즘"]
  EXP --> FG["Foxglove · pandas …"]
```

## `srf` 명령 설치

`srf`는 실행 파일 하나이고 `bag`, `topic`은 그 하위 명령입니다 (`ros2 bag`, `ros2 topic`과 같은 모양). srf를 빌드하면 함께 나옵니다.

```bash
cmake -S srf -B srf/build -DCMAKE_BUILD_TYPE=Release
cmake --build srf/build --target srf_cli -j          # → srf/build/tools/srf/srf
cmake --install srf/build --prefix ~/.local          # → ~/.local/bin/srf (PATH에 ~/.local/bin이 있으면 그냥 `srf`)
```

- PATH에 넣지 않았다면 전체 경로로 부릅니다: `./srf/build/tools/srf/srf bag info run1.mcap`
- srf-default-ws에서는 `./build.sh tools`가 빌드하고 경로를 알려 줍니다.
- 끄기: `-DSRF_BUILD_TOOLS=OFF` (명령만 빼고 라이브러리 `srf::bag`은 남음), `-DSRF_BUILD_BAG=OFF` (둘 다).

## 폴더

```
tools/srf/bag/
├── include/srf/bag/  src/   라이브러리 srf::bag — MCAP, Recorder, Player (앱이 링크해 프로세스 안에서 녹화·재생)
├── record.cpp play.cpp info.cpp export.cpp report.cpp summary.*   `srf bag` 하위 명령
└── tests/
```

## 명령

| 명령 | 하는 일 |
|---|---|
| `srf bag record -a -o FILE` | 로봇의 모든 토픽 녹화. 나중에 생긴 토픽도 1초마다 찾아 붙는다 |
| `srf bag record scan odom tf -o FILE` | 고른 토픽만 |
| `--duration SEC` | 정해진 시간만 녹화 |
| `srf bag play FILE` | 원래 시각 간격과 원래 QoS로 재생 (latched `map`·`tf_static`은 나중에 붙은 쪽도 받는다) |
| `--rate R`, `--loop`, `--topics a,b`, `--start-offset SEC` | 배속, 반복, 토픽 고르기, 앞부분 건너뛰기 |
| `--compress` | zstd 청크로 압축 (이 빌드에 libzstd가 있을 때) |
| `--max-size 500M`, `--max-duration 10m` | 파일 나누기: `run1_0.mcap`, `run1_1.mcap` … 새 파일 맨 앞에 최근 latched 메시지(`map`, `tf_static`)를 다시 써서 파일 하나만 재생해도 된다 |
| `srf bag play run1_*.mcap` | 나눠 녹화한 파일들을 한 시간축으로 이어서 재생 |
| `srf bag info FILE...` | 토픽·타입·개수·Hz·크기·끊긴 구간(중앙값의 3배 넘는 간격)·로그 수준별 개수 (나눈 파일은 latched가 파일마다 한 번씩 더 센다) |
| `srf bag export FILE... --format jsonl -o out.jsonl` | 한 줄에 메시지 하나 (JSON) |
| `srf bag export FILE... --format csv -o out/` | 토픽마다 CSV (중첩 필드 `a.b`, 짧은 숫자 배열 `a[0]`, 긴 배열은 `a.len`) |
| `srf bag export FILE... --format foxglove -o fg.mcap` | JSON 메시지로 된 MCAP — Foxglove에서 그래프 |
| `srf bag report FILE... -o report.html` | 요약 보고서 한 장: 토픽 표·초당 메시지 그래프·끊김·경고/오류 로그·odom 궤적 |

공통 옵션 `--robot HOST:PORT` (기본: 환경 변수 `SRF_ROBOT`, 없으면 `127.0.0.1:9000`, `auto` = 자동 발견), `--token TOKEN` (기본: `SRF_TOKEN`). 녹화 파일은 `-o` 대신 `--output` 으로도 줄 수 있습니다. `export`·`report` 도 `-o`/`--output` 둘 다 받습니다.

## ROS 2 에서 쓰기 — `srf_bag_to_ros2`

srf bag 은 MCAP 이지만 메시지가 SRF 인코딩이라 `ros2 bag play` 가 바로 읽지 못한다. ROS 환경에서 빌드하는 `bridges/ros2` 패키지의 `srf_bag_to_ros2` 가 두 가지를 해 준다.

```bash
# 1) 저장된 파일 → ROS 2 bag (rosbag2, mcap, cdr). 이후 ros2 bag play / info 를 그대로 쓴다
srf_bag_to_ros2 run1.mcap [run1_1.mcap ...] -o run1_ros2 [--topics imu,odom]
ros2 bag play run1_ros2

# 2) 변환 없이 ROS 2 토픽으로 바로 재생 (원래 시각 간격 ÷ rate, 파일은 읽으면서 낸다)
srf_bag_to_ros2 run1.mcap --play [--rate 2] [--loop] [--topics imu,odom]
```

- 브리지가 잇는 타입만 바꾼다: TFMessage · LaserScan · Odometry · Imu · JointState · OccupancyGrid · Twist · Path · PoseStamped · PoseWithCovarianceStamped · String · Bool. 나머지(Image · DiagnosticArray · Log · MapMarkers 등)는 건너뛰고 개수를 알린다.
- 토픽 이름은 `/` + SRF 토픽 이름 (네임스페이스 없음). `map` · `tf_static` 같은 latched 토픽은 `transient_local` 로 낸다.
- 시각은 파일의 기록 시각(log time)이다. 변환 폴더가 이미 있으면 rosbag2 가 거부한다 (덮어쓰지 않는다).
- 빌드: ROS 를 source 한 뒤 `cmake -S bridges/ros2 -B build && cmake --build build --target srf_bag_to_ros2` (`rosbag2_cpp` 가 있을 때만 만들어진다).
- 확인한 것: 8 s 녹화(5,482 메시지·49 토픽) → 5,401 메시지·35 토픽으로 변환, `ros2 bag info` 정상, 두 경로 모두 `/imu` 가 50.0 Hz (원본과 같음). 건너뛴 것은 Image 53 · DiagnosticArray 18 · Log 6 · MapMarkers 4.
- 반대 방향(ROS bag → srf bag)은 없다.

실시간으로 볼 때는 같은 도구의 `topic` 명령을 씁니다:

```bash
srf topic list            # 토픽과 타입
srf topic hz scan         # 주기
srf topic echo rosout     # 실시간 로그 (파일:줄까지)
```

## 녹화하는 두 가지 방법

| | 원격 (`srf bag record --robot`) | 로봇 프로세스 안 (`Recorder`) |
|---|---|---|
| 코드 수정 | 없음 | 한 줄 (또는 srf-default-ws의 `srf_default_ws_real --record PATH`) |
| 데이터 경로 | 로봇 → PeerNetwork(TCP) → PC에서 파일로 | 발행 → 탭 → 기록 스레드 → 로봇 디스크 |
| 로봇 부담 | 구독한 토픽의 네트워크 전송 | 메시지당 포인터 하나를 큐에 넣기 (~150 ns, 아래) |
| WiFi가 끊기면 | 그동안은 못 담는다 | 빠짐없이 담는다 |

### 앱 안에서 녹화

```cpp
#include "srf/bag/recorder.hpp"

srf::bag::RecorderOptions bag;
bag.path = "/data/run1.mcap";
bag.topics = {"scan", "odom", "tf", "rosout"};   // 비우면 전부

srf::App app(create_nodes, options, srf::extensions(std::make_unique<srf::bag::Recorder>(bag)));
```

```cmake
target_link_libraries(my_robot PRIVATE srf::core srf::bag)
```

- 노드보다 먼저 시작하므로 노드가 생성 중에 내는 `map`, `tf_static`, `robot_description`도 담깁니다.
- 발행한 스레드는 메시지 포인터(`shared_ptr<const T>`)를 큐에 넣기만 합니다. 복사·인코딩·파일 쓰기는 기록 스레드가 합니다.
- 기록 스레드가 밀리면 **로봇을 막지 않고** 버린 뒤 개수를 셉니다. 닫을 때 한 줄로 알립니다: `closed run1.mcap: 3060 messages, 1.3 MB, dropped 0, unsupported 360` (`unsupported` = 코덱이 없는 타입이라 못 담은 수).

### 앱 안에서 재생 — 알고리즘 재현·회귀 테스트

```cpp
#include "srf/bag/player.hpp"

srf::bag::PlayerOptions play;
play.path = "run1.mcap";
play.topics = {"scan", "odom", "tf"};
play.as_fast_as_possible = true;   // 시각 간격을 기다리지 않는다
play.drive_clock = true;           // Context가 SimulatedTimeSource면 now()·타이머가 기록된 시각을 따른다

auto player = std::make_unique<srf::bag::Player>(play);
auto* p = player.get();
srf::App app(make_slam_nodes, sim_time_options, srf::extensions(std::move(player)));
p->wait_finished();
```

노드 코드는 그대로이고, 실기 센서 대신 녹화 데이터를 받습니다. inline 실행기 + 시뮬레이션 시간이면 매번 같은 순서·같은 결과로 실제보다 빠르게 돕니다.

## 파일 형식

- MCAP. 레코드: Header, Schema, Channel, Message, Chunk(zstd, `--compress`일 때), DataEnd, Statistics(요약), Footer.
- 메시지 본문은 SRF 바이너리(`topic_codec`, 네트워크로 보내는 것과 같은 바이트)이고 `message_encoding = "srf"`, 스키마 이름은 SRF 타입 이름(`sensor_msgs/LaserScan` 등)입니다.
- 채널 메타데이터에 `srf.kind`, `srf.qos.depth`, `srf.qos.durability`를 남겨 재생할 때 원래 QoS로 발행합니다.
- 공식 MCAP 리더(Python `mcap`)로 압축 없는 파일, zstd 압축 파일, Foxglove용 export 파일의 요약·채널·메시지를 모두 읽을 수 있는 것을 확인했습니다. 녹화 중 꺼져 요약이 없는 파일도 읽은 데까지는 읽습니다.

## 내 메시지 타입도 녹화하기

녹화·재생·네트워크는 토픽 코덱 표에 있는 타입만 다룹니다 (내장: 센서·TF·odom·지도·경로·로그·파라미터 이벤트 등). 내 타입은 한 번 등록하면 됩니다:

```cpp
struct BatteryState { double voltage = 0; double percent = 0; };
SRF_MESSAGE_NAME(BatteryState, "my_robot/BatteryState")   // 전역 범위

srf::net::register_topic_type<BatteryState>(
    64,  // 전송 ID: 64~255 중 하나 (피어끼리 같아야 한다, 1~63은 SRF 예약)
    [](srf::net::RpcWriter& w, const BatteryState& m) { w.f64(m.voltage); w.f64(m.percent); },
    [](srf::net::RpcReader& r, BatteryState& m) { m.voltage = r.f64(); m.percent = r.f64(); return true; },
    [](std::string& json, const BatteryState& m) {   // 선택: srf bag export용
      json += "{\"voltage\":" + std::to_string(m.voltage) + ",\"percent\":" + std::to_string(m.percent) + "}";
    });
```

등록하지 않은 타입은 녹화되지 않고, 닫을 때 `unsupported` 개수로 알립니다.

## 비용

`srf_perf`의 `intra.publish_deliver_recording`: 녹화를 켜면 발행→전달이 메시지당 약 120~150 ns 늘고(맥, 같은 메시지 객체를 100만 번 발행하는 최악 조건), 초당 약 400만 개를 녹화하면서 버린 것은 0이었습니다. 로봇 토픽 주기(수십~수백 Hz)에서는 무시할 수준입니다.

## 주의 · 아직 없는 것

- 액션 이벤트 녹화 (액션마다 코덱이 달라 지금은 `unsupported`로 센다)
- 색인(Chunk Index/Message Index) — 큰 파일에서 특정 시점으로 바로 가는 재생
- 원격 녹화(`srf bag record --robot`)는 WiFi가 끊긴 동안은 못 담습니다 — 빠짐없이 담아야 하면 앱 안 `Recorder`를 씁니다.

## 관련 문서

- [srf 명령 전체](srf-cli.md)
- [피어 네트워크](../peer-network.md) — 원격 녹화가 붙는 방법
- [엔진 개념](../engine/README.md) — QoS(latched, KEEP_ALL), Extension
- [성능 측정](../benchmarks/README.md) — `intra.publish_deliver_recording`

## 소스 위치

- `tools/srf/bag/include/srf/bag/` — `mcap.hpp`, `recorder.hpp`, `player.hpp`
- `tools/srf/bag/src/` — 구현
- `tools/srf/bag/{record,play,info,export,report,summary}.cpp` — `srf bag` 하위 명령
- `tools/srf/bag/tests/test_bag.cpp`
