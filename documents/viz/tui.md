# viz/tui — 터미널 뷰어

SSH로 로봇에 들어가서도, 데스크톱이 없는 기기에서도 쓰는 뷰어입니다. [FTXUI](https://github.com/ArthurSonzogni/FTXUI) 위에 탭을 올리고, **탭은 전부 플러그인**입니다. 구조는 `viz/qt`(IVizPlugin/VizHost)와 같습니다.

```bash
./build/viz/tui/srf_viz_tui --robot 127.0.0.1:9000 [--token T] [--plugins topics,log]
```

| 키 | |
|---|---|
| `1`~`9` · 마우스 | 탭 고르기 |
| 화살표 · Enter · 휠 | 탭 안에서 이동 |
| `q` · Ctrl+C | 종료 (엔진 로그는 도는 동안 `$TMPDIR/srf_viz_tui.log`로 간다) |

## 코어 플러그인

| id | 탭 | 하는 일 |
|---|---|---|
| `topics` | 토픽 | 로봇의 토픽 목록. 고른 **하나만** 구독해서 주기·크기·개수·내용(JSON)을 보여 준다. 전부 구독하지 않으므로 카메라·지도가 링크를 채우지 않는다 |
| `teleop` | 주행 | `w/s` 속도 · `a/d` 회전 · 스페이스 정지. `cmd_vel_teleop`(twist_mux teleop 우선순위)로 0.1초마다 |
| `log` | 로그 | `rosout` 최근 1000줄. `d/i/w/e`로 전부/INFO+/WARN+/ERROR+ |
| `resources` | 자원 | 장비의 CPU·코어별·RAM·swap·GPU·VRAM 게이지와 온도, 이 프로세스 CPU·RSS, 최근 60초 블록 그래프. `diagnostics` 의 `Resources` 항목(`resource_monitor` 노드)을 읽는다 |

## 플러그인 만들기

```cpp
#include <ftxui/component/component.hpp>
#include "srf/msgs.hpp"
#include "srf/node.hpp"
#include "srf/viz_tui/tui_plugin.hpp"

class SpeedPlugin final : public srf::viz_tui::TuiPlugin {
 public:
  SpeedPlugin() : TuiPlugin({"speed", "속도"}) {}
  void initialize(srf::viz_tui::TuiHost& host) override {
    // 구독 콜백은 실행기 스레드에서 온다 → 화면과 같이 쓰는 값은 atomic/뮤텍스로.
    host.node().subscribe<srf::msgs::Odometry>("odom", [speed = speed_](const srf::msgs::Odometry& odom) {
      *speed = odom.twist.twist.linear.x;
    });
    host.add_tab("속도", ftxui::Renderer([speed = speed_] {  // 화면은 0.1초마다 다시 그려진다
      return ftxui::text(" " + std::to_string(speed->load()) + " m/s");
    }));
  }

 private:
  std::shared_ptr<std::atomic<double>> speed_ = std::make_shared<std::atomic<double>>(0.0);
};
```

- `host.node()`로 만든 구독·타이머는 화면을 닫을 때 코어가 정리합니다. 직접 만든 것(`TopicType::subscribe` 등)은 `shutdown()`에서 끊습니다.
- 키를 받으려면 `ftxui::CatchEvent`로 감싸거나 `ComponentBase`를 상속해 `OnEvent`/`OnRender`를 구현합니다 (`plugins/teleop_plugin.cpp`). 탭이 안 쓴 키만 전역(`q`, `1`~`9`)으로 갑니다.
- 그림이 필요하면 FTXUI `canvas`(점자 문자로 픽셀)로 지도·스캔도 그릴 수 있습니다.

### 프로젝트 앱에 넣기

`viz/qt`와 같이 프로젝트가 자기 `main`을 갖고, 코어 플러그인 + 자기 플러그인을 registry에 넣습니다.

```cpp
srf::viz_tui::TuiPluginRegistry registry;
srf::viz_tui::register_core_tui_plugins(registry);
registry.add("speed", [] { return std::make_unique<SpeedPlugin>(); });
// ... srf::App app(nullptr, network);
return srf::viz_tui::VizTui(options, std::move(registry), app.context()).run();
```

```bash
cmake -S srf -B build -DSRF_VIZ_TUI_PROJECT_DIR=/path/to/my-ws/viz/tui   # 그 폴더의 CMakeLists.txt가 앱을 만든다
```

```cmake
# my-ws/viz/tui/CMakeLists.txt
add_executable(my_viz_tui main.cpp speed_plugin.cpp)
target_link_libraries(my_viz_tui PRIVATE srf::viz_tui_plugins)
```
