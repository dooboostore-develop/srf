# 웹 뷰어 (viz/web)

> **한 줄 요약**: 로봇에 붙는 작은 C++ 게이트웨이(`srf_viz_web`)가 HTTP 로 페이지를, WebSocket 으로 토픽·명령·RPC 를 중계합니다. 설치 없이 **브라우저만으로** 지도·3D·스캔·URDF 를 보고, 목표를 찍고, 몰고, 지도 마커·스케줄을 편집합니다. 패널은 전부 JS 플러그인입니다.

![웹 뷰어 — 지도(2D), Navigation 패널, 토픽 목록과 Hz](../images/viz-web-map-navigation.png)

*시뮬레이터 데모(`srf_simulator --server 9310`)에 붙은 웹 뷰어. 왼쪽: Displays·Topics(실제 Hz), 가운데: 지도+스캔+TF, 오른쪽: 플러그인 탭.*

## 언제 쓰나

- 노트북·태블릿·휴대폰에서 설치 없이 로봇을 볼 때 (같은 네트워크면 `http://로봇IP:8080`)
- 여러 사람이 동시에 같은 로봇을 볼 때 (브라우저 여러 개 → 게이트웨이 하나 → 로봇 연결 하나)
- 지도 마커·구역, 스케줄처럼 **편집 UI** 가 필요할 때
- 프로젝트 전용 패널을 JS 파일 하나로 붙이고 싶을 때

데스크톱 성능이 필요하거나 MoveIt 계열 패널을 쓰면 [Qt 뷰어](qt.md), SSH 터미널뿐이면 [TUI](tui.md). 비교는 [viz 개요](README.md).

## 그림

```mermaid
flowchart LR
  subgraph BROWSER["브라우저 (여러 개 가능)"]
    APP["app.js<br/>Map · 3D · Displays · Topics"]
    PLG["plugins/*.js<br/>slam · navigation · teleop<br/>diagnostics · markers · scheduler · resources"]
    PLG -- "host API" --> APP
  end
  subgraph GW["srf_viz_web (게이트웨이)"]
    HTTP["HttpServer<br/>GET /, /plugins.json, 정적 파일<br/>/ws WebSocket"]
    LINK["ContextLink<br/>토픽 ↔ 프레임"]
    RPC["WebRpc<br/>JSON RPC 워커"]
    CTX(("Context<br/>+ PeerNetwork"))
    HTTP --- LINK --- CTX
    HTTP --- RPC --- CTX
  end
  ROBOT["로봇 SRF 앱<br/>(--port 9000)"]
  APP <-- "바이너리: kFrameTopic(1) ↓ / kFramePublish(2) ↑" --> HTTP
  APP <-- "텍스트: JSON RPC · 이벤트 · 로봇 상태" --> HTTP
  CTX <-- "PeerNetwork (TCP)<br/>토픽 구독 · 서비스 · 액션" --> ROBOT
```

## 사용법

```bash
cmake --build build --target srf_viz_web -j
./build/viz/web/srf_viz_web --robot 192.168.0.10:9000            # → http://localhost:8080/
./build/viz/web/srf_viz_web --robot 127.0.0.1:9310 --port 8110 --bind 127.0.0.1
```

| 옵션 | 기본 | 뜻 |
|---|---|---|
| `--robot HOST[:PORT]` | `127.0.0.1:9000` | 붙을 로봇 (포트를 빼거나 잘못 쓰면 9000) |
| `--token TOKEN` | — | 로봇이 토큰 인증을 걸었을 때 |
| `--port PORT` | `8080` | 웹 서버 포트 (1~65535) |
| `--bind ADDRESS` | `0.0.0.0` | 받을 주소. 이 PC 에서만 보려면 `127.0.0.1` |
| `--www DIR` | 소스의 `viz/web/www` | 정적 파일 폴더 (설치하면 `share/srf/viz-web`) |
| `-h`, `--help` | | 사용법 |

