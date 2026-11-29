# SRF — Simple Robot Framework

**로봇 소프트웨어를 단순하게, 빠르게, 누구나 바로 만질 수 있게 — 그리고 모든 숫자는 투명하게.**

SRF는 C++20으로 만든 로봇 프레임워크입니다. 노드, 토픽, 타이머, 서비스, 액션, 파라미터, 좌표 변환(TF)이라는
몇 안 되는 개념만으로 로봇 하나를 조립하고, 같은 코드를 시뮬레이터와 실기에서 그대로 돌립니다.
코어는 C++ 표준 라이브러리만 씁니다.

![시뮬레이터(왼쪽, 진실)와 뷰어(오른쪽, 로봇이 내보낸 토픽)](documents/images/vnc.png)

> **문서 → [`documents/`](documents/README.md)** — 엔진 개념 · [피어 통신](documents/peer-network.md) · 노드별 사용법 · 도구 · 시뮬레이터 · 뷰어 · 브리지 · 성능이 그림과 함께 한곳에 있습니다.

## 철학

### 1. 단순하게 (Simple)
- **개념은 적게.** Node · Topic · Timer · Service · Action · Parameter · TF. 이것으로 충분하지 않을 때만 늘립니다.
- **설정 파일 대신 코드.** 노드 조립, 파라미터 기본값, 플러그인 등록이 모두 C++ 코드에 있습니다. 컴파일러가 먼저 검사합니다.
- **의존성 없이.** 코어(`engine/`)는 표준 라이브러리 + pthread만 씁니다. 화면(Qt)과 웹은 필요할 때만 붙입니다.
- **하나의 방법.** 같은 일을 하는 길을 여러 개 두지 않습니다. 안 쓰는 코드는 지웁니다.

### 2. 빠르게 (Fast)
- **복사하지 않습니다.** 같은 프로세스 안에서 발행은 `shared_ptr<const T>` 하나를 구독자들이 나눠 씁니다.
- **스레드를 늘리지 않습니다.** 공용 워커 풀 하나만 있고, 노드나 구독마다 스레드를 만들지 않습니다.
- **필요할 때만 직렬화합니다.** 다른 프로세스가 구독한 토픽만 인코딩하고, 프레임 하나를 여러 피어가 같이 씁니다.
- **측정한 것만 최적화합니다.** 모든 성능 주장에는 같이 들어 있는 벤치마크(`engine/benchmarks/`)가 있습니다.

### 3. 접근하기 쉽게 (Approachable)
- **CMake 한 번이면 빌드 끝.** 시뮬레이터와 Qt 뷰어·웹 뷰어가 기본으로 들어 있어, 로봇이 없어도 바로 움직여 볼 수 있습니다.
- **노드 하나 = 클래스 하나.** `Node`를 상속하고 생성자에서 구독·타이머를 만들면 끝입니다.
- **락을 몰라도 됩니다.** 한 노드의 콜백은 서로 동시에 돌지 않으므로, 노드 멤버를 그냥 쓰면 됩니다.
- **결정적인 테스트.** inline 실행기와 시뮬레이션 시간으로, 같은 입력이면 늘 같은 결과가 나옵니다.

### 4. 투명하게 (Transparent)
- **숫자는 재현 가능하게.** 성능 주장마다 비교 코드와 결과가 이 저장소에 있고, 명령 하나(`./benchmarks/compare.sh`)로 다시 잴 수 있습니다.
- **같은 조건에서만 비교합니다.** 같은 기계·같은 컨테이너·같은 시나리오 이름. SRF가 지는 항목도 표에서 빼지 않습니다.
- **숨은 동작이 없습니다.** 숨은 스레드, 숨은 복사, 숨은 설정 파일이 없습니다. 코드에 보이는 대로 돕니다.

## 빠른 시작

필요한 것: CMake 3.25+, C++20 컴파일러(GCC 12+ / Clang 15+). 화면을 보려면 Qt6 Widgets.

