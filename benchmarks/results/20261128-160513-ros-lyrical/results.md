| 시나리오 | 단위 | SRF | ROS 2 | SRF가 |
|---|---|---:|---:|---:|
| `net.rtt_64B` | us | 54.21 (p99 96.5) | 244.67 (p99 421.9) | 4.5× 빠름 |
| `net.rtt_1KiB` | us | 55.88 (p99 92.4) | 341.88 (p99 621.8) | 6.1× 빠름 |
| `net.rtt_64KiB` | us | 201.29 (p99 305.0) | 284.29 (p99 446.6) | 1.4× 빠름 |
| `net.rtt_1MiB` | us | 1588.21 (p99 2220.4) | 2062.54 (p99 13871.8) | 1.3× 빠름 |
| `net.throughput_1KiB` | Mmsg/s | 0.97 | 0.0021 | 460.3× 빠름 |
| `net.throughput_64KiB` | Mmsg/s | 0.0309 | 0.00258 | 12.0× 빠름 |
| `net.rpc_rtt` | us | 69.58 (p99 138.3) | 154.25 (p99 251.5) | 2.2× 빠름 |
| `intra.publish_deliver` | ns/msg | 129.34 | 1673.43 | 12.9× 빠름 |
| `intra.throughput_pool4` | Mmsg/s | 4.39 | 0.26 | 16.7× 빠름 |
| `intra.rtt_pool4` | us | 33.42 (p99 61.7) | 44.08 (p99 79.6) | 1.3× 빠름 |
| `intra.fanout_1MiB_x10` | us/msg | 1.25 | 8.18 | 6.6× 빠름 |
| `intra.fanout_1MiB_x10_reuse` | us/msg | 1.15 | — | — |
| `timer.jitter_100Hz` | us | 166.21 (p99 5434.2) | 742.33 (p99 4855.3) | 4.5× 정확 |
| `timer.jitter_1kHz` | us | 29.50 (p99 2451.9) | 46.12 (p99 4390.2) | 1.6× 정확 |
| `timer.jitter_1kHz_pool4` | us | 18.54 (p99 3314.3) | 59.17 (p99 4812.4) | 3.2× 정확 |
| `tf.lookup` | ns/op | 451.31 | — | — |
| `sim.lidar_360` | us/scan | 44.13 | — | — |
