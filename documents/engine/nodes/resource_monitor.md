# resource_monitor — 장비 자원 상태

이 장비(와 이 프로세스)의 **CPU · RAM · swap · 온도 · load · GPU** 를 주기적으로 `diagnostics` 로 낸다. 센서·로봇 상태가 같은 토픽에 각자 내는 것과 같은 방식이라 viz 의 Diagnostics 탭에도 그대로 보이고, 전용 화면은 viz 의 `resources` 플러그인(web · TUI · Qt)이다.

```cpp
#include "srf/nodes/resource_monitor.hpp"
srf::nodes::ResourceMonitor monitor(context, "diagnostics", /*period=*/1.0);
```

| | |
|---|---|
| 노드 이름 | `resource_monitor` |
| 발행 | `diagnostics` (DiagnosticArray) — 항목 이름 `Resources`, `hardware_id` = 호스트 이름 |
| 주기 | 생성자 인자 (기본 1 s). GPU 는 5번에 한 번 |
| 수준 | WARN: CPU ≥ 90 % 또는 RAM ≥ 90 % 또는 온도 ≥ 80 °C. 메시지는 `cpu 45% mem 62% 67C` |

## 값 (`status.values`)

`cpu_percent` · `cpu_cores_percent`(`"12,40,…"`) · `process_cpu_percent`(코어 1개 = 100, 스레드가 여럿이면 100 을 넘는다) · `process_rss_mb` · `mem_percent` · `mem_used_mb` · `mem_total_mb` · `swap_used_mb` · `swap_total_mb` · `load_avg`(`"1분 5분 15분"`) · `temperature_c`(thermal zone 중 최고) · `gpu_name` · `gpu_percent` · `gpu_mem_used_mb` · `gpu_mem_total_mb` · `gpu_temperature_c`

없는 값은 키가 빠진다 (swap 없음, GPU 없음 …). 첫 샘플은 CPU 를 비교할 이전 값이 없어 `cpu_*` 가 빠진다.

## 읽는 쪽

`srf::nodes::parse_resources(const msgs::DiagnosticArray&)` 가 `Resources` 항목을 `ResourceSample` 로 읽는다 (TUI · Qt 플러그인이 같이 쓴다. web 은 JS 로 같은 키를 읽는다).

## 한계

- **Linux 전용**이다 — `/proc/stat`, `/proc/meminfo`, `/proc/self/*`, `/sys/class/thermal` 을 읽는다. 다른 OS 에서는 값이 비어 나온다.
- **GPU 는 NVIDIA 만** (`nvidia-smi` 를 띄워 읽는다). 처음 한 번 실패하면 다시 시도하지 않는다 (GPU 를 나중에 꽂으면 재시작).
- Raspberry Pi 의 쓰로틀링 상태(`get_throttled`)는 아직 읽지 않는다.
- Qt Viz 는 `VizModel` 이 이름별 마지막 값을 들고 있어 노드가 죽어도 마지막 값이 남는다 (web 은 4초, TUI 는 4초 끊기면 "끊김"을 표시한다).
