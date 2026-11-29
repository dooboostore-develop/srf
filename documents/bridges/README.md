# 브리지 (bridges)

SRF 엔진은 다른 미들웨어를 **모릅니다**. 다른 세상과 이어야 할 때만, 그 세상의 라이브러리를 링크한 "브리지"를 붙입니다. 브리지를 안 쓰면 그 의존성도 빌드에 들어가지 않습니다.

| 브리지 | 한 줄 요약 | 문서 |
|---|---|---|
| ROS 2 | SRF 토픽·서비스·액션 ↔ ROS 2 (rviz2, nav2, `ros2 topic` …) | [ros2.md](ros2.md) |

```mermaid
flowchart LR
  subgraph SRF["SRF 앱 (ROS 없음)"]
    N["노드들"]
  end
  subgraph B["브리지 (rclcpp 링크)"]
    R["Ros2Bridge<br/>srf::Extension"]
  end
  subgraph ROS["ROS 2 세상"]
    RV["rviz2"]
    NV["nav2"]
    CLI["ros2 topic / service"]
  end
  N <-- "같은 프로세스 (Extension)<br/>또는 PeerNetwork(TCP)" --> R
  R <-- "DDS" --> RV & NV & CLI
```

## 언제 쓰나

- 이미 있는 ROS 2 도구(rviz2, rosbag2, Foxglove ROS 연결)로 SRF 로봇을 보고 싶을 때
- ROS 2 패키지(nav2 등)와 SRF 노드를 섞어 쓸 때
- 로봇은 ROS 없이 가볍게 두고, PC 쪽에서만 ROS 2 와 이을 때 (독립 프로세스 모드)

ROS 2 가 필요 없으면 브리지도 필요 없습니다. SRF 끼리는 [피어 네트워크](../peer-network.md)로 바로 붙고, 화면은 [viz](../viz/README.md), 녹화는 [srf bag](../tools/bag.md)이 있습니다.

## 관련 문서

- [ROS 2 브리지 자세히](ros2.md)
- [엔진 개념 — Extension, 토픽, QoS](../engine/README.md)
- [피어 네트워크](../peer-network.md)

## 소스 위치

- `bridges/ros2/` — `srf::ros2_bridge` 라이브러리, `srf_ros2_bridge_node`, 테스트