```bash
git clone git@github.com:dooboostore-develop/srf.git
cd srf
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j
ctest --test-dir build --output-on-failure

./build/simulator/srf_simulator          # 시뮬레이터 + 뷰어 두 창
```

- 왼쪽 창은 시뮬레이션 내부의 **진실**, 오른쪽 창은 로봇이 토픽으로 내보낸 **추정**입니다. 둘의 차이로 오도메트리·필터가 얼마나 벗어나는지 바로 보입니다.
- Qt가 없으면 코어·시뮬레이터 물리·웹 뷰어·테스트만 빌드됩니다.
- 명령줄 도구 `srf`(`srf bag`, `srf topic`)도 같이 빌드됩니다: `./build/tools/srf/srf`. PATH에 넣으려면 `cmake --install build --prefix ~/.local` → `~/.local/bin/srf`.

| 입력 | 동작 |
|---|---|
| `W/A/S/D` 또는 방향키 | 조종 (시뮬레이터 창은 로봇 직접, 뷰어 창은 `cmd_vel` 발행) |
| `Q` / `Z` | 조종 속도 ×1.25 / ÷1.25 |
| `F` / `L` | 로봇 추적 / 라이다 표시 |
| 드래그 · 휠 | 회전 · 이동 · 줌 |

### 웹 뷰어

```bash
./build/simulator/srf_simulator --server 9000 &   # 시뮬레이터가 9000에서 피어 연결을 받는다
./build/viz/web/srf_viz_web --robot 127.0.0.1:9000 --port 8080
# 브라우저: http://localhost:8080/
```

![웹 뷰어: 지도/스캔/플러그인 패널](documents/images/web.png)

### 터미널 뷰어 (SSH에서도)

```bash
./build/viz/tui/srf_viz_tui --robot 127.0.0.1:9000      # 1~9 탭 · 화살표/마우스 · q 종료
```

