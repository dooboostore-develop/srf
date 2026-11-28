# srf bag — 녹화 · 재생 · 분석

로봇에서 흐르는 토픽을 파일에 담고, 다시 틀고, 들여다봅니다. 파일은 공개 표준 **MCAP**이라 `mcap` CLI나 Foxglove 같은 도구로도 열립니다.

```bash
srf bag record -a -o run1.mcap --robot 192.168.0.10:9000   # 녹화 (Ctrl+C로 정지)
srf bag info run1.mcap                                      # 무엇이 담겼나
srf bag play run1.mcap --robot 127.0.0.1:9000 --rate 2      # 재생
```

로봇 코드는 바꿀 필요가 없습니다. 로봇 앱이 PeerNetwork로 대기(`--port 9000`)만 하면 됩니다.

## 명령

| 명령 | 하는 일 |
|---|---|
| `srf bag record -a -o FILE` | 로봇의 모든 토픽 녹화. 나중에 생긴 토픽도 1초마다 찾아 붙는다 |
| `srf bag record scan odom tf -o FILE` | 고른 토픽만 |
| `--duration SEC` | 정해진 시간만 녹화 |
| `srf bag play FILE` | 원래 시각 간격과 원래 QoS로 재생 (latched `map`·`tf_static`은 나중에 붙은 쪽도 받는다) |
| `--rate R`, `--loop`, `--topics a,b`, `--start-offset SEC` | 배속, 반복, 토픽 고르기, 앞부분 건너뛰기 |
| `srf bag info FILE` | 토픽·타입·개수·Hz·크기·끊긴 구간(중앙값의 3배 넘는 간격)·로그 수준별 개수 |

공통 옵션 `--robot HOST:PORT` (기본: 환경 변수 `SRF_ROBOT`, 없으면 `127.0.0.1:9000`).

실시간으로 볼 때는 같은 도구의 `topic` 명령을 씁니다:

```bash
srf topic list            # 토픽과 타입
srf topic hz scan         # 주기
srf topic echo rosout     # 실시간 로그 (파일:줄까지)
```

## 녹화하는 두 가지 방법

| | 원격 (`srf bag record --robot`) | 로봇 프로세스 안 (`Recorder`) |
|---|---|---|
| 코드 수정 | 없음 | 한 줄 (또는 앱 옵션 `--record PATH`) |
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

- MCAP (청크·압축 없음). 레코드: Header, Schema, Channel, Message, DataEnd, Statistics(요약), Footer.
- 메시지 본문은 SRF 바이너리(`topic_codec`, 네트워크로 보내는 것과 같은 바이트)이고 `message_encoding = "srf"`, 스키마 이름은 SRF 타입 이름(`sensor_msgs/LaserScan` 등)입니다.
- 채널 메타데이터에 `srf.kind`, `srf.qos.depth`, `srf.qos.durability`를 남겨 재생할 때 원래 QoS로 발행합니다.
- 공식 MCAP 리더(Python `mcap`)로 요약·채널·메시지를 모두 읽을 수 있는 것을 확인했습니다. 녹화 중 꺼져 요약이 없는 파일도 읽은 데까지는 읽습니다.

## 비용

`srf_perf`의 `intra.publish_deliver_recording`: 녹화를 켜면 발행→전달이 메시지당 약 120~150 ns 늘고(맥, 같은 메시지 객체를 100만 번 발행하는 최악 조건), 초당 약 400만 개를 녹화하면서 버린 것은 0이었습니다. 로봇 토픽 주기(수십~수백 Hz)에서는 무시할 수준입니다.

## 아직 없는 것

- 내보내기(`export --csv/--json/--foxglove`)와 요약 보고서
- 파일 나누기(`--max-size`, `--max-duration`으로 여러 파일), 압축
- 코드가 없는 사용자 메시지 타입 녹화 (코덱 등록 API가 필요)