모르는 인자는 오류로 끝납니다. `srf` 명령과 달리 `SRF_ROBOT` / `SRF_TOKEN` 환경 변수는 읽지 않습니다.

### 화면

| 영역 | 내용 |
|---|---|
| 위 막대 | WebSocket·로봇 연결 상태, `Fit`(지도 맞춤), follow robot, 커서 좌표 |
| 왼쪽 Displays | Grid, Map, Global/Local costmap, Laser scan, Plan, Local plan, Robot model, URDF visual/collision, TF axes, Odom, Odometry filtered (+ 플러그인이 더한 칸, 예: Map zones / Map markers) |
| 왼쪽 Topics | 게이트웨이가 아는 토픽, 종류·출처(core / 플러그인 이름), 실시간 Hz, 구독 켜기/끄기. 이름을 누르면 자세히 (아래 그림) |
| 가운데 | `Map`(2D) / `3D` 탭 (플러그인이 탭을 더할 수 있음) |
| 오른쪽 | 플러그인 탭 |

| 입력 | 2D 지도 | 3D |
|---|---|---|
| 드래그 | 이동 | 왼쪽: 회전, 오른쪽/Shift: 이동 |
| 휠 | 줌 | 줌 |
| 클릭 | 2D 목표 (Navigation 에서 모드를 골랐을 때) | — |
| `W/A/S/D` | 주행 (`cmd_vel_teleop`) | 〃 |

보던 탭·Displays·follow 는 URL(`?view=map&tab=navigation&displays=grid,map,…&follow=1`)에 남아 새로고침해도 그대로입니다.

![3D 탭 — URDF, TF 축, 스캔, 지도 점, Teleop 패널](../images/viz-web-3d-teleop.png)

![토픽 자세히 — kind, 출처, QoS, 구독, 주기, 받은 수](../images/viz-web-topic-detail.png)

## 코어 플러그인

| id | 탭 | 하는 일 | 쓰는 토픽 / RPC |
|---|---|---|---|
| `slam` | SLAM / Map | SLAM 시작·정지, 지도 목록·불러오기·저장·삭제·내리기, 충돌 감시 켜기/끄기 | `slam_status`, `map_list`, `map_name`, `map_status`, `collision_status` / `map/*` |
| `navigation` | Navigation | 2D Pose Estimate, 단일 목표(경로 미리보기·이동), 멀티 목표(웨이포인트), 취소, costmap 파라미터 | `goal_status` / `nav/*`, `params/get`·`params/set` |
| `teleop` | Teleop | 방향 버튼·STOP, 속도 슬라이더(0.05~0.30 m/s, 0.3~1.8 rad/s). 키보드 WASD 와 같은 속도 | `cmd_vel_teleop` 발행 |
| `diagnostics` | Diagnostics | `DiagnosticArray` 를 `status.name` 별 최신 값으로 합쳐 OK/WARN/ERROR/STALE | `diagnostics` |
| `resources` | Resources | 장비의 CPU(코어별)·RAM·swap·GPU·VRAM·온도, 이 프로세스의 CPU·RSS, 최근 2분 그래프. 85/90% 임계로 색이 바뀌고 4초 끊기면 "끊김" | `diagnostics` 의 `Resources` 항목 (`resource_monitor` 노드) |
| `markers` | 지도 마커 · 구역 | 이름 붙은 3D 자세(마커)와 구역(다각형 기둥·상자·구, `keepout`/`speed`/`info`)을 찍고·그리고·편집·저장, 2D·3D 에 표시 | `map_markers` / `markers/upsert`·`remove`·`save` |
| `scheduler` | 스케줄 | crontab 처럼 정해진 시각에 액션 goal 보내기: 작업 목록·돌고 있는 회차·기록, 추가·켜기/끄기·지금 실행·취소·삭제 | `scheduler/status` / `scheduler/call` |