탭은 전부 플러그인입니다: `topics`(토픽 목록 → 고른 토픽의 주기·크기·내용), `teleop`(w/a/s/d 주행), `log`(rosout, d/i/w/e로 거르기). [FTXUI](https://github.com/ArthurSonzogni/FTXUI)로 그리고, 설치된 FTXUI 6+가 없으면 빌드할 때 받아 옵니다. 플러그인 만들기는 [`documents/viz/tui.md`](documents/viz/tui.md).

## 첫 노드

```cpp
#include <atomic>
#include <chrono>
#include <csignal>
#include <thread>

#include "srf/app.hpp"

class Talker : public srf::Node {
 public:
  explicit Talker(srf::Context& context) : Node(context, "talker") {
    rate_ = declare_parameter<double>("rate", 10.0, [](double hz) { return hz > 0.0; });
    chatter_ = create_publisher<srf::msgs::String>("chatter");
    timer_ = create_timer(1.0 / rate_.value(), [this] {
      chatter_.publish(srf::msgs::String{"hello " + std::to_string(count_++)});  // count_에 락 불필요
    });
  }

 private:
  srf::Parameter<double> rate_;
  srf::Publisher<srf::msgs::String> chatter_;
  srf::Timer timer_;
  int count_ = 0;
};

std::atomic<bool> running{true};

int main() {
  std::signal(SIGINT, [](int) { running = false; });
  srf::App app([](srf::Context& context) {
    std::vector<std::unique_ptr<srf::Node>> nodes;
    nodes.push_back(std::make_unique<Talker>(context));
    return nodes;
  });
  while (running) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
}  // app이 소멸하며 타이머·구독·네트워크를 정리한다
```

### 구독 · 서비스 · TF

```cpp
subscribe<srf::msgs::LaserScan>("scan", [this](const auto& scan) { on_scan(scan); }, srf::QOS_SENSOR_DATA);

create_service<srf::msgs::SetBoolRequest, srf::msgs::SetBoolResponse>(
    "enable", [](const auto& request) { return srf::msgs::SetBoolResponse{request.data, "ok"}; });

srf::Buffer buffer;
srf::TransformListener listener(buffer, *this);
const auto map_to_scan = buffer.lookup_transform("map", "base_scan");
```

## 로그 · 녹화 · 실시간 보기

```cpp
logger().info("goal reached x=%.2f", x);
logger().warn_throttle(1.0, "battery low: %.1fV", v);   // 같은 자리에서 1초에 한 번만
logger().info_once("controller ready");                 // 처음 한 번만
```

로그는 콘솔(별도 스레드가 출력해 제어 루프를 막지 않음)과 `rosout` 토픽으로 함께 나가고, 파일:줄이 같이 기록됩니다. 토픽이므로 녹화되고 원격에서도 보입니다. 노드 밖(실행기·타이머·네트워크·TF)의 메시지는 `srf::system_log(level, "srf.net", ...)`로 같은 형식을 씁니다.

```bash
srf topic echo rosout --robot 192.168.0.10:9000          # 실시간 로그
srf topic hz scan     --robot 192.168.0.10:9000          # 주기
srf bag record -a -o run1.mcap --robot 192.168.0.10:9000 # 녹화 (MCAP)
srf bag info run1.mcap                                   # 분석
srf bag play run1.mcap --robot 127.0.0.1:9000            # 재생
srf bag export run1.mcap --format csv -o out/            # 내보내기 (jsonl / csv / foxglove)
srf bag report run1.mcap -o report.html                  # 요약 보고서
```

자세한 것은 [`documents/tools/bag.md`](documents/tools/bag.md).

## 실행 모델

```
노드 A 줄: [a1, a2, a3] ─┐
노드 B 줄: [b1]         ─┼─▶ Executor 공용 큐 ─▶ 워커 스레드 N개
노드 C 줄: [c1, c2]     ─┘
```

- 스레드는 `Executor` 워커 풀 하나뿐입니다 (`Context::Options::executor_threads`, 0이면 inline).
- 노드마다 **직렬 줄(`Strand`)** 이 하나 있습니다. 스레드가 아니라 큐 하나와 플래그 하나입니다. 한 노드의 작업은 공용 큐에 한 번에 하나만 올라가므로:
  - 한 노드 안의 구독·타이머 콜백은 **동시에 돌지 않습니다** → 노드 멤버에 락이 필요 없습니다.
  - 다른 노드끼리는 같은 풀에서 **병렬로** 돕니다.
  - 기다리는 작업은 줄 안에 있고 워커 스레드를 차지하지 않습니다.
- 병렬이 필요한 콜백만 `CallbackGroup::Reentrant`로 줄을 건너뜁니다. `TransformListener`가 그렇게 합니다 (콜백 안의 `lookup_transform(timeout)`이 자기 TF 갱신을 기다리지 않도록).
- inline 모드: 콜백 안에서 자기 노드로 발행하면 재진입하지 않고, 지금 콜백이 끝난 뒤 이어서 돕니다.
- 서비스 핸들러와 액션 실행은 줄 밖(호출한 스레드 / 액션 워커)에서 돕니다. 이들과 콜백이 같은 멤버를 만지면 락이 필요합니다.

## 토픽과 QoS

| 프로필 | 기록 | 쓰임 |
|---|---|---|
| `QOS_DEFAULT` | 최근 10개 | 일반 토픽 |
| `QOS_SENSOR_DATA` | 최근 5개 | 센서. 느린 구독자는 오래된 값을 건너뜀 |
| `QOS_COMMAND` | 최근 1개 | 속도 명령처럼 최신만 의미 있는 값 |
| `QOS_LATCHED` | 마지막 1개 기억 | 지도·로봇 모델처럼 나중에 구독해도 받아야 하는 값 |
| `QOS_TF` / `QOS_TF_STATIC` | 100 / 100 기억 | 좌표 변환 |
| `QOS_PARAMETER_EVENTS` | 최근 1000개 | 파라미터 변경 이벤트 |
| `QOS_KEEP_ALL` | 버리지 않음 | 잃으면 안 되는 이벤트 (액션 상태·결과) |

- 토픽 타입은 처음 쓴 타입으로 고정됩니다. 다른 타입으로 발행·구독하면 예외가 납니다.
- 자주 발행하는 토픽은 `create_publisher<T>(topic, qos)` 손잡이를 쓰면 발행마다 이름 조회가 없습니다.

## 여러 프로세스 · 여러 기기 (PeerNetwork)

`host`(내가 열 주소)와 `servers`(붙을 상대)만 주면 프로세스끼리 토픽·서비스·액션·파라미터를 TCP로 주고받습니다. 둘 다 비우면 네트워크 없이 local-only로 돕니다.

```cpp
srf::net::PeerNetworkOptions network;
network.name = "robot";
network.host = "0.0.0.0";            // 9100에서 대기
network.port = 9100;
network.add_server("192.168.0.12", 9100);
network.receive_remap["cmd_vel"] = "cmd_vel_teleop";   // 원격 cmd_vel을 다른 이름으로 받기

srf::App app(create_nodes, network);
```

- **상대가 구독한 토픽만** 보냅니다. 아무도 안 보면 직렬화도 하지 않습니다.
- **QoS가 같이 갑니다.** 프레임마다 발행자의 기록 깊이와 latch 여부(3바이트)를 실어, 받는 쪽이 그대로 다시 발행합니다.
- **보내기 큐는 토픽마다 발행자 깊이만큼만** 둡니다. 명령은 최신 하나만 나가고, 여러 발행자가 쓰는 `tf`는 서로 덮어쓰지 않습니다.
- latch 토픽은 깊이만큼 기억했다가 **나중에 붙은 피어에게 다시 보냅니다** (여러 발행자의 고정 변환 전부).
- 서비스는 로컬에 없으면 원격 피어로 넘기고 `request_id`로 응답을 맞춥니다 (기본 5초 timeout). 액션과 파라미터 서비스도 같은 연결을 씁니다.
- **버전 확인**: 연결하자마자 프로토콜 버전을 주고받고, 다르면 "상대 v1, 이쪽 v2 — 같은 srf 버전으로 빌드하라"처럼 분명하게 끊습니다 (조용히 잘못 해석하지 않음).
- **토큰 인증 (선택)**: `network.token = "..."`을 양쪽에 같이 주면 같은 토큰을 가진 피어만 붙습니다. 비우면(기본) 인증 없이 붙습니다. HMAC-SHA256 챌린지-응답(연결마다 새 nonce, 상수 시간 비교)이라 토큰 자체는 네트워크로 나가지 않습니다. **통신 내용은 암호화하지 않습니다** (TLS 아님) — 우연히·함부로 붙는 것을 막는 접근 제어입니다.
- **로봇 무리 전체로 퍼진다**: 받은 토픽은 보낸 피어를 뺀 다른 피어에게 중계됩니다 (사슬·별 구성). 고리(A–B–C–A)로 붙어도 프레임마다 처음 발행자 ID·순번을 실어 **메시지마다 한 번씩만** 도착합니다. 서비스·액션은 직접 붙은 피어까지(한 홉).
- **자동 발견**: 대기 중인 앱은 UDP 9099로 1초마다 이름·포트를 알립니다 (`announce = false`로 끔). `srf discover`로 목록을 보고 `--robot auto`로 하나뿐인 로봇에 붙습니다.
- **큰 메시지와 명령**: WiFi처럼 느린 링크에서 카메라를 보내며 명령의 최악 지연을 줄이려면 두 조절값을 같이 켭니다: `fragment_threshold = 128 * 1024`(큰 프레임을 64 KiB 조각으로 나눠 작은 프레임과 번갈아 보냄) + `socket_send_buffer = 128 * 1024`(커널 송신 버퍼를 줄임). 100 Mbps 링크·카메라 10 fps에서 명령 왕복 p99가 87 ms → 30 ms가 되는 대신 중앙값은 0.15 ms → 19 ms가 됩니다. 조각만 켜면 이득 없이 큰 메시지 왕복만 느려져서(리눅스 1 MiB 1.7 → 2.5 ms) **기본값은 둘 다 꺼짐**입니다 ([측정](documents/benchmarks/README.md#느린-링크에서-큰-메시지와-명령)).
- 내 메시지 타입을 네트워크로 보내고 녹화하려면 `srf::net::register_topic_type<T>(kind, encode, decode)`로 한 번 등록합니다 ([예](documents/tools/bag.md#내-메시지-타입도-녹화하기)).

**어떻게 찾고, 붙고, 검증하고, 보내고, 퍼지는지** — 바이트 단위 메시지 구성과 그림까지: [**피어 통신 문서**](documents/peer-network.md).

## 지도 마커 · 구역 (map_marker)

ROS 2에서는 RViz Marker(그리기만)·Nav2 costmap filter(keepout·speed 마스크 이미지)·collision_monitor(다각형)·waypoint(YAML)로 흩어진 "지도 위 어디에 무엇이 있나"를 **노드 하나, 메시지 하나**(`srf_msgs/MapMarkers`)로 모읍니다.

- **마커**: 이름 붙은 3D 자세 + 크기 (작업 위치, 바구니 앞, 접근 자세, 검출한 물품 …)
- **구역**: `polygon`(다각형 기둥, 높이를 안 주면 2D) · `box`(3D 상자, 방향 포함) · `sphere`
- **정보는 자유롭게**: `properties` 키-값 (예: `speed_limit=0.15`, `category=can`, `capacity=5`). 엔진이 아는 것은 구역 kind `keepout`(costmap `keepout_filter`가 막는다)과 `speed`(`speed_filter`가 `speed_limit`을 내고 controller가 따른다)
- **토픽으로 전달**: `map_markers` (래치 — 늦게 붙어도 지금 목록을 받는다, 네트워크·bag·웹 모두)
- **읽기·추가·수정·삭제**: 토픽(읽기)과 `map_marker/upsert`(추가·수정, 같은 이름이면 수정)·`remove`·`set`·`clear` 서비스 — 실행 중 아무 노드나. `lifetime`(초)이 지나면 사라지고, `persistent=false`는 저장하지 않는다 (검출 결과 같은 일시 마커)
- **지도와 묶인다**: `maps/<지도>/markers.yaml` — `map_catalog`가 지도를 불러오면 마커도 불러오고, 지도를 저장하면 같이 저장하고, 내리거나 지우면 비운다. 지도를 불러온 뒤 고치면 **바로 그 지도 폴더에 자동 저장** (`autosave`, 기본 켜짐)
- **웹 Viz** "지도 마커 · 구역" 패널: 지도를 클릭해 마커 찍기, 다각형·상자·구 구역 그리기, 정보 편집·삭제·지도에 저장. 2D·3D 화면에 같이 그리고, Displays에서 **Map markers / Map zones 레이어를 따로 켜고 끈다** (플러그인 오버레이는 `host.addOverlay({key, label, ...})`로 Displays 칸이 자동으로 생긴다)

![지도 마커·구역 (웹 Viz)](documents/images/map_markers.png)

```yaml
# maps/<지도>/markers.yaml (손으로 써도 된다)
markers:
  - name: bin_can
    kind: drop
    position: [7.6, 2.9, 0.1]
    yaw: 0
    properties: {category: can, capacity: 5}
zones:
  - name: walkway
    kind: keepout
    polygon: [[0, 7.2], [24, 7.2], [24, 8.2], [0, 8.2]]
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

```cpp
// 작업 로직에서: 이름으로 위치 찾기, 어느 구역인지
#include "srf/nodes/map/map_marker.hpp"
const auto* bin = srf::nodes::find_marker(markers, "bin_can");
auto zones = srf::nodes::zones_at(markers, x, y);             // 지금 위치를 덮는 구역들
bool inside = srf::nodes::zone_contains(zone, x, y, z);       // 3D 판정 (z 없으면 바닥 투영)
```

## 들어 있는 것

| 디렉터리 | 내용 | 문서 |
|---|---|---|
| `engine/` | 코어 `srf_core`: Node/Context, 토픽+QoS, 실행기, 타이머, 파라미터, 서비스, 액션, TF, URDF, 메시지, PeerNetwork, 기본 노드 | [엔진 개념](documents/engine/README.md) · [피어 통신](documents/peer-network.md) |
| `engine/.../nodes/` | 오도메트리, EKF, 로봇 상태 발행, 속도 다중화·스무딩, 충돌 감시, SLAM | [기본 노드](documents/engine/nodes/README.md) |
| `engine/.../nodes/map/` | 지도: 서버·저장·카탈로그·파일(map_io), **지도 마커·구역(map_marker)** | [map_catalog](documents/engine/nodes/map_catalog.md) · [map_marker](documents/engine/nodes/map_marker.md) |
| `engine/.../nodes/explore/` | 탐사: 프론티어를 따라 다니며 SLAM 지도 만들기 (`explore` 액션) | [frontier_explorer](documents/engine/nodes/frontier_explorer.md) |
| `engine/.../nodes/scheduler/` | 스케줄: crontab 처럼 정해진 시각에 액션으로 일 보내기, `schedule.yaml` · 회차 로그로 영속 | [scheduler](documents/engine/nodes/scheduler.md) |
| `engine/.../nodes/nav2/` | 내비게이션: costmap, 전역 계획기(Navfn, Theta*, Smac 2D/Hybrid), 지역 제어기(Pure Pursuit, DWB, MPPI, Rotation Shim), 행동 트리 내비게이터 | [내비게이션](documents/engine/nodes/nav2/README.md) |
| `engine/.../control/` | 하드웨어 제어: 컨트롤러 매니저, 관절 상태 발행, 궤적·순방향·차동 구동 컨트롤러 | [하드웨어 제어](documents/engine/control/README.md) |
| `engine/.../nodes/moveit/` | 팔 동작 계획: 기구학, 데카르트/관절 공간 계획기, 실행 | [팔 계획](documents/engine/nodes/moveit/README.md) |
| `simulator/` | 시뮬레이터 코어(월드, 로봇, 러너, 불변 스냅샷)와 Qt 진실 화면, 데모 앱 | [시뮬레이터](documents/simulator/README.md) |
| `viz/qt/` | Qt 뷰어: TF, URDF 메시, 지도/costmap, 스캔, 경로, 로그, 플러그인 패널, 원격 모드 | [Qt 뷰어](documents/viz/qt.md) |
| `viz/web/` | 브라우저 뷰어: HTTP + WebSocket 게이트웨이(Qt 없음), JS 플러그인 패널, JSON RPC | [웹 뷰어](documents/viz/web.md) |
| `viz/tui/` | 터미널 뷰어 (FTXUI, SSH에서도): 토픽·주행·로그 탭, C++ 플러그인 | [터미널 뷰어](documents/viz/tui.md) |
| `tools/srf/` | `srf` 명령(`srf bag`, `srf topic`)과 녹화·재생 라이브러리 `srf::bag`(`tools/srf/bag/`: MCAP, Recorder, Player) | [srf 명령](documents/tools/srf-cli.md) · [녹화·재생](documents/tools/bag.md) |
| `bridges/ros2/` | ROS 2 브리지 (선택, ROS 환경에서만 빌드): 앱 안에서 `srf::Extension`로, 또는 독립 프로세스로 SRF ↔ ROS 2 토픽을 잇는다 | [ROS 2 브리지](documents/bridges/ros2.md) |

### 확장 (Extension) — 브리지, 녹화

`srf::App`에 확장 목록을 넘기면 노드보다 먼저 `start`, 노드를 만든 뒤 `ready`, 종료할 때 노드보다 먼저 `shutdown`합니다. 엔진은 `srf::Extension` 인터페이스만 알고, 외부 라이브러리는 구현에만 들어갑니다.

```cpp
srf::App app(create_nodes, options,
             srf::extensions(std::make_unique<srf::ros2::Ros2Bridge>(),      // ROS 2와 잇기
                             std::make_unique<srf::bag::Recorder>(bag)));    // 녹화
```

- ROS 2 브리지: [`documents/bridges/ros2.md`](documents/bridges/ros2.md)
- 녹화·재생(bag): [`documents/tools/bag.md`](documents/tools/bag.md)

### 확장하기

알고리즘은 **가상 베이스 클래스 + 파생 클래스 + 이름→팩토리 등록**으로 붙입니다. 플러그인은 부모 `Node&`를 받아 파라미터·토픽·TF만 쓰고, 서버 내부에는 의존하지 않습니다.

| 영역 | 베이스 | 기본 구현 |
|---|---|---|
| 지역 제어기 | `NavControllerPlugin` | Pure Pursuit, DWB, MPPI, Rotation Shim |
| 전역 계획기 | `NavPlannerPlugin` | Navfn, Theta*, Smac 2D, Smac Hybrid |
| 하드웨어 | `Control` | (프로젝트가 구현) |
| 컨트롤러 | `Controller` | 관절 상태, 궤적, 순방향, 차동 구동 |
| 팔 기구학 / 계획 / 실행 | `MoveItKinematicsPlugin` / `MoveItPlannerPlugin` / `MoveItControllerManagerPlugin` | ArmChain / Cartesian·JointSpace / Simple |

Qt 뷰어 패널은 `VizPluginRegistry`, 웹 패널은 `VizWebPluginRegistry` + `www/plugins/*.js`로 붙입니다.

## 성능

같은 기계·같은 컨테이너에서 ROS 2(Lyrical, rclcpp + Fast DDS)와 같은 시나리오로 잰 결과입니다 (p50).

| | SRF | ROS 2 | |
|---|---:|---:|---:|
| 프로세스 안 발행→전달 | 129 ns | 1,673 ns | **13× 빠름** |
| 프로세스 안 처리량 (워커 4) | 4.4 M msg/s | 0.26 M msg/s | **17× 빠름** |
| 1 MiB 이미지 → 구독자 10개 | 1.3 us | 8.2 us | **6.6× 빠름** (복사 없음) |
| 프로세스 사이 왕복 64 B | 54 us | 245 us | **4.5× 빠름** |
| 프로세스 사이 손실 없는 처리량 1 KiB | 0.97 M msg/s | 0.002 M msg/s | **460× 빠름** |
| 서비스 호출 왕복 | 70 us | 154 us | **2.2× 빠름** |
| 100 Hz 타이머 주기 오차 | 166 us | 742 us | **4.5× 정확** |

전체 표, 측정 방법, 읽을 때 주의할 점(Docker on macOS 수치, ROS 2 기본 설정 등)은 [`documents/benchmarks/README.md`](documents/benchmarks/README.md)에 있습니다. 직접 다시 재려면:

```bash
./benchmarks/compare.sh          # SRF vs ROS 2 (ros:lyrical 컨테이너)
./build/engine/srf_perf          # SRF만
```

## 테스트

```bash
ctest --test-dir build --output-on-failure
cmake -S . -B build-tsan -DSRF_SANITIZE=thread && cmake --build build-tsan --target srf_core_tests   # 경합 검사 (address,undefined도 가능)
SRF_STRESS=1 SRF_TEST_FILTER=concurrency ./build/engine/srf_core_tests   # 동시성 스트레스 (TSan 빌드 권장)
```

테스트 프레임워크 없이 `engine/tests/test_framework.hpp` 하나로 돕니다. GitHub Actions(`.github/workflows/ci.yml`)가 Linux·macOS 빌드와 테스트, TSan/ASan+UBSan, ROS 2 브리지, 성능 스위트(결과 첨부)를 돌립니다. 토픽·QoS·실행 줄·타이머·파라미터·TF·URDF·서비스·액션·네트워크·내비게이션·제어·팔 계획·시뮬레이터를 다룹니다.

## 다음

- [ ] 진단 집계(Diagnostic updater/aggregator)
- [ ] 네트워크: 암호화 (토큰 인증·전체 중계·고리 중복 제거는 됨)
- [ ] 뷰어: 목표 자세 지정, 초기 위치 추정, 지도 편집

## 라이선스

[MIT](LICENSE)
