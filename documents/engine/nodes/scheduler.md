# scheduler — 정해진 시각에 로봇에게 일 시키기 (cron)

> **한 줄 요약**: crontab처럼 "매일 9시", "평일 30분마다", "2026-12-01 14:00 한 번"에 맞춰 **String 액션에 goal을 보냅니다** (예: "분리수거해"). 액션이라 진행·결과·취소를 그대로 받아 회차 기록으로 남기고, 작업 목록(`schedule.yaml`)과 회차 로그(`<이름>.log`)를 파일에 저장해 다시 켜도 이어집니다.

## 언제 쓰나

- 로봇이 **사람 없이 정해진 시각에** 반복 작업(순찰, 청소, 분리수거, 충전)을 하게 하고 싶을 때.
- LLM·웹 UI에서 "매일 9시에 ○○ 해 줘"를 등록·수정·삭제·조회하게 하고 싶을 때 — 서비스가 모두 JSON 문자열이라 붙이기 쉽습니다.
- "지난주에 몇 번 실패했지?" 같은 **실행 기록**이 필요할 때.

## 동작 그림

```mermaid
flowchart LR
    UI["LLM · 웹 · 다른 노드"] -- "scheduler/add · update · remove<br/>list · history · run · cancel<br/>(String JSON)" --> S[scheduler]
    S -- "goal (String)<br/>action = 작업의 action<br/>(기본 coordinator/task)" --> A[작업 액션 서버]
    A -- "feedback · result" --> S
    S -- "scheduler/status<br/>(String JSON, 래치)" --> UI
    S <--> F[("directory/<br/>schedule.yaml<br/>작업이름.log")]
```

회차(run) 하나의 상태:

```mermaid
stateDiagram-v2
    [*] --> running: 때가 됨(schedule) / run 서비스(manual)
    [*] --> skipped: 때가 됐는데 같은 작업 앞 회차가 아직 running
    [*] --> failed: 액션 서버 없음 / goal 거절
    running --> done: Succeeded (결과 JSON이 실패가 아니면)
    running --> failed: Aborted·Rejected, 또는 결과 stage가 error·hold, ok=false
    running --> cancelled: Canceled, 결과 stage=cancelled, cancel·remove 서비스
    running --> timeout: timeout 초 넘음 (goal 취소)
    done --> [*]
    failed --> [*]
    cancelled --> [*]
    timeout --> [*]
    skipped --> [*]
```

1초 틱 한 번:

```mermaid
flowchart TD
    T["tick(지금 벽시계)"] --> R[돌고 있는 회차마다]
    R --> R1{액션이 끝났나?}
    R1 -- 예 --> R2[결과로 done/failed/cancelled 정하고 기록으로]
    R1 -- 아니오 --> R3{"timeout 초 넘었나?"}
    R3 -- 예 --> R4[goal 취소 · timeout 으로 기록]
    R --> J[켜진 작업마다]
    J --> J1{"cron이 이번 분에 맞고<br/>이번 분에 아직 안 보냈나?"}
    J1 -- 예 --> J2{앞 회차가 아직 도나?}
    J2 -- 예 --> SK[skipped 기록]
    J2 -- 아니오 --> ST["goal 보내기 · start 로그<br/>@at 이면 작업을 끔"]
    R2 & R4 & SK & ST --> C["바뀌었으면 status 발행 + schedule.yaml 저장"]
```

## 동작 원리

### 1. cron 문법

로컬 시각, **분 단위**입니다.

```
┌ 분   (0-59)
│ ┌ 시   (0-23)
│ │ ┌ 일   (1-31)
│ │ │ ┌ 월   (1-12)
│ │ │ │ ┌ 요일 (0-7, 0과 7 = 일요일)
* * * * *
```

| 칸 표기 | 뜻 | 예 |
|---|---|---|
| `*` | 전부 | `* * * * *` 매분 |
| `5` | 그 값 | `0 9 * * *` 매일 09:00 |
| `1-5` | 범위 | `0 9 * * 1-5` 평일 09:00 |
| `*/15` | 간격 | `*/15 * * * *` 15분마다 |
| `1-30/5` | 범위 안 간격 | `1-30/5 * * * *` 1, 6, 11, … 26분 |
| `5/15` | 그 값부터 끝까지 간격 | `5/15 * * * *` 5, 20, 35, 50분 |
| `1,15,30` | 목록 | `0 12 1,15 * *` 1일·15일 정오 |

- **일과 요일이 둘 다 `*`가 아니면** crontab처럼 "둘 중 하나라도 맞으면" 실행합니다. 한쪽이 `*`면 다른 쪽만 봅니다.
- 별칭: `@hourly`(`0 * * * *`), `@daily`·`@midnight`(`0 0 * * *`), `@weekly`(`0 0 * * 0`), `@monthly`(`0 0 1 * *`), `@yearly`·`@annually`(`0 0 1 1 *`).
- **한 번만**: `@at YYYY-MM-DD HH:MM` — 그 분에 한 번 보내고 작업을 `enabled=false`로 끕니다.
- 칸이 5개가 아니거나 범위 밖이면 `add`/`update`가 `"cron: …"` 오류로 거절합니다.
- `next_run`은 다음 분부터 1년 안에서 찾습니다 (없으면 빈 문자열).