- `srf_viz_web` 은 `slam, navigation, teleop, diagnostics, markers, resources` 를 켭니다. **`scheduler` 는 켜지 않습니다** — scheduler 노드가 있는 프로젝트의 게이트웨이 main 이 `register_core_web_plugins(registry, {..., "scheduler"})` 로 켭니다.
- 플러그인이 패널을 하나도 만들지 않으면 탭은 사라집니다.

![지도 마커 · 구역 패널](../images/viz-web-markers-panel.png)

마커·구역을 실제로 찍은 모습(map_marker 노드가 있는 프로젝트):

![지도 마커·구역 (웹 Viz)](../images/map_markers.png)

## 구조 · 동작 원리

### WebSocket 프레임

한 WebSocket(`/ws`)에 **바이너리**와 **텍스트**를 같이 씁니다.

| 방향 | 종류 | 내용 |
|---|---|---|
| 게이트웨이 → 브라우저 | 바이너리 `kFrameTopic = 1` | 토픽 메시지. body = `[u8 type][u16 topic_len][topic][u8 kind][payload]` (PeerNetwork 와 같은 `net_protocol.hpp` 정의, length prefix 만 뺌) |
| 브라우저 → 게이트웨이 | 바이너리 `kFramePublish = 2` | 브라우저가 발행 (`cmd_vel_teleop` Twist, JointState …). 게이트웨이가 로컬 Context 에 발행 → PeerNetwork 로 로봇에. Twist 는 `QOS_COMMAND`, 나머지 `QOS_DEFAULT` |
| 양쪽 | 텍스트 | JSON RPC 요청·응답, RPC 이벤트, 로봇 상태 `{"type":"robot","connected":true}` |

`kind` 는 메시지 종류 번호입니다: Twist 1, String 2, TF 3, Scan 4, Imu 5, Odometry 6, JointState 7, Grid 8, Path 9, Diagnostics 10, Log 11, Pose 12, PoseCov 13, Empty 14, Bool 15, Image 17, ParameterEvent 18, MapMarkers 19 (1~63 SRF 예약, 64~255 사용자 타입).

### 내보내는 토픽 (forward_topics)

게이트웨이는 시작할 때 기본 목록을 구독해 브라우저로 보냅니다:

`tf`, `tf_static`, `robot_description`, `map`, `map_markers`, `scheduler/status`, `global_costmap/costmap`, `local_costmap/costmap`, `plan`, `local_plan`, `scan`, `imu`, `odom`, `odometry/filtered`, `joint_states`, `diagnostics`, `rosout`, `map_list`, `map_name`, `map_status`, `slam_status`, `goal_status`, `collision_status`

- 프로젝트 main 은 `VizWebOptions::forward_topics` 에 `{이름, kind, QoS}` 를 더합니다 (같은 이름이면 덮어씀, 출처 `project`).
- 브라우저 플러그인도 실행 중에 RPC `topic/register` 로 더할 수 있습니다 (출처 = 플러그인 이름).
- **latched** QoS 토픽(지도, 상태 문자열, `tf_static` …)은 게이트웨이가 마지막 값을 들고 있다가 **늦게 접속한 브라우저에도 바로** 보냅니다 (`tf_static` 은 발행자마다 나눠 오므로 64개까지 모두). 로봇이 끊기면 이 캐시를 지웁니다.
- 고주기 토픽은 화면 주기에 맞춰 솎습니다: `tf` 50 Hz, `joint_states` 30 Hz, `odom`·`odometry/filtered` 20 Hz, `local_plan` 10 Hz. 브라우저가 없으면 프레임을 만들지도 않습니다.

### JSON RPC

저빈도 명령(지도·파라미터·액션)은 텍스트 프레임의 JSON RPC 로 갑니다. 게이트웨이의 워커 스레드가 받아 **로컬/원격 SRF 서비스 호출**로 이어 줍니다.

