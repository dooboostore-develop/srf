# SRF 엔진 가이드 — 핵심 개념

SRF 엔진(`engine/`, 라이브러리 `srf_core`)은 **C++ 표준 라이브러리 + pthread만** 쓰는 로봇 프레임워크 코어입니다. 이 문서는 노드를 만들 때 알아야 할 개념을 처음부터 차례로 설명합니다. ROS 2를 써 봤다면 이름과 의미가 거의 같아서 빠르게 읽힐 것이고, 처음이라도 위에서부터 읽으면 됩니다.

> 이 문서의 모든 동작은 `engine/include/srf/**` 헤더와 `engine/core/**` 구현을 기준으로 적었습니다. 이미 만들어진 노드(SLAM, 지도, 내비게이션 …)는 [기본 노드 목록](nodes/README.md)에 있습니다.

## 목차

- [전체 그림](#전체-그림)
- [Context · App · Node](#context--app--node)
- [토픽과 QoS](#토픽과-qos)
- [실행기와 Strand (실행 모델)](#실행기와-strand-실행-모델)
- [타이머와 시간](#타이머와-시간)
- [파라미터](#파라미터)
- [서비스](#서비스)
- [액션](#액션)
- [TF (좌표 변환)](#tf-좌표-변환)
- [URDF](#urdf)
- [메시지 (srf::msgs)](#메시지-srfmsgs)
- [로그와 rosout](#로그와-rosout)
- [확장 (Extension)](#확장-extension)
- [srf/util 도우미](#srfutil-도우미)
- [여러 프로세스 · 여러 기기](#여러-프로세스--여러-기기)

---

## 전체 그림

```mermaid
flowchart TB
    APP["srf::App<br/>(부트스트랩)"] --> CTX["srf::Context<br/>(노드들이 나눠 쓰는 묶음)"]
    APP --> EXT["Extensions<br/>(ROS 2 브리지, bag 녹화 …)"]
    APP --> NODES["노드들<br/>(srf::Node 상속)"]
    CTX --> EXE["Executor<br/>워커 스레드 풀 (0개 = inline)"]
    CTX --> TOP["TopicRegistry<br/>토픽 이름 → 채널"]
    CTX --> SRV["ServiceRegistry<br/>서비스 이름 → 핸들러"]
    CTX --> TIM["TimerManager<br/>타이머 스케줄"]
    CTX --> PAR["ParameterManager<br/>노드별 파라미터"]
    CTX --> TS["TimeSource<br/>실제 / 시뮬레이션 시간"]
    CTX -.-> NET["PeerNetwork (선택)<br/>다른 SRF 프로세스와 TCP"]
    NODES -- "subscribe / publish" --> TOP
    NODES -- "create_service / call_service" --> SRV
    NODES -- "create_timer" --> TIM
    NODES -- "declare_parameter" --> PAR
```

| 개념 | 한 줄 설명 | 헤더 |
|---|---|---|
| Context | 실행기·토픽·서비스·타이머·파라미터·시간을 한데 묶은 것. 노드는 반드시 하나의 Context에 속함 | [`context.hpp`](../../engine/include/srf/context.hpp) |
| App | Context를 만들고 노드를 만들어 보관, 소멸할 때 정리 | [`app.hpp`](../../engine/include/srf/app.hpp) |
| Node | 사용자가 상속하는 기본형. 구독·발행·타이머·서비스·파라미터를 만듦 | [`node.hpp`](../../engine/include/srf/node.hpp) |
| Topic / QoS | 이름 붙은 메시지 통로. 복사 없이 `shared_ptr<const T>` 공유 | [`topic.hpp`](../../engine/include/srf/topic.hpp), [`qos.hpp`](../../engine/include/srf/qos.hpp) |
| Executor / Strand | 공용 워커 풀 + 노드마다 직렬 줄 | [`executor.hpp`](../../engine/include/srf/executor.hpp) |
| Timer / TimeSource | 주기 콜백, 실제·시뮬레이션 시간 | [`time/timer.hpp`](../../engine/include/srf/time/timer.hpp), [`time/time.hpp`](../../engine/include/srf/time/time.hpp) |
| Parameter | 선언한 설정값, 검증기, 변경 콜백, 원격 서비스 | [`parameter.hpp`](../../engine/include/srf/parameter.hpp) |
| Service | 동기 요청-응답 | [`service.hpp`](../../engine/include/srf/service.hpp) |
| Action | Goal / Feedback / Result를 가진 긴 작업 | [`action.hpp`](../../engine/include/srf/action.hpp) |
| TF | 좌표계 트리와 변환 이력 | [`tf/tf.hpp`](../../engine/include/srf/tf/tf.hpp), [`tf/tf_ros.hpp`](../../engine/include/srf/tf/tf_ros.hpp) |

---

## Context · App · Node

### 가장 작은 프로그램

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
  while (running) std::this_thread::sleep_for(std::chrono::milliseconds(100));
}  // app이 소멸하며 타이머·구독·네트워크를 정리한다
```

### Context

`srf::Context`는 노드들이 나눠 쓰는 모든 것을 가집니다. `Context::Options`로 만듭니다.

| `Options` 필드 | 기본값 | 뜻 |
|---|---|---|
| `executor_threads` | `0` | 워커 스레드 수. **0이면 inline 실행기** (결정적, 시뮬레이션·테스트용) |
| `time_source` | 없음 → `SystemTimeSource` | 시간 원천. `SimulatedTimeSource`를 주면 시뮬레이션 시간 |
| `parameters` | `{}` | 시작 파라미터 `{노드이름: {파라미터: 값}}` |
| `publish_parameter_events` | `true` | 파라미터 선언·변경을 `parameter_events` 토픽으로 |
| `name` | `"srf"` | 이 Context 이름 |
| `network` | 꺼짐 | [PeerNetwork](../peer-network.md) 설정 |

`context.now()`는 지금 시각(초, `double`), `context.node_names()`는 등록된 노드 이름들입니다. **노드 이름은 Context 안에서 유일**해야 합니다 (겹치면 예외: "같은 클래스를 여럿 만들면 name을 따로 줘라").

### App

`srf::App`은 Context를 만들고, 넘겨준 함수로 노드들을 만들어 보관합니다.

```cpp
srf::App app(create_nodes);                                   // 네트워크 없음
srf::App app(create_nodes, options);                          // Context::Options
srf::App app(create_nodes, options, srf::extensions(...));    // + 확장
srf::App app(create_nodes, {"192.168.0.12:9100"}, 9100);      // 피어 목록 + 이쪽도 listen
srf::App app(create_nodes, network);                          // net::PeerNetworkOptions
```

수명 순서:

```mermaid
sequenceDiagram
    participant M as main
    participant A as App
    participant C as Context
    participant E as Extensions
    participant N as 노드들
    M->>A: App(create_nodes, options, extensions)
    A->>C: Context 생성 (실행기·토픽·…·네트워크)
    A->>E: start(context) — 노드보다 먼저
    A->>N: create_nodes(context)
    A->>E: ready() — 노드를 다 만든 뒤
    Note over M,N: 실행 중 (콜백은 실행기가 돌린다)
    M->>A: ~App() 또는 shutdown()
    A->>E: shutdown() — 노드보다 먼저
    A->>N: 노드 소멸 (타이머·구독·서비스 정리)
    A->>C: Context 종료 (네트워크 → 타이머 → 서비스 → 토픽 → 실행기 join)
```

### Node

```cpp
Node(Context& context, std::string name = {}, std::map<std::string, ParamValue> parameters = {});
```

- `name`이 비면 `node_1`, `node_2` … 가 붙습니다.
- `parameters`는 이 노드의 시작 파라미터입니다 ([파라미터](#파라미터)).
- 만들자마자 `log_level` 파라미터와 [파라미터 서비스](#파라미터-서비스) 5개가 생깁니다.
- 노드가 만든 구독·타이머·서비스는 노드가 소멸할 때(또는 `shutdown()`) 정리됩니다.

| 메서드 | 하는 일 |
|---|---|
| `subscribe<T>(topic, callback, qos = QOS_DEFAULT, group = MutuallyExclusive)` | 구독 |
| `create_publisher<T>(topic, qos = QOS_DEFAULT)` | 발행 손잡이 (자주 내는 토픽) |
| `publish<T>(topic, message, qos = QOS_DEFAULT)` | 한 번 발행 (값 또는 `shared_ptr<const T>`) |
| `create_timer(period, callback, group = MutuallyExclusive)` | 주기 콜백 |
| `create_service<Req, Res>(name, handler)` | 서비스 서버 |
| `call_service<Req, Res>(name, request)` | 서비스 호출 (동기) |
| `declare_parameter<T>(name, default, validator = {}, on_change = {})` | 파라미터 선언 |
| `get_parameter(name)` / `get_parameter_as<T>(name)` / `set_parameter(name, value)` | 파라미터 읽기·쓰기 |
| `logger()` | 노드 로거 ([로그](#로그와-rosout)) |
| `now()` / `name()` / `context()` | 시각, 이름, Context |

---

## 토픽과 QoS

### 발행과 구독

```cpp
// 구독: 콜백은 노드 줄에서 하나씩 돈다
subscribe<srf::msgs::LaserScan>("scan", [this](const srf::msgs::LaserScan& scan) { on_scan(scan); },
                                srf::QOS_SENSOR_DATA);

// 한 번 발행 (매번 이름 조회)
publish("cmd_vel", twist, srf::QOS_COMMAND);

// 자주 발행: 손잡이를 만들어 두면 이름 조회가 없다
auto pub = create_publisher<srf::msgs::Twist>("cmd_vel", srf::QOS_COMMAND);
pub.publish(twist);
```

```mermaid
flowchart LR
    P["publish(shared_ptr&lt;const T&gt;)"] --> CH["채널 (토픽 하나)<br/>타입 고정 · latched 기록"]
    CH --> Q1["구독 A 큐<br/>(depth만큼)"]
    CH --> Q2["구독 B 큐"]
    CH --> H["발행 훅<br/>(PeerNetwork · bag)"]
    Q1 -- "drain (노드 A 줄)" --> CA[콜백 A]
    Q2 -- "drain (노드 B 줄)" --> CB[콜백 B]
```

- **복사하지 않습니다.** 메시지는 `shared_ptr<const T>` 하나를 모든 구독자가 나눠 씁니다. 구독자 수와 상관없이 복사가 없습니다.
- **토픽 타입은 처음 쓴 타입으로 고정**됩니다. 다른 타입으로 발행·구독하면 `"topic 'x' is A, got B"` 예외가 납니다.
- 구독 하나의 메시지는 **순서대로** 처리됩니다 (구독마다 스레드를 만들지 않고, drain 작업 하나만 큐에 올림).
- 콜백이 예외를 던지면 stderr에 찍고 다음 메시지로 넘어갑니다.
- `Subscription<T>` 손잡이: `cancel()`, `dropped()`(넘쳐서 버린 수), `delivered()`, `valid()`.

### QoS

```cpp
struct QoS {
  std::optional<std::size_t> depth;           // 큐 깊이 (비우면 KEEP_ALL)
  Durability durability = Durability::Volatile; // TransientLocal = latch
};
```

| 프로필 | depth | 기억(latch) | 쓰임 |
|---|---:|:---:|---|
| `QOS_DEFAULT` | 10 | | 일반 토픽 (rmw default) |
| `QOS_SENSOR_DATA` | 5 | | 센서. 느린 구독자는 오래된 값을 버림 |
| `QOS_COMMAND` | 1 | | 속도 명령처럼 **최신만** 의미 있는 값 (SRF 전용) |
| `QOS_LATCHED` | 1 | ✓ | 지도·로봇 모델처럼 나중에 구독해도 받아야 하는 값 |
| `QOS_TF` | 100 | | `tf` |
| `QOS_TF_STATIC` | 100 | ✓ | `tf_static` (여러 발행자가 한 기록을 나눠 써서 100) |
| `QOS_PARAMETER_EVENTS` | 1000 | | `parameter_events` |
| `QOS_KEEP_ALL` | 없음 | | 잃으면 안 되는 이벤트 (액션 상태·결과). 메모리 주의 |

- **구독 쪽 depth**: 처리를 기다리는 메시지가 depth를 넘으면 **가장 오래된 것을 버립니다** (`dropped()` 증가).
- **발행 쪽 latch**: `TransientLocal`로 발행하면 채널이 마지막 depth개를 기억합니다.
- **나중에 구독한 쪽이 기억된 값을 받으려면 구독도 latched QoS여야 합니다.** 코드상 구독할 때 구독자의 QoS가 latched일 때만 기록을 넘겨줍니다.

```mermaid
sequenceDiagram
    participant MS as map_server
    participant CH as map 채널
    participant C as cartographer (나중에 뜸)
    MS->>CH: publish(map, QOS_LATCHED) — 기록에 남음
    Note over CH: 아직 구독자 없음
    C->>CH: subscribe("map", …, QOS_LATCHED)
    CH-->>C: 기억해 둔 map 바로 전달
    C->>CH: subscribe("map", …, QOS_DEFAULT) 였다면?
    Note over C,CH: 기록을 받지 못함 — 다음 발행부터만
```

- Reliability(BEST_EFFORT/RELIABLE)는 없습니다. 프로세스 안은 큐 전달, 프로세스 사이는 TCP라 구분할 곳이 없기 때문입니다.

---

## 실행기와 Strand (실행 모델)

```
노드 A 줄: [a1, a2, a3] ─┐
노드 B 줄: [b1]         ─┼─▶ Executor 공용 큐 ─▶ 워커 스레드 N개
노드 C 줄: [c1, c2]     ─┘
```

- 스레드는 `Executor` 워커 풀 하나뿐입니다 (`Context::Options::executor_threads`).
- 노드마다 **직렬 줄(`Strand`)** 이 하나 있습니다. 스레드가 아니라 큐 하나와 "실행 중" 플래그 하나입니다. 한 노드의 작업은 공용 큐에 **한 번에 하나만** 올라갑니다. 그래서:
  - 한 노드 안의 구독·타이머 콜백은 **동시에 돌지 않습니다** → 노드 멤버에 락이 필요 없습니다.
  - 다른 노드끼리는 같은 풀에서 **병렬로** 돕니다.
  - 기다리는 작업은 줄 안에 있고 워커 스레드를 차지하지 않습니다.

```mermaid
sequenceDiagram
    participant T as 발행 스레드
    participant S as 노드 A의 Strand
    participant X as Executor 큐
    participant W as 워커
    T->>S: post(a1)
    S->>X: 비어 있었다 → drain 작업 하나 올림
    T->>S: post(a2) — 이미 실행 중 → 줄에만 쌓음
    X->>W: drain
    W->>W: a1 실행
    W->>W: a2 실행 (같은 drain 안에서 이어서)
    W-->>S: 줄이 비면 실행 중 플래그 내림
```

### CallbackGroup

```cpp
enum class CallbackGroup { MutuallyExclusive, Reentrant };
```

- 기본 `MutuallyExclusive`: 노드 줄을 거칩니다 (위 설명).
- `Reentrant`: 줄을 건너뛰고 바로 Executor로 갑니다. **병렬이 필요한 콜백만** 씁니다. 대표적으로 `TransformListener`가 그렇게 합니다 — 노드 콜백 안에서 `lookup_transform(..., timeout)`으로 기다리는 동안, 같은 줄 뒤에 TF 갱신이 막혀 항상 timeout이 나는 것을 피하려고.

### inline 모드 (`executor_threads = 0`)

- `post()`가 부른 스레드에서 바로 실행합니다. 스레드도 락 대기도 없어 **결정적**입니다 (시뮬레이션·테스트).
- 콜백 안에서 자기 노드로 발행하면 재진입하지 않고, 지금 콜백이 끝난 뒤 이어서 돕니다.

### 줄 밖에서 도는 것 (락이 필요할 수 있음)

| 무엇 | 어느 스레드 |
|---|---|
| 서비스 핸들러 | **부른 쪽 스레드** (동기 호출 데드락을 피하려고 줄에 넣지 않음) |
| 액션 `execute` | 액션 서버 전용 워커 스레드 |
| 파라미터 `on_change` | `set`을 부른 스레드 (예: 파라미터 서비스를 부른 쪽) |
| `Reentrant` 콜백 | 아무 워커 |

이들과 줄 안 콜백이 **같은 멤버**를 만지면 `std::mutex`로 보호하세요. 기본 노드들도 그렇게 합니다.

---

## 타이머와 시간

```cpp
timer_ = create_timer(0.1, [this] { tick(); });   // 0.1초마다, 노드 줄에서
timer_.cancel();                                   // 여러 번 불러도 안전
timer_.calls(); timer_.missed(); timer_.period();
```

- 주기(`period`, 초)는 0보다 커야 하고, 만든 뒤 바꿀 수 없습니다 (다시 만드세요).
- 첫 호출은 만든 시각 + `period`.
- **같은 타이머는 겹쳐 돌지 않습니다.** 콜백이 길어 다음 박자를 놓치면 그 박자는 부르지 않고 `missed()`로 셉니다. 시간이 한꺼번에 건너뛰어도 한 번만 부르고 나머지는 `missed` — **박자(위상)는 유지**됩니다.
- 실제 시간: 스케줄 스레드 **하나**가 가장 가까운 만기까지 기다렸다 깨웁니다 (타이머마다 스레드 없음). 짧은 콜백은 노드 줄이 비어 있으면 스케줄 스레드에서 바로 돌려 지연을 줄입니다.
- 시뮬레이션 시간: 시간을 `set`/`advance`하는 스레드가 그 자리에서 만기를 판정합니다 (스케줄 스레드 없음, 결정적).

### 시간 원천

| 클래스 | `now()` | 흐름 |
|---|---|---|
| `SystemTimeSource` (기본) | 벽시계 초 | 스스로 흐름 |
| `SimulatedTimeSource(start = 0)` | 시뮬레이터가 정한 시각 | `set(t)` / `advance(dt)`로만 |

```cpp
auto clock = std::make_shared<srf::SimulatedTimeSource>();
srf::Context::Options options;
options.time_source = clock;          // ROS의 use_sim_time과 같은 역할
srf::Context context(options);        // executor_threads = 0 → 완전히 결정적
// ...
clock->advance(0.01);                 // 이 자리에서 만기된 타이머가 돈다
```

---

## 파라미터

### 선언

```cpp
auto speed = declare_parameter<double>("max_speed", 0.5,
    [](double v) { return v > 0.0; },                 // 검증기 (false면 거절)
    [this](double v) { logger().info("max_speed=%.2f", v); });  // 변경 콜백
speed.value();   // 항상 현재 값
double s = speed; // 암시적 변환도 됨
speed.set(0.7);
```

- 값 종류(`ParamValue`): `bool`, `int64`, `double`, `string`, 그리고 각각의 `vector`.
- `declare_parameter("n", 3)`처럼 `int` 리터럴은 `int64`로, `"text"`는 `string`으로 선언됩니다.
- 같은 이름을 두 번 선언하면 `ParameterAlreadyDeclaredError`.

### 시작 값과 우선순위

```mermaid
flowchart LR
    D["코드의 기본값"] --> N{"노드 생성자 parameters<br/>{이름: 값} 에 있나?"}
    N -- 예 --> V1[그 값]
    N -- 아니오 --> V0[기본값]
    V1 & V0 --> O{"Context::Options::parameters<br/>{노드: {이름: 값}} 에 있나?"}
    O -- 예 --> V2["그 값 (가장 셈)"]
    O -- 아니오 --> KEEP[앞 값]
    V2 & KEEP --> CHK{"타입이 기본값과 같고<br/>검증기를 통과하나?"}
    CHK -- 아니오 --> ERR["예외: ParameterTypeError /<br/>ParameterRejectedError"]
    CHK -- 예 --> OK[선언 완료 · parameter_events 발행]
```

- 덮어쓴 값이 있을 때는 **기본값 자체도 검증기를 통과해야** 합니다 (선언이 잘못된 것을 잡기 위해).
- `context.parameters().unused_overrides()`로 아무 노드도 선언하지 않은 시작 값(오타)을 찾을 수 있습니다.

### 바꾸기

`set` 순서: 선언됐나 → 타입이 같나(`ParameterTypeError`) → 검증기(`ParameterRejectedError`) → 값 저장 → `on_change` 호출 → `parameter_events` 발행.

- **값이 같아도 `on_change`는 불립니다** (이벤트는 내지 않음).
- `on_change`는 `set`을 부른 스레드에서 돕니다 ([줄 밖](#줄-밖에서-도는-것-락이-필요할-수-있음)).

### 파라미터 서비스

모든 노드에 ROS 2와 같은 이름의 서비스 5개가 자동으로 생깁니다 (`srf::msgs::rcl_interfaces`).

| 서비스 | 요청 → 응답 |
|---|---|
| `<노드>/get_parameters` | `GetParametersRequest{names}` → `GetParametersResponse{values}` (없는 이름은 `type=NotSet`) |
| `<노드>/set_parameters` | `SetParametersRequest{parameters}` → `SetParametersResponse{results}` (하나씩, 실패 이유 `reason`) |
| `<노드>/set_parameters_atomically` | 같음. 하나라도 실패하면 앞서 바꾼 것을 되돌림 (그때 `on_change`가 다시 불릴 수 있음) |
| `<노드>/list_parameters` | `ListParametersRequest{prefixes, depth}` → `ListParametersResponse{result}` |
| `<노드>/describe_parameters` | `DescribeParametersRequest{names}` → `DescribeParametersResponse{descriptors}` (이름·타입) |

```cpp
#include "srf/parameter_rpc.hpp"
using namespace srf::msgs::rcl_interfaces;

SetParametersRequest request;
request.parameters.push_back({"enabled", srf::parameter_value_message(srf::ParamValue{false})});
auto response = call_service<SetParametersRequest, SetParametersResponse>("collision_monitor/set_parameters", request);
```

`parameter_value_message` / `param_value_from_message`가 `ParamValue` ↔ 와이어 메시지를 바꿉니다. 네트워크로 연결돼 있으면 다른 프로세스 노드의 파라미터도 같은 방법으로 바꿉니다.

### parameter_events와 log_level

- 선언·변경마다 `ParameterEvent{node, name, declared, old_value, new_value}`가 `parameter_events` 토픽(`QOS_PARAMETER_EVENTS`)으로 나갑니다 (`publish_parameter_events=false`면 끔).
- 모든 노드에 `log_level`(string, 기본 `"INFO"`, `DEBUG`·`INFO`·`WARN`·`ERROR`·`FATAL`) 파라미터가 있어 실행 중에 로그 수준을 바꿀 수 있습니다.

---

## 서비스

```cpp
// 서버
create_service<srf::msgs::SetBoolRequest, srf::msgs::SetBoolResponse>(
    "enable", [this](const srf::msgs::SetBoolRequest& request) {
      enabled_ = request.data;              // 주의: 부른 쪽 스레드에서 돈다
      return srf::msgs::SetBoolResponse{true, "ok"};
    });

// 클라이언트 (동기)
auto response = call_service<srf::msgs::SetBoolRequest, srf::msgs::SetBoolResponse>("enable", {true});
```

```mermaid
sequenceDiagram
    participant C as 호출자
    participant R as ServiceRegistry
    participant H as 로컬 핸들러
    participant P as PeerNetwork
    C->>R: call<Req, Res>("enable", req)
    alt 로컬에 서버가 있음
        R->>H: 호출한 스레드에서 바로 실행
        H-->>C: Res (핸들러 예외는 그대로 전파)
    else 로컬에 없고 네트워크가 있음
        R->>P: 원격 피어로 (request_id로 응답 매칭, 기본 5초 timeout)
        P-->>C: Res
    else 아무 데도 없음
        R-->>C: ServiceNotFoundError
    end
```

- 서비스 이름 하나에 서버는 **하나**만 (둘째 등록은 예외).
- 요청·응답 타입이 서버와 다르면 `ServiceTypeError`.
- 동기 호출이고 핸들러는 **부른 스레드**에서 돌므로, 오래 걸리는 일은 [액션](#액션)으로 하세요.
- 서비스 핸들러 안에서 다른 서비스를 불러도 됩니다 (줄에 넣지 않으므로 데드락 없음 — [map_catalog](nodes/map_catalog.md)가 그렇게 씁니다).

---

## 액션

ROS 2 action처럼 **Goal(무엇을) → Feedback(진행) → Result(결과)** 를 가진 긴 작업입니다. 취소할 수 있습니다.

```cpp
#include "srf/action.hpp"
using Goal = srf::msgs::String; using Feedback = srf::msgs::String; using Result = srf::msgs::String;

// 서버
srf::ActionServer<Goal, Feedback, Result> server(
    context, "count",
    [](srf::ServerGoalHandle<Goal, Feedback>& handle) {
      for (int i = 0; i < 10; ++i) {
        if (handle.is_cancel_requested()) return Result{"stopped"};   // 취소는 스스로 확인
        handle.publish_feedback(Feedback{std::to_string(i)});
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
      }
      return Result{"done"};
    },
    [](const Goal& goal) { return !goal.data.empty(); });              // GoalCallback: false면 거절

// 클라이언트
srf::ActionClient<Goal, Feedback, Result> client(context, "count");
auto handle = client.send_goal(Goal{"go"}, [](const Feedback& f) { /* 진행 */ });
srf::ActionResult outcome = handle->result(5.0);      // 최대 5초 기다림
if (outcome.status == srf::GoalStatus::Succeeded) {
  auto value = std::any_cast<Result>(outcome.result);
}
handle->cancel();
```

### 구성

| 무엇 | 이름 | 비고 |
|---|---|---|
| goal 보내기 | 서비스 `<action>/send_goal` | `SendGoalRequest{goal_id, goal}` → `{accepted}` |
| 취소 | 서비스 `<action>/cancel_goal` | `{goal_id}` → `{canceled}` |
| 피드백·결과 | 토픽 `<action>/_action/event` | `QOS_KEEP_ALL` (결과를 잃지 않게) |

goal id는 `goal_<프로세스마다 무작위>_<순번>`이라 여러 프로세스(뷰어·CLI·다른 로봇)가 같은 서버에 보내도 겹치지 않습니다. 원격에서는 PeerNetwork가 같은 서비스·토픽을 포워딩하므로 API가 같습니다.

### 실행 흐름

```mermaid
sequenceDiagram
    participant C as ActionClient
    participant S as ActionServer
    participant W as 서버 워커 스레드
    C->>S: send_goal (서비스)
    alt GoalCallback이 false / 타입 다름
        S-->>C: accepted=false → 상태 Rejected (바로 끝)
    else 받음
        S-->>C: accepted=true (큐에 넣음)
        S->>W: 큐에서 하나 꺼내 execute(handle)
        loop 진행
            W-->>C: feedback 이벤트 → 피드백 콜백
        end
        C->>S: cancel_goal (선택) → 취소 플래그만 세움
        W-->>C: result 이벤트 (Succeeded / Canceled / Aborted)
    end
```

### 상태

```mermaid
stateDiagram-v2
    [*] --> Accepted: send_goal 받음
    [*] --> Rejected: GoalCallback false · 타입 다름
    Accepted --> Succeeded: execute가 값을 돌려줌 (취소 요청 없음)
    Accepted --> Canceled: 취소 요청이 있었음 (돌려줬든 예외였든, 시작 전 취소 포함)
    Accepted --> Aborted: execute가 예외를 던짐 · 클라이언트 shutdown
```

### 꼭 알아야 할 동작

- **서버 하나는 goal을 한 번에 하나씩** 전용 워커 스레드에서 차례로 실행합니다. 새 goal이 와도 지금 goal을 멈추지 않고 큐 뒤에 섭니다 (선점 없음).
- **취소는 협조적**입니다. `cancel_goal`은 플래그만 세우고, `execute`가 `is_cancel_requested()`를 보고 스스로 끝내야 합니다. 아직 시작 전인 goal을 취소하면 실행하지 않고 `Canceled`로 끝냅니다. 존재하지 않는(이미 끝난) goal 취소는 `false`.
- 취소 요청이 있었으면 `execute`가 정상 값을 돌려줘도 상태는 `Canceled`이고, 돌려준 값은 결과에 담깁니다.
- `execute`가 예외를 던지면 `Aborted` (결과 값 없음, stderr에 이유).
- **`result(timeout)`이 timeout 안에 끝나지 않으면 `status = Accepted`, 결과 없음을 돌려줍니다** (예외가 아님). "아직 진행 중"이라는 뜻이니 `status`를 꼭 확인하세요. `timeout`을 안 주면 끝날 때까지 기다립니다. 여러 번 불러도 같은 결과를 돌려줍니다.
- 서버가 없으면 `send_goal`이 `ServiceNotFoundError`를 던집니다.
- 클라이언트를 `shutdown()`(소멸)하면 아직 안 끝난 goal들은 `Aborted`로 끝납니다.
- 결과 타입이 맞지 않으면(`any_cast` 실패) `Aborted`로 바뀝니다.
- `ClientGoalHandle::status()`는 끝나기 전엔 `Accepted`, `accepted()`는 `Rejected`가 아니면 `true`입니다.

---

## TF (좌표 변환)

로봇의 각 부분(지도, odom, 몸체, 라이다, 카메라 …)은 자기 좌표계를 가집니다. TF는 이들 사이의 변환을 **트리**로 관리하고, 시각별 이력으로 보간해 줍니다. 규약은 tf2와 같습니다: `Transform`은 "**자식 좌표계의 점을 부모 좌표계로** 옮기는" 변환, 쿼터니언은 `(x, y, z, w)`.

```mermaid
flowchart TD
    map -- "cartographer" --> odom
    odom -- "ekf / diff_drive_odometry" --> base_footprint
    base_footprint -- "robot_state_publisher (tf_static)" --> base_link
    base_link -- "tf_static" --> base_scan
    base_link -- "tf (joint_states)" --> wheel_left_link
```

### 내보내기

```cpp
srf::TransformBroadcaster tf(*this);              // tf (움직이는 변환, QOS_TF)
srf::StaticTransformBroadcaster static_tf(*this); // tf_static (안 변하는 변환, 래치)

srf::msgs::TransformStamped t;
t.header = {now(), "odom"};        // 부모
t.child_frame_id = "base_footprint";
t.transform.translation = {x, y, 0.0};
t.transform.rotation = srf::tfmath::from_yaw(yaw);
tf.send_transform(t);              // 벡터도 받음. sendTransform 별칭도 있음
```

### 받고 조회하기

```cpp
srf::Buffer buffer;                              // cache_time = 10초
srf::TransformListener listener(buffer, *this);  // tf · tf_static 구독 (Reentrant)

auto t = buffer.lookup_transform("map", "base_scan");             // 가장 최근 공통 시각
auto t2 = buffer.lookup_transform("map", "base_scan", stamp);     // 그 시각 (보간)
auto t3 = buffer.lookup_transform("map", "base_scan", {}, 0.5);   // 없으면 최대 0.5초 기다림
bool ok = buffer.can_transform("map", "base_scan");
auto p = buffer.transform(point_stamped, "map");                  // PointStamped / PoseStamped 변환
```

`lookup_transform(target, source)` = **source의 점을 target으로 옮기는 변환** (= target에서 본 source의 자세).

| 동작 | 설명 |
|---|---|
| 움직이는 변환 | 자식마다 시각별 이력을 `cache_time`초 보관. 사이 시각은 위치 선형·회전 slerp 보간 |
| 정적 변환 | 하나만 들고 시각과 무관 |
| 시각 생략 | 경로 위 움직이는 변환들이 가진 **가장 최근 공통 시각** |
| `timeout > 0` | 변환이 생길 때까지 그 시간만큼 기다렸다 다시 시도 |
| 부모가 바뀜 | 경고 로그 후 그 자식의 이전 이력을 버림 |
| 순환 | `ConnectivityException` |

예외 (모두 `TransformException` 파생):

| 예외 | 언제 |
|---|---|
| `LookupException` | 그 좌표계를 아직 아무도 내보내지 않음 |
| `ConnectivityException` | 두 좌표계가 트리에서 이어지지 않음 / 값이 아직 없음 / 순환 |
| `ExtrapolationException` | 요청 시각이 이력 범위 밖 ("이력은 a~b초인데 c초를 요청") |

### tfmath

[`tf/math.hpp`](../../engine/include/srf/tf/math.hpp)의 `srf::tfmath`: `from_yaw`, `yaw_of`, `from_rpy`, `to_rpy`, `from_axis_angle`, `multiply`, `rotate`, `normalize`, `conjugate`, `compose(outer, inner)`, `inverse`, `apply(t, point)`, `slerp`, `interpolate`, `kIdentity`.

토픽 이름 상수: `TF_TOPIC_NAME`(`tf`), `TF_STATIC_TOPIC_NAME`(`tf_static`), `JOINT_STATES_TOPIC_NAME`(`joint_states`), `ROBOT_DESCRIPTION_TOPIC_NAME`(`robot_description`).

---

## URDF

```cpp
#include "srf/urdf.hpp"
srf::UrdfRobot robot = srf::parse_urdf(text);                       // 실패 시 srf::UrdfError
srf::UrdfRobot robot2 = srf::parse_urdf(text, {{"namespace", "r1_"}}); // xacro ${이름} 치환
```

- 표준 라이브러리만으로 URDF XML을 읽어 `UrdfRobot{name, root, links, joints, materials}`를 만듭니다.
- 링크: `visuals`·`collisions` (`box`·`cylinder`·`sphere`·`mesh`, `xyz`/`rpy`, 재질).
- 관절: `type`(`fixed`/`continuous`/`revolute`/`prismatic`/`floating`/`planar`), `parent`, `child`, `xyz`, `rpy`, `axis`, 한계(`lower`/`upper`/`velocity`). `movable()` = continuous·revolute·prismatic.
- **구조를 검증합니다**: 이름 중복, 없는 링크 참조, 부모가 둘인 링크, 뿌리, 연결.
- xacro는 `${이름}` 인자 치환만 지원합니다 (매크로·조건·include 없음).

URDF로 TF를 내는 일은 [robot_state_publisher](nodes/robot_state_publisher.md)가 합니다.

---

## 메시지 (srf::msgs)

SRF 메시지는 ROS 메시지와 **같은 이름·같은 필드**를 쓰는 평범한 C++ 값 타입입니다 (`struct`, 기본값 있음). 시각(`Time`)은 `double` 초입니다.

| 묶음 | 타입 |
|---|---|
| std_msgs | `Header`, `String`, `Bool`, `Empty` |
| geometry_msgs | `Vector3`, `Point`, `PointStamped`, `Quaternion`, `Pose`, `Pose2D`, `PoseStamped`, `PoseWithCovariance(Stamped)`, `Twist`, `TwistStamped`, `TwistWithCovariance`, `Transform`, `TransformStamped` |
| nav_msgs | `Odometry`, `Path`, `OccupancyGrid`, `MapMetaData` |
| sensor_msgs | `LaserScan`, `JointState`, `Imu`, `Image` (`jpeg`·`rgb8`·`bgr8`·`16UC1`) |
| tf2_msgs | `TFMessage` |
| diagnostic_msgs | `DiagnosticArray`, `DiagnosticStatus`, `KeyValue` |
| rcl_interfaces | `Log`, 파라미터 서비스 메시지 ([`msgs/rcl_interfaces.hpp`](../../engine/include/srf/msgs/rcl_interfaces.hpp)) |
| std_srvs | `SetBoolRequest/Response`, `TriggerRequest/Response` |
| srf 전용 | `MapMarker`, `MapZone`, `MapMarkers` ([map_marker](nodes/map_marker.md)) |
| nav2 / control / moveit | [`msgs/nav2_msgs.hpp`](../../engine/include/srf/msgs/nav2_msgs.hpp), [`nav2_srv.hpp`](../../engine/include/srf/msgs/nav2_srv.hpp), [`control_msgs.hpp`](../../engine/include/srf/msgs/control_msgs.hpp), [`moveit_msgs.hpp`](../../engine/include/srf/msgs/moveit_msgs.hpp) |

### 타입 이름 (`message_type_name`)

`srf::msgs::message_type_name<T>()`는 `"nav_msgs/Odometry"`처럼 ROS와 같은 이름을 돌려줍니다. 뷰어 패널·로그·오류 문장, 그리고 **네트워크·bag이 타입을 구분할 때** 씁니다. 정하지 않은 타입은 `typeid(T).name()`(컴파일러마다 다름)이 됩니다.

내 메시지 타입은 전역 범위에서 이름을 정해 주세요.

```cpp
namespace my_robot {
struct BatteryState { double voltage = 0.0; double percent = 0.0; };
}
SRF_MESSAGE_NAME(my_robot::BatteryState, "my_robot/BatteryState")
```

같은 프로세스 안에서는 어떤 C++ 타입이든 그대로 토픽으로 쓸 수 있습니다. 다른 프로세스로 보내거나 녹화하려면 직렬화 함수도 등록해야 합니다 ([PeerNetwork 문서](../peer-network.md), [bag 문서](../tools/bag.md#내-메시지-타입도-녹화하기)).

---

## 로그와 rosout

```cpp
logger().info("goal reached x=%.2f", x);              // printf 형식 (std::string은 .c_str())
logger().warn_throttle(1.0, "battery low: %.1fV", v);  // 같은 자리(파일:줄)에서 1초에 한 번만
logger().info_once("controller ready");                // 같은 자리에서 처음 한 번만
logger().debug(...); logger().error(...); logger().fatal(...);
```

```mermaid
flowchart LR
    L["logger().warn(...)"] --> LV{"log_level 이상?"}
    LV -- 아니오 --> X[어디에도 안 나감]
    LV -- 예 --> C["콘솔<br/>(별도 스레드가 출력 — 제어 루프를 막지 않음)"]
    LV -- 예 --> R["rosout 토픽<br/>rcl_interfaces/Log: 시각·수준·노드·메시지·파일·함수·줄"]
    R --> V["srf topic echo rosout · 뷰어 로그 탭 · bag 녹화"]
```

- 수준: `DEBUG=10`, `INFO=20`, `WARN=30`, `ERROR=40`, `FATAL=50` (파이썬 logging과 같은 숫자). 노드마다 `log_level` 파라미터로 거릅니다.
- 호출한 곳의 **파일:줄**이 자동으로 기록됩니다 (`std::source_location`).
- throttle 시간은 노드 시각(`now()`) 기준이라 시뮬레이션 시간에서도 맞습니다.
- 콘솔 큐가 넘치면 버리고 버린 개수를 다음 줄에 알립니다. `FATAL`은 바로 씁니다.
- `rosout`은 `QOS_DEFAULT`로 발행됩니다.
- 노드 밖(실행기·타이머·네트워크·TF 같은 엔진 내부)은 같은 형식으로 콘솔에만 씁니다: `srf::system_log(srf::LogLevel::Warn, "srf.net", "잘못된 주소: %s", text.c_str());`

---

## 확장 (Extension)

`srf::App`에 붙이는 확장입니다 (ROS 2 브리지, bag 녹화·재생 …). 엔진은 인터페이스만 알고, 구현과 외부 라이브러리 의존성은 각자 라이브러리에 있습니다.

```cpp
class Extension {
 public:
  virtual void start(Context& context) = 0;  // 노드를 만들기 전: 노드가 생성 중에 내는 latched 토픽(map, tf_static)도 받는다
  virtual void ready() {}                    // 노드를 다 만든 뒤: 재생처럼 구독자가 생긴 다음 시작해야 하는 일
  virtual void shutdown() = 0;               // 종료할 때 노드보다 먼저 (여러 번 불러도 안전해야 함)
};

srf::App app(create_nodes, options,
             srf::extensions(std::make_unique<srf::ros2::Ros2Bridge>(),     // ROS 2와 잇기
                             std::make_unique<srf::bag::Recorder>(bag)));   // 녹화
```

확장은 보통 `context.topics().add_publish_hook(...)`(모든 발행 엿보기, 발행 스레드에서 동기로 불리니 짧게)과 구독·발행으로 일합니다. SRF끼리의 연결(PeerNetwork)은 확장이 아니라 `Context::Options::network`로 켭니다.

- ROS 2 브리지: [`documents/bridges/ros2.md`](../bridges/ros2.md)
- 녹화·재생: [`documents/tools/bag.md`](../tools/bag.md)

---

## srf/util 도우미

외부 의존성 없이 자주 쓰는 일을 모아 둔 작은 도구들입니다. 헤더는 [`engine/include/srf/util/`](../../engine/include/srf/util/).

### `srf::Json` — 최소 JSON ([`json.hpp`](../../engine/include/srf/util/json.hpp))

웹 RPC, sidecar HTTP 본문, 노드 상태 메시지(예: [scheduler](nodes/scheduler.md)), YAML 트리가 같이 씁니다. 토픽 데이터는 바이너리를 쓰고 JSON은 저빈도·사람이 읽는 곳에만 씁니다.

```cpp
srf::Json j = srf::Json::object();
j["name"] = "recycle";
j["tags"].push("a");                                   // 없으면 배열로 만들어 넣음
auto parsed = srf::Json::parse(R"({"x": 1.5})");       // std::optional<Json>, 실패면 nullopt
double x = (*parsed)["x"].as_double(0.0);              // 없는 키·다른 타입이면 fallback
std::string text = j.dump();
```

- 객체 키는 **넣은 순서를 지킵니다** (출력도 그 순서).
- 키 찾기는 선형입니다 (작은 객체용).
- 주의: 비-const `operator[]`가 준 참조는 같은 객체에 새 키를 넣으면 무효가 될 수 있습니다.
- 숫자는 `double` 하나로 저장합니다.

### `srf::yaml` — YAML 부분집합 ↔ Json ([`yaml.hpp`](../../engine/include/srf/util/yaml.hpp))

```cpp
srf::Json config = srf::yaml::load("maps/office/map.yaml");    // 파일 (못 읽으면 runtime_error)
srf::Json tree = srf::yaml::parse(text);                         // 문법 오류: srf::yaml::Error (line())
std::string out = srf::yaml::dump(tree);                         // Json → YAML
srf::yaml::save(tree, "schedule.yaml", "맨 위 주석\n둘째 줄");    // 원자적 저장
```

- 지원: 블록 맵·블록 목록, 흐름 표기 `[a, b]`·`{k: v}`(중첩 가능), `"…"`·`'…'` 문자열, 숫자, `true`/`false`, `null`/`~`, `#` 주석.
- 미지원(오류): 여러 줄 문자열(`|` `>`), 앵커·별칭(`&` `*`), 태그(`!!`), 여러 문서(`---`).
- `dump`: 객체 = `key: value`(키 순서 그대로), 객체·목록이 든 목록 = `- ` 블록, 값만 든 목록 = `[a, b]`, **문자열은 늘 따옴표**(`"0 9 * * *"`, 콜론, 한글도 안전), 빈 객체 `{}`, 빈 목록 `[]`. `parse(dump(x))`는 원래 `x`와 같습니다.
- `save`: 임시 파일에 쓰고 이름을 바꿉니다 — 쓰다가 꺼져도 앞 파일이 남습니다. `header`는 `#` 주석으로 맨 위에.

### 나머지

| 헤더 | 함수 | 설명 |
|---|---|---|
| [`base64.hpp`](../../engine/include/srf/util/base64.hpp) | `srf::base64::encode(data)`, `decode(text)` | RFC 4648 표준 알파벳, `=` 채움. 디코드는 잘못된 글자면 `nullopt`, 공백·줄바꿈은 건너뜀 |
| [`strings.hpp`](../../engine/include/srf/util/strings.hpp) | `trim`, `lower`(ASCII만), `split(text, sep)`(빈 조각 유지), `unquote`, `fixed(v, digits=3)`, `to_int`, `to_double` | `to_*`는 문자열 전체가 숫자일 때만 값 |
| [`http.hpp`](../../engine/include/srf/util/http.hpp) | `srf::http::get(url, timeout_s)`, `post_json(url, body, timeout_s)` | 의존성 없는 HTTP/1.1 클라이언트 (POSIX 소켓, **`http://`만**). `Response{ok, status, body, error}` |
| [`args.hpp`](../../engine/include/srf/util/args.hpp) | `srf::Args args(argc, argv, {"--headless"})` | `--name value`, `--name=value`, 플래그, 위치 인자. `get("--port", 9000)`, `flag`, `numbers("--size")`, `help()`, `positional()`, `unknown()`(아무도 안 읽은 인자). 숫자 아닌 값은 `std::invalid_argument` |
| [`env.hpp`](../../engine/include/srf/util/env.hpp) | `srf::env::get(name, fallback)`, `flag(name, fallback)` | 없거나 비었거나 형식이 틀리면 fallback. `flag`: `0`/`false`/`off`/`no`면 false |
| [`hash.hpp`](../../engine/include/srf/util/hash.hpp) | `sha1`, `sha256`, `hmac_sha256(key, msg)`, `hex`, `equal(a, b)`, `random_hex(bytes)` | 비밀로 메시지를 증명할 땐 `hmac_sha256`, 비교는 상수 시간 `equal`, nonce는 `random_hex`. SHA-1은 WebSocket처럼 규약이 정한 곳에만 |

```cpp
srf::Args args(argc, argv, {"--headless"});
const int port = args.get("--port", 9000);
const bool headless = args.flag("--headless");
if (args.help()) { print_usage(); return 0; }
for (const auto& bad : args.unknown()) std::fprintf(stderr, "모르는 인자: %s\n", bad.c_str());
```

---

## 여러 프로세스 · 여러 기기

`Context::Options::network`(또는 `App`의 `net::PeerNetworkOptions` 생성자)로 다른 SRF 프로세스와 토픽·서비스·액션·파라미터를 TCP로 주고받습니다. 노드 코드는 바뀌지 않습니다 — 로컬에 없는 서비스는 원격으로, 원격이 구독한 토픽은 원격으로 갑니다.

```cpp
srf::net::PeerNetworkOptions network;
network.name = "robot";
network.host = "0.0.0.0";       // 9100에서 대기
network.port = 9100;
network.add_server("192.168.0.12", 9100);
srf::App app(create_nodes, network);
```

자세한 내용(구독한 토픽만 보내기, QoS 전달, 인증 토큰, 자동 발견, 큰 메시지 조각 등)은 **[PeerNetwork 문서](../peer-network.md)** 를 보세요.

---

## 더 보기

- [기본 노드 목록](nodes/README.md) — SLAM, 지도, 내비게이션, 안전, 스케줄러
- [nav2](nodes/nav2/README.md) · [moveit](nodes/moveit/README.md) · [control](control/README.md)
- [PeerNetwork](../peer-network.md) · [bag 녹화·재생](../tools/bag.md) · [ROS 2 브리지](../bridges/ros2.md)
- 테스트가 곧 사용 예입니다: [`engine/tests/`](../../engine/tests/) (`test_topics.cpp`, `test_timers.cpp`, `test_parameters.cpp`, `test_tf.cpp`, `test_urdf.cpp`, `test_util.cpp`, `test_concurrency.cpp` …)