### 2. 작업(job)과 회차(run)

- **작업** = `{name, cron, action, goal, enabled, timeout}`.
  - `name`: 로그 파일 이름이 되므로 **영문·숫자·`_`·`-`만** (`[A-Za-z0-9_-]`).
  - `action`: goal을 보낼 액션 이름 (기본 `default_action` 파라미터 = `coordinator/task`). 액션 타입은 **Goal·Feedback·Result 모두 `std_msgs/String`** 이어야 합니다.
  - `goal`: 보낼 문자열 (비면 거절). 보통 자연어 명령이나 JSON.
  - `timeout`: 초, 기본 3600.
- **회차** = 한 번 실행: `run_id`(계속 늘어나는 번호), `job`, `trigger`(`schedule`|`manual`), `state`, `started`, `finished`, `seconds`, `feedback`(마지막 진행), `result`.
- 같은 작업은 **동시에 하나만** 돕니다. 때가 됐는데 앞 회차가 돌고 있으면 그 회차는 `skipped`로 바로 기록합니다. `run` 서비스로 강제 실행할 때 돌고 있으면 오류입니다.
- 결과 판정: 액션 상태가 `Succeeded`여도 결과가 JSON 객체이고 `stage`가 `error`·`hold`이거나 `ok`가 `false`면 `failed`, `stage`가 `cancelled`면 `cancelled`로 봅니다 (coordinator가 결과를 `stage`로 알리는 것에 맞춤).

### 3. 영속 — `directory` 파라미터

비우면 아무것도 저장하지 않습니다. 주면:

```
<directory>/
├── schedule.yaml      ← 작업 목록 (추가·수정·삭제·@at 끄기 등 바뀔 때마다 바로)
├── morning_patrol.log ← 작업마다 회차 로그 (덧붙이기)
└── recycle.log
```