```jsonc
// 요청 (브라우저 → 게이트웨이)
{"id": 7, "method": "scheduler/call", "params": {"method": "list", "params": {}}}
// 응답
{"id": 7, "ok": true,  "result": { ... }}
{"id": 7, "ok": false, "error": "unknown method: foo"}
// 처리 중 이벤트 (Notify)
{"event": "progress", "params": { ... }}
```

| method | params | 이어지는 SRF 서비스·액션 |
|---|---|---|
| `topic/list` | — | 게이트웨이 토픽 목록 (`name, kind, source, subscribed, qos`) |
| `topic/register` | `name, kind, qos(default/sensor/latched/command), source, subscribe` | 브라우저로 내보낼 토픽 추가 |
| `topic/subscribe`, `topic/unsubscribe` | `name` | 구독 켜기/끄기 |
| `nav/navigate_to_pose` | `x, y, yaw, frame(map)` | 액션 `navigate_to_pose` |
| `nav/compute_path_to_pose` | 〃 | 액션 `compute_path_to_pose` (미리보기) |
| `nav/navigate_through_poses` | `poses: [{x, y, yaw}…]` | 액션 `navigate_through_poses` |
| `nav/compute_path_through_poses` | 〃 | 액션 `compute_path_through_poses` |
| `nav/cancel` | — | 진행 중 목표 취소 |
| `scheduler/call` | `method: add/update/remove/list/history/run/cancel`, `params: {...}` | 서비스 `scheduler/<method>` (String JSON ↔ String JSON) |
| `map/load` · `map/save` · `map/delete` | `name` | `map_catalog/load_map` · `save_map` · `delete_map` |
| `map/unload` | — | `map_catalog/unload_map` |
| `map/slam_mode` | `mode` | `map_catalog/set_slam_mode` |
| `markers/upsert` | `markers: [...]`, `zones: [...]` (`map_markers` 토픽과 같은 JSON 모양) | `map_marker/upsert` |
| `markers/remove` | `names: [...]` | `map_marker/remove` |
| `markers/save` | `path` (비우면 지금 지도의 `markers.yaml`) | `map_marker/save` |
| `params/get` | `node, names: [...]` | `<node>/get_parameters` |
| `params/set` | `node, parameters: {이름: 값}` (현재 타입을 먼저 읽어 int/double 보존) | `<node>/set_parameters` |
| `controller/switch` | `start: [...], stop: [...], strictness` | `controller_manager/switch_controller` |
| `rl/reload` | — | `rl_nav_controller/reload` |

요청은 1 MiB 까지, 대기 줄은 256개(넘치면 오래된 것부터 버림). 기본 응답 대기는 브라우저 쪽 10초.

## 확장하기 — 플러그인

### JS 플러그인 하나 만들기

`www/plugins/battery.js`:

```js
import { row, setLevel } from './util.js';

export function init(host, entry) {
  const body = host.addPanel('Battery');          // 이 플러그인 탭 안에 패널 하나
  const volts = row(body, 'voltage');

  // kind 를 주면 게이트웨이가 아직 모르는 토픽도 구독을 등록한다 (2 = String, 로봇이 JSON 문자열로 낸다고 가정)
  host.onTopic('battery_status', (msg) => {
    const { voltage } = JSON.parse(msg.data);     // String 은 { data: "..." } 로 온다
    setLevel(volts, `${voltage.toFixed(2)} V`, voltage < 11 ? 'bad' : 'ok');
  }, { kind: 2, qos: 'latched' });

  host.addOverlay({                                // 지도 위에 덧그리기 (Displays 에 켜기/끄기 칸이 생김)
    key: 'battery_text', label: 'Battery',
    draw2d(ctx, { worldToScreen }) {
      const pose = host.robotPose();
      if (!pose) return;
      const p = worldToScreen(pose.x, pose.y);
      ctx.fillText('BAT', p.x + 12, p.y - 12);
    },
  });
}
```

