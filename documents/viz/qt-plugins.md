# viz/qt/plugins

코어 Viz 패널은 `VizWindow`에 하드코딩되지 않는다. 필요한 플러그인만 골라 붙인다.

구현됨:

- `teleop` — 주행 방향 패드 + 속도 + 도크 포커스에서 W/A/S/D 전달
- `slam` — SLAM start/stop, map 목록 로드/저장/삭제/unload, collision 토글
- `navigation` — 2D Pose Estimate, 2D Goal Pose, Multi Goal/Send/Clear/Cancel, Preview/Go
- `manipulator` — 관절 슬라이더, 그리퍼, Torque/STOW/HOME/E-STOP/Reset
- `resources` — 장비의 CPU(코어별)·RAM·swap·GPU·VRAM 막대, 온도, 이 프로세스 CPU·RSS (`diagnostics` 의 `Resources` 항목 = `resource_monitor` 노드). 기본 켜짐. 파싱은 코어의 `srf::nodes::parse_resources()` 를 TUI 와 같이 쓴다

프로젝트 전용 패널(팔 동작 계획, 학습 제어기 등)은 프로젝트 쪽에서 같은 레지스트리로 추가한다.

쓰는 법:

```cpp
srf::viz::VizPluginRegistry registry;
srf::viz::register_core_plugins(registry, {"slam", "navigation"});
registry.add("my_plugin", [] { return std::make_unique<MyPlugin>(); });

srf::viz::VizOptions options;
bool help = false;
std::string error;
srf::viz::parse_viz_options(argc, argv, defaults, options, help, error);

srf::viz::Viz viz(std::move(options), std::move(registry));
return viz.run();
```

`VizWindow`은 고정 프레임/Follow/Reset/Displays/Topics/TF 같은 **기반 UI만** 만든다.
SLAM/지도, 목표, 텔레옵, 팔 패널은 전부 플러그인이다.
`Viz`는 Context/Window/플러그인 로드/타이머/스크린샷/종료를 소유하고,
`main.cpp`는 외부 파라미터만 `VizOptions`로 넘긴다.