`schedule.yaml` ([`srf::yaml::save`](../README.md#srfutil-도우미)로 임시 파일 → 이름 바꾸기):

```yaml
# srf scheduler 작업 목록 — 추가·수정·삭제하면 바로 저장된다. 회차 기록은 같은 폴더의 <이름>.log
next_run_id: 13
jobs:
  - name: "recycle"
    cron: "0 9 * * *"
    action: "coordinator/task"
    goal: "분리수거해"
    enabled: true
    timeout: 3600
    created: "2026-11-29 10:00"
    created_epoch: 1795928400
```

`<이름>.log` — 한 줄 = `"YYYY-MM-DD HH:MM:SS <event> <json>"`:

| event | 언제 | 내용 |
|---|---|---|
| `start` | goal을 보냈을 때 | `run_id`, `trigger`, `action`, `goal` |
| `progress` | 피드백 JSON의 `stage`가 **바뀔 때만** (피드백은 수십 Hz일 수 있음) | `run_id`, `stage`, `feedback` |
| `end` | 회차가 끝날 때 (`skipped`·`failed`·`timeout` 포함) | 회차 전체 + `started_epoch`, `finished_epoch` |

```
2026-11-29 09:00:00 start {"run_id":12,"trigger":"schedule","action":"coordinator/task","goal":"분리수거해"}
2026-11-29 09:00:04 progress {"run_id":12,"stage":"navigating","feedback":{"stage":"navigating"}}
2026-11-29 09:07:31 end {"run_id":12,"job":"recycle","trigger":"schedule","state":"done",...}
```

**다시 켤 때**: `schedule.yaml`에서 작업을 읽고(cron이 틀린 작업은 경고 후 건너뜀), 폴더의 모든 `.log`에서 `end` 줄을 읽어 **기록을 되살립니다** — 지운 작업의 로그도 남아 있으면 포함됩니다. `run_id` 큰 것(최근)이 앞이고, `history_limit`개만 둡니다.

### 4. 상태 토픽

`<노드이름>/status`(래치)에 `list` 결과 + `history`(최근 20개)를 JSON으로, 무언가 바뀔 때마다 냅니다.

## 인터페이스

### 서비스 (모두 `std_msgs/String` JSON → `std_msgs/String` JSON)

성공하면 `{"ok": true, …}`, 실패하면 `{"ok": false, "error": "…"}`.

| 서비스 | 요청 | 응답 (성공 시) |
|---|---|---|
| `<노드이름>/add` | `{"name","cron","goal","action"?,"enabled"?,"timeout"?}` | `{"job": {...}}` |
| `<노드이름>/update` | `{"name", 바꿀 칸: "cron"·"goal"·"action"·"enabled"·"timeout"}` | `{"job": {...}}` |
| `<노드이름>/remove` | `{"name"}` (돌고 있으면 취소 후 삭제, 로그는 남음) | `{}` |
| `<노드이름>/list` | `{}` | `{"now", "jobs": [...], "running": [회차...]}` |
| `<노드이름>/history` | `{"name"?, "limit"?(기본 20)}` | `{"runs": [...]}` (돌고 있는 것 먼저, 그다음 최근 것부터) |
| `<노드이름>/run` | `{"name"}` 지금 강제 실행 | `{"run_id"}` |
| `<노드이름>/cancel` | `{"name"}` 돌고 있는 회차 취소 | `{}` |

작업 JSON: `name, cron, action, goal, enabled, timeout, created, next_run, running, last_state?, last_run?`.

### 토픽

| 방향 | 이름 | 타입 | QoS |
|---|---|---|---|
| 출력 | `<노드이름>/status` | `std_msgs/String` (JSON) | `QOS_LATCHED` |

### 부르는 액션

작업마다 `action` 이름의 `ActionClient<String, String, String>`.

### 파라미터

| 이름 | 타입 | 기본값 | 검증 | 설명 |
|---|---|---|---|---|
| `directory` | string | `""` | | 저장 폴더 (`""` = 저장 안 함, 생성 시 읽음) |
| `default_action` | string | `"coordinator/task"` | | `action`을 안 주면 쓸 액션 |
| `history_limit` | int | `200` | > 0 | 메모리에 둘 회차 수 |
| `tick_period` | double | `1.0` | ≥ 0 | 틱 주기 (초). `0`이면 타이머 없음 — 시험에서 `tick(t)`를 직접 부름 |

## 사용 예

```cpp
#include "srf/nodes/scheduler/scheduler.hpp"

nodes.push_back(std::make_unique<srf::nodes::Scheduler>(
    context, "scheduler",
    std::map<std::string, srf::ParamValue>{{"directory", std::string("artifacts/schedule")}}));
```

다른 노드에서 등록:

```cpp
const auto reply = call_service<srf::msgs::String, srf::msgs::String>(
    "scheduler/add",
    srf::msgs::String{R"({"name":"recycle","cron":"0 9 * * 1-5","goal":"분리수거해","timeout":1800})"});
auto json = srf::Json::parse(reply.data).value_or(srf::Json());
if (!json["ok"].as_bool()) logger().warn("등록 실패: %s", json["error"].as_string().c_str());
```

같은 프로세스에서 바로: `scheduler.call("list", srf::Json::object())`.

goal을 받는 쪽(작업 액션 서버) 예:

```cpp
srf::ActionServer<srf::msgs::String, srf::msgs::String, srf::msgs::String> task(
    context, "coordinator/task", [](auto& handle) {
      handle.publish_feedback(srf::msgs::String{R"({"stage":"navigating"})"});
      // ... 일하기, handle.is_cancel_requested() 확인 ...
      return srf::msgs::String{R"({"stage":"done"})"};
    });
```

## ROS 2 와 다른 점

- ROS 2에는 표준 스케줄러 노드가 없습니다 (보통 OS `cron`으로 `ros2 action send_goal`을 부름). SRF는 노드 안에서 액션 결과·진행·취소·시간 제한·건너뜀·기록까지 관리합니다.

## 주의 · 한계

- 시각은 **로컬 벽시계**(`std::time`)입니다. 시뮬레이션 시간(`Context::now()`)과 무관하며, 컴퓨터 시간대·시계를 따릅니다.
- 틱이 1초마다라 실행은 그 분의 첫 틱(최대 약 1초 늦게)에 일어납니다. 프로그램이 꺼져 있던 동안 놓친 시각은 나중에 실행하지 않습니다.
- "이번 분에 이미 보냄"(`last_fired`)은 파일에 저장하지 않으므로, 같은 분 안에 껐다 켜면 한 번 더 보낼 수 있습니다.
- `cancel`·`remove`는 액션 서버 응답을 기다리지 않고 바로 `cancelled`로 기록합니다. 서버가 실제로 멈췄는지는 서버 몫입니다.
- `goal`은 파일에 그대로 저장되므로 비밀 값을 넣지 마세요.

## 관련 문서

- [엔진 가이드: 액션](../README.md#액션) — Goal/Feedback/Result, 취소, 결과 timeout
- [map_catalog](map_catalog.md) — 같은 방식(파일 영속)의 다른 노드

## 소스 위치

- [`engine/include/srf/nodes/scheduler/scheduler.hpp`](../../../engine/include/srf/nodes/scheduler/scheduler.hpp)
- [`engine/core/nodes/scheduler/scheduler.cpp`](../../../engine/core/nodes/scheduler/scheduler.cpp)
- [`engine/include/srf/nodes/scheduler/cron.hpp`](../../../engine/include/srf/nodes/scheduler/cron.hpp) · [`cron.cpp`](../../../engine/core/nodes/scheduler/cron.cpp)
- 테스트: [`engine/tests/test_scheduler.cpp`](../../../engine/tests/test_scheduler.cpp)