브라우저는 `/plugins.json` 을 받아 각 `module` 을 `import()` 하고 `init(host, entry)` 를 부릅니다. `/plugins.json` 은 게이트웨이 main 이 레지스트리에 넣은 것만 나옵니다.

### host API

| 함수 | 하는 일 |
|---|---|
| `addPanel(title)` → `HTMLElement` | 이 플러그인 탭에 접히는 패널을 만들고 본문 요소를 돌려줌 |
| `addRow(parent, label, value?)` → 값 요소 | 이름-값 한 줄 |
| `addView({id, title})` → `{tab, panel, activate()}` | 가운데에 새 보기 탭 (Map / 3D 옆) |
| `addOverlay({key, label, visible, draw2d(ctx, {worldToScreen, screenToWorld, scale}), draw3d(ctx, {project3d})})` → 해제 함수 | 2D·3D 지도 위에 덧그리기 |
| `captureMapClick(cb)` | 2D 지도 왼쪽 클릭을 받음 `cb({x, y}, event)`, `null` 이면 놓음 |
| `onTopic(name, cb, {kind, qos}?)` → 해제 함수 | 토픽 받기. 마지막 값이 있으면 바로 한 번 부름 |
| `latest(name)` | 토픽 마지막 값 |
| `registerTopic({name, kind, qos, source, subscribe})`, `subscribeTopic(name)`, `unsubscribeTopic(name)`, `refreshTopics()` | 게이트웨이 토픽 관리 |
| `rpc(method, params, timeoutMs=10000)` → `Promise` | JSON RPC (실패하면 reject) |
| `onEvent(name, cb)` → 해제 함수 | RPC 처리 중 이벤트 받기 |
| `getParameters(node, names)`, `setParameters(node, params)` | `params/get` · `params/set` |
| `sendTwist(topic, linear, angular)`, `sendJointState(topic, names, positions)` | 브라우저에서 발행 |
| `setTeleopSpeed(linear, angular)` | 키보드·Teleop 공용 속도 (0.03~0.30, 0.2~1.8) |
| `setGoalMode('move'\|'preview')`, `setGoalArmed(bool)`, `setPoseArmed(bool)`, `setMultiGoal(bool)` | 지도 클릭 목표 모드 |
| `onGoalSent(cb)`, `onPoseSent(cb)` | 목표·초기 자세를 보냈을 때 |
| `waypointCount()`, `clearWaypoints()`, `sendWaypoints(preview)`, `cancelNavigation()` | 웨이포인트 |
| `robotPose()`, `lookup(target, source)` | TF 로 계산한 자세 `{x, y, yaw}` |
| `urdfPrimitives(filter)`, `urdfBoxes(filter)`, `urdfLinkFrames()`, `armPoints()`, `isArmLink(name)` | URDF 정보 |
| `fitMap()`, `toast(text)`, `settings` | 화면 맞춤, 알림, Displays 설정 객체 |
| `setArmTorque(on)`, `stopArm()`, `resetArm(target)`, `beep(freq, dur)` | 팔·부저 RPC (`arm/*`, `buzzer` — 그 RPC 를 등록한 프로젝트에서만 동작) |

`util.js` 의 `element`, `row`, `button`, `buttonRow`, `input`, `select`, `setLevel`, `parseFields` 로 패널을 빨리 만들 수 있습니다.

### 프로젝트 게이트웨이 만들기

플러그인·토픽·RPC 를 더하려면 프로젝트가 자기 main 을 갖습니다 (`srf_viz_web` 의 `main.cpp` 와 같은 모양):

