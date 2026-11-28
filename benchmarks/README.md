# SRF 성능 — 재현 가능한 숫자로

SRF는 "ROS 2보다 빠르다"를 말로 하지 않습니다. **같은 기계, 같은 컨테이너, 같은 시나리오**에서 직접 재고, 그 코드와 결과를 이 저장소에 함께 둡니다. 누구나 명령 하나로 다시 잴 수 있고, SRF가 지는 항목도 표에 그대로 남깁니다.

## 한 줄로 다시 재기

```bash
./benchmarks/compare.sh            # SRF vs ROS 2 (공식 ros:lyrical 이미지 안에서 둘 다 빌드해 차례로 실행)
./benchmarks/compare.sh --quick    # 짧게 (1~2분)
ROS_IMAGE=ros:jazzy ./benchmarks/compare.sh
```

결과는 `benchmarks/results/<날짜>-<이미지>/`에 남습니다: `srf.json`, `ros2.json`, `results.md`(아래 표), `env.md`(CPU·커널·컴파일러).

SRF만 잴 때:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --target srf_perf -j
./build/engine/srf_perf                 # 전부
./build/engine/srf_perf --filter net.   # 네트워크만
./build/engine/srf_perf --json out.json
python3 benchmarks/compare.py new.json old.json --labels "변경 후,변경 전"   # 내 변경의 전후 비교
```

## 결과 (SRF vs ROS 2 Lyrical)

| 시나리오 | 단위 | SRF | ROS 2 | SRF가 |
|---|---|---:|---:|---:|
| `net.rtt_64B` | us | 55.00 (p99 142.4) | 225.96 (p99 392.4) | 4.1× 빠름 |
| `net.rtt_1KiB` | us | 56.25 (p99 99.1) | 334.17 (p99 587.3) | 5.9× 빠름 |
| `net.rtt_64KiB` | us | 202.92 (p99 308.7) | 285.50 (p99 401.9) | 1.4× 빠름 |
| `net.rtt_1MiB` | us | 1850.96 (p99 2708.4) | 2055.17 (p99 12208.1) | 1.1× 빠름 |
| `net.rtt_64B_under_camera` | us | 310.17 (p99 6285.8) | — | — |
| `net.throughput_1KiB` | Mmsg/s | 0.90 | 0.00172 | 524.5× 빠름 |
| `net.throughput_64KiB` | Mmsg/s | 0.031 | 0.0026 | 11.9× 빠름 |
| `net.rpc_rtt` | us | 70.17 (p99 119.4) | 153.00 (p99 228.8) | 2.2× 빠름 |
| `intra.publish_deliver` | ns/msg | 130.21 | 1664.27 | 12.8× 빠름 |
| `intra.throughput_pool4` | Mmsg/s | 4.16 | 0.24 | 17.7× 빠름 |
| `intra.publish_deliver_recording` | ns/msg | 326.22 | — | — |
| `intra.publish_parallel4` | Mmsg/s | 20.65 | — | — |
| `intra.rtt_pool4` | us | 32.21 (p99 59.9) | 46.04 (p99 101.8) | 1.4× 빠름 |
| `codec.encode_scan_360` | ns/msg | 644.74 | — | — |
| `codec.decode_scan_360` | ns/msg | 715.27 | — | — |
| `codec.encode_odom` | ns/msg | 154.26 | — | — |
| `intra.fanout_1MiB_x10` | us/msg | 1.19 | 8.37 | 7.0× 빠름 |
| `intra.fanout_1MiB_x10_reuse` | us/msg | 1.13 | — | — |
| `timer.jitter_100Hz` | us | 134.54 (p99 7026.4) | 839.08 (p99 7866.8) | 6.2× 정확 |
| `timer.jitter_1kHz` | us | 31.92 (p99 2965.3) | 52.92 (p99 3662.8) | 1.7× 정확 |
| `timer.jitter_1kHz_pool4` | us | 81.38 (p99 3477.0) | 57.42 (p99 4527.2) | 0.7× 부정확 |
| `tf.lookup` | ns/op | 444.54 | — | — |
| `sim.lidar_360` | us/scan | 45.85 | — | — |

- 지연은 p50(괄호 안 p99), 단위 us. 처리량은 Mmsg/s(초당 백만 메시지). "SRF가" 열은 SRF가 몇 배 빠른지(타이머는 몇 배 정확한지)입니다.
- 환경: 이미지: ros:lyrical (ROS_DISTRO=lyrical) · CPU: 10 cores, aarch64, kernel 7.0.14-linuxkit · 컴파일러: c++ (Ubuntu 15.2.0-16ubuntu1) 15.2.0 · Docker Desktop on macOS (Apple Silicon) · 원본: [`results/20261128-204149-ros-lyrical`](results/20261128-204149-ros-lyrical/)

## 시나리오 — 무엇을, 어떻게

두 프로그램(`engine/benchmarks/perf.cpp`, `benchmarks/ros2/ros2_perf.cpp`)은 같은 이름의 시나리오를 같은 방법으로 잽니다. ROS 2 쪽은 흔히 쓰는 **빠른 설정**으로 맞췄습니다: 프로세스 안은 intra-process comms, 프로세스 사이는 기본 RMW(Lyrical: `rmw_fastrtps_cpp`, 같은 호스트는 공유 메모리).

| 시나리오 | 내용 | SRF 구성 | ROS 2 구성 |
|---|---|---|---|
| `intra.publish_deliver` | 작은 메시지(Twist) 발행 → 같은 프로세스 구독자 전달까지, 메시지당 시간 | inline 실행기, `Publisher` 손잡이 | intra-process, SingleThreadedExecutor (깊이 1000 안에서 묶어 발행 후 spin) |
| `intra.publish_deliver_recording` | 위와 같고 bag Recorder를 켠 상태 (녹화 비용, 버린 수) | inline + Recorder | — |
| `intra.throughput_pool4` | 워커 4개로 전부 전달되는 처리량 | 워커 풀 4 | MultiThreadedExecutor(4), Reentrant 그룹 |
| `intra.publish_parallel4` | 스레드 4개가 각자 자기 토픽에 동시에 발행 (락 경합) | inline, 스레드마다 자기 메시지 | — |
| `intra.rtt_pool4` | 두 노드 ping-pong 왕복 지연 | 워커 풀 4 (노드마다 직렬 줄) | MultiThreadedExecutor(4), intra-process |
| `intra.fanout_1MiB_x10` | 1 MiB 이미지를 구독자 10개에게. 발행마다 새 메시지, **만드는 시간은 빼고** 전달만 | inline | intra-process, `ConstSharedPtr` 콜백 |
| `intra.fanout_1MiB_x10_reuse` | 같은 1 MiB 메시지를 다시 발행 (SRF만 가능: `shared_ptr<const T>` 그대로) | inline | — (API상 불가) |
| `timer.jitter_100Hz` / `_1kHz` | 주기 오차 \|실제 간격 − 주기\| | 단일 스레드 | wall timer, SingleThreadedExecutor |
| `timer.jitter_1kHz_pool4` | 워커 풀에서의 주기 오차 | 워커 풀 4 | MultiThreadedExecutor(4) |
| `net.rtt_<크기>` | **두 프로세스**(fork) 사이 ping → 에코 → pong 왕복. 64 B ~ 1 MiB | PeerNetwork (TCP loopback) | 기본 RMW, reliable, KEEP_ALL |
| `net.throughput_<크기>` | 손실 없이 보낼 수 있는 처리량 (받은 개수 / 걸린 시간) | KEEP_ALL | reliable, KEEP_ALL |
| `net.rpc_rtt` | 서비스 호출 왕복 (SetBool) | PeerNetwork RPC | `std_srvs/SetBool`, async + future |
| `net.rtt_64B_under_camera` | 1 MiB 이미지를 10 fps로 보내는 중에 64 B 명령 왕복 (큰 메시지에 명령이 막히는지) | PeerNetwork, 같은 연결 | — (아직 없음) |
| `codec.encode_scan_360` 등 | 원격 전송 직렬화 비용 (LaserScan 360, Odometry) | `topic_codec` | — |
| `tf.lookup`, `sim.lidar_360` | SRF 참고 지표 (TF 조회, 시뮬레이터 라이다 360광선) | — | — |

## 읽을 때 알아 둘 것 (투명성)

- **Docker on macOS 숫자입니다.** 위 표는 맥의 Docker Desktop(리눅스 VM) 안에서 잰 값입니다. 절대값은 실제 리눅스 기기보다 나쁘고 흔들립니다. 같은 조건에서의 **상대 비교**로 읽어 주세요. 실제 기기(예: Raspberry Pi)에서 `compare.sh`를 돌리면 그 기기의 숫자가 나옵니다.
- **실행마다 흔들리는 항목**: `timer.jitter_1kHz_pool4`는 이번 실행에서 SRF가 졌지만(81 vs 57 us) 직전 실행에서는 이겼습니다(17 vs 109 us). `codec.*`은 컨테이너(GCC, Linux)와 맥 네이티브(clang) 값이 크게 다릅니다(scan 인코딩 645 ns vs 95 ns) — 플랫폼 간 비교가 아니라 같은 플랫폼의 전후 비교로 읽어 주세요.
- **타이머 p99/max는 OS 몫입니다.** VM·데스크톱 OS에서는 수 ms 튐이 양쪽 모두에 있습니다. p50이 프레임워크 차이를 더 잘 보여 줍니다. 단일 스레드 1 kHz는 실행마다 SRF와 ROS 2가 엎치락뒤치락합니다 (차이가 잡음 수준).
- **ROS 2 네트워크 처리량은 기본 설정 그대로입니다.** reliable KEEP_ALL로 몰아 보내면 Fast DDS 기본 흐름 제어·재전송 복구 때문에 매우 느려집니다. Fast DDS XML 튜닝(히스토리 메모리, heartbeat 주기, 공유 메모리 세그먼트 크기)으로 좋아질 여지가 있지만, 여기서는 **설치한 그대로**를 잽니다. 받는 쪽은 기대 개수에 닿거나 5초 동안 새 메시지가 없을 때 답합니다 (DDS 복구 시간보다 길게).
- **ROS 2의 강점도 있습니다.** DDS는 세밀한 QoS(deadline, liveliness), UDP·멀티캐스트 전송, 다양한 언어 바인딩을 줍니다. SRF는 TCP 피어 연결(+ 같은 네트워크 UDP 알림으로 자동 발견), 필요한 QoS만, C++ 하나로 단순함을 고릅니다. 로봇 수백 대가 서로 다 붙는 규모에서는 TCP 전부 연결(N²)이 DDS보다 불리합니다.
- 시나리오가 더 필요하거나 측정이 불공정하다고 보이면 두 파일을 같이 고쳐 주세요. 같은 이름 = 같은 측정이 규칙입니다.

## 최적화 기록

같은 조건(맥 네이티브, 여러 번 실행)에서 잰 변경 전후입니다.

| 변경 | 지표 | 전 | 후 |
|---|---|---|---|
| 피어 보내기 큐: QoS 지키며 버리기 + KEEP_ALL은 backpressure | `net.throughput_1KiB` 전달률 | **10.6%** (21k/200k, 나머지 유실) | **100%** |
| 〃 | `net.throughput_64KiB` 전달률 | **18.5%** | **100%** (4.5 GB/s) |
| 쓰기: 쌓인 프레임을 `sendmsg` 한 번에 (최대 256개) | `net.throughput_1KiB` | 0.22 Mmsg/s | 1.3 Mmsg/s |
| 읽기: 버퍼 하나로 여러 프레임, 큰 페이로드는 버퍼 없이 바로 (복사 1번 제거) | `net.rtt_1MiB` p50 | 495 us | 413~460 us |
| 큐가 비고 드문드문 오는 작은 프레임은 발행 스레드가 논블로킹으로 직접 전송 | `net.rtt_64B` p50 | 41.5 us | 34 us |
| 짧은 타이머 콜백은 스케줄러 스레드에서 바로 (노드 줄이 비어 있을 때) | `timer.jitter_1kHz` 워커 풀 p50 | 17.8 us | ≈ 단일 스레드와 같음 (9~15 us) |
| 타이머 2단계 대기 (마감 2 ms 전에 깨어 남은 구간을 짧게) | `timer.jitter_100Hz` p50 | 550~630 us | 135~180 us |
| 숫자 배열(float/double)을 원소마다가 아니라 memcpy 한 번으로 (리틀엔디언 호스트) | `codec.encode_scan_360` | 1410~1500 ns | 94~98 ns |
| 〃 | `codec.decode_scan_360` | 517~524 ns | 161~164 ns |
| 〃 | `codec.encode_odom` (공분산 2×36) | 323~329 ns | 52~58 ns |
| 토픽(채널)마다 락 + 발행 훅은 불변 목록을 원자 교체 (전역 락 제거) | `intra.publish_parallel4` (4스레드, 각자 토픽) | 5.1~5.4 Mmsg/s | 19~44 Mmsg/s |
| 〃 (단일 스레드 비용) | `intra.publish_deliver` | 100~102 ns | 104~107 ns (차이 없음) |
| 실행기: 잠든 워커가 있을 때만 깨움 | `intra.rtt_pool4` p50 / p99 | 4.5 / 16~21 us | 4.4 / 15~20 us (잡음 수준) |

- 맥 데스크톱(브라우저·IDE가 도는 상태, load 5~8)에서 3~5번 잰 범위입니다. 병렬 발행은 코어 배정에 따라 실행마다 크게 갈립니다.
- 병렬 발행을 처음 잴 때는 네 스레드가 **같은 메시지 객체**를 보내 `shared_ptr` 참조 수 경합이 락 개선을 가렸습니다 (2.9 Mmsg/s). 실제 쓰임처럼 스레드마다 자기 메시지를 보내도록 시나리오를 고쳤습니다.

### 검사 (sanitizer)

`-DSRF_SANITIZE=thread` / `address,undefined`로 코어·bag 테스트를 돌립니다 (CI에서 매번). 이번에 찾아 고친 것:

| 도구 | 찾은 것 | 결과 |
|---|---|---|
| TSan | 인증 실패로 끊긴 피어의 스레드 손잡이를 정리 스레드와 시작 스레드가 같이 만짐 → `std::terminate` (로봇이 죽을 수 있음) | 손잡이를 뮤텍스로, `join_threads()` |
| TSan | 종료 중 listen 소켓 번호를 쓰는 동안 accept 스레드가 읽음 | 종료 순서 정리, accept는 `poll` 대기 |
| TSan | 제어 `StateInterface`/`CommandInterface` 값을 제어 루프와 다른 스레드가 같이 읽고 씀 | `std::atomic<double>` |
| TSan | 테스트가 구독 콜백 밖에서 메시지를 읽음 (테스트 코드) | atomic으로 |
| UBSan | 빈 배열을 `memcpy(nullptr, ..., 0)` | 0개면 건너뜀 |

## 느린 링크에서 큰 메시지와 명령

TCP 연결 하나에서는 먼저 넣은 바이트가 먼저 나갑니다. 1 MiB 카메라 프레임이 보내는 중이면 그 뒤의 64 B 명령은 기다립니다. 루프백(수 GB/s)에서는 안 보이지만 Wi-Fi·느린 링크에서는 드러납니다. `net.rtt_64B_under_camera`가 이걸 잽니다: 1 MiB 이미지를 10 fps로 보내는 중에 64 B ping 왕복.

리눅스 컨테이너에서 루프백을 100 Mbps로 묶어(`ip link set lo mtu 1500; tc qdisc add dev lo root tbf rate 100mbit burst 32kb latency 100ms`) 잰 값입니다 (`srf_perf --filter net.rtt --quick`).

| 설정 | `net.rtt_64B` p50 | `net.rtt_1MiB` p50 | 카메라 중 명령 p50 | 카메라 중 명령 p99 |
|---|---:|---:|---:|---:|
| 조각 끔, OS 송신 버퍼 (기본) | 76 us | 179 ms | 0.15 ms | **87 ms** |
| 조각 켬, OS 송신 버퍼 | 77 us | 179 ms | 0.15 ms | 87 ms |
| 조각 켬, `socket_send_buffer = 256 KiB` | 88 us | 179 ms | 26 ms | 53 ms |
| 조각 켬, `socket_send_buffer = 128 KiB` | 89 us | 179 ms | 19 ms | **30 ms** |

- 128 KiB 넘는 프레임은 64 KiB 조각으로 나눠 보내고, 조각 사이에 작은 프레임(명령)이 끼어듭니다 (`fragment_threshold`). 하지만 **OS 송신 버퍼에 이미 들어간 바이트는 못 앞지르므로**, 조각만으로는 차이가 없습니다. 송신 버퍼를 줄여야(`socket_send_buffer`) 최악(p99)이 87 → 30 ms로 줄어듭니다.
- 대가: 버퍼를 줄이면 카메라 중 명령의 **중앙값은 오히려 나빠지고**(0.15 → 19 ms, 최악을 고르게 펴는 셈), 카메라가 없을 때 명령 왕복도 조금 늘며(76 → 89 us), 빠른 링크(루프백)의 큰 메시지 처리량이 떨어집니다. 그래서 **기본값은 둘 다 꺼짐**이고, 느린 링크에서 큰 토픽과 명령을 같이 쓰면 `fragment_threshold`와 `socket_send_buffer`를 **같이** 켭니다.
- 조각만 켜 두면 손해입니다: 리눅스 컨테이너(ros:lyrical)에서 `net.rtt_1MiB` p50이 조각 끔 1.57~1.77 ms → 조각 켬 2.48~2.56 ms (3번씩). 처음엔 조각을 기본으로 켰다가 이 측정을 보고 껐습니다.
- 근본 해결(큰 토픽 전용 연결 분리)은 다음 작업 후보입니다.

## 추가 벤치

- `srf_nav2_bench`: 내비게이션 알고리즘(계획기·제어기) 단독 성능.