```cpp
#include "srf/app.hpp"
#include "srf/viz_web/viz_web.hpp"
#include "srf/viz_web/viz_web_cli.hpp"

int main(int argc, char** argv) {
  srf::viz_web::VizWebOptions options;
  bool help = false;
  std::string error;
  if (!srf::viz_web::parse_viz_web_options(argc, argv, options, help, error)) return 1;
  if (help) return 0;
  options.overlay_root = MY_WWW_DIR;     // 내 www 를 코어 www 보다 먼저 찾는다 (같은 경로면 내 파일)
  options.forward_topics.push_back({"battery_status", srf::net::Kind::String, srf::QOS_LATCHED});

  srf::viz_web::VizWebPluginRegistry registry;
  srf::viz_web::register_core_web_plugins(registry, {"slam", "navigation", "teleop", "markers", "scheduler"});
  registry.add("battery", "Battery", "/plugins/battery.js");

  srf::net::PeerNetworkOptions network;
  network.name = "my_viz_web";
  network.add_server(options.robot_host, options.robot_port);
  network.token = options.token;
  srf::App app(nullptr, network);
  srf::viz_web::VizWeb web(std::move(options), std::move(registry), app.context());
  web.rpc().add("battery/reset", [&](const srf::Json& params, const srf::viz_web::WebRpc::Notify&) {
    return srf::Json::object();          // 내 RPC
  });
  if (!web.initialize(error)) return 1;
  return web.run();
}
```

```bash
cmake -S srf -B build -DSRF_VIZ_WEB_PROJECT_DIR=/path/to/my-ws/viz/web   # 그 폴더의 CMakeLists.txt 가 앱을 만든다
```

```cmake
add_executable(my_viz_web main.cpp)
target_link_libraries(my_viz_web PRIVATE srf::viz_web)
```

## 주의 · 한계

- **인증 없음**: 웹 서버 자체에는 로그인이 없습니다. `--bind 0.0.0.0`(기본)이면 같은 네트워크 누구나 열고 로봇을 몰 수 있습니다. 믿을 수 없는 네트워크에서는 `--bind 127.0.0.1` + SSH 터널을 쓰세요. HTTPS 도 직접 하지 않습니다(앞에 리버스 프록시를 두면 `wss://` 로 붙음).
- 키보드·Teleop 은 `cmd_vel_teleop` 으로 냅니다 (twist_mux 의 teleop 우선순위). twist_mux 가 없는 앱(예: 시뮬레이터 데모)에서는 로봇이 움직이지 않습니다.
- 지원 kind 가 없는 토픽(코덱 없는 타입)은 내보낼 수 없습니다. 또 브라우저(`app.js` 의 `decodeFrame`)는 **내장 kind(1~19)만 풀어 줍니다** — 사용자 타입(64~255)은 게이트웨이까지는 와도 플러그인에는 `null` 로 옵니다. 내 데이터는 String(JSON) 토픽으로 내보내는 것이 가장 쉽습니다.
- Navigation 패널은 `global_costmap`/`local_costmap` 노드의 파라미터를 읽으므로, 내비게이션 스택이 없으면 오류 문구가 보입니다 (위 첫 그림).

## 관련 문서

- [viz 개요 — Qt / Web / TUI 비교](README.md)
- [피어 네트워크](../peer-network.md) — 게이트웨이가 로봇에 붙는 방법, 토큰
- [엔진 개념](../engine/README.md) — 토픽·서비스·액션·QoS
- [시뮬레이터](../simulator/README.md) — 웹 뷰어로 볼 데모

## 소스 위치

- `viz/web/main.cpp` — `srf_viz_web`
- `viz/web/include/srf/viz_web/` — `viz_web.hpp`(VizWeb, VizWebOptions), `viz_web_cli.hpp`, `viz_web_plugins.hpp`, `context_link.hpp`, `web_rpc.hpp`, `http_server.hpp`, `websocket.hpp`
- `viz/web/core/` — 구현 (`viz_web.cpp` 기본 토픽 목록, `web_rpc.cpp` 기본 RPC, `http_server.cpp` 캐시·솎기)
- `viz/web/www/` — `index.html`, `app.js`(host API), `style.css`, `plugins/*.js`
- `engine/include/srf/net/net_protocol.hpp` — 프레임 타입·kind 번호
