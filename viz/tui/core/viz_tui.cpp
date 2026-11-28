#include "srf/viz_tui/viz_tui.hpp"

#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <sstream>
#include <thread>

#include "srf/context.hpp"
#include "srf/node.hpp"
#include "srf/util/args.hpp"
#include "srf/util/strings.hpp"

namespace srf::viz_tui {

namespace {

class Host final : public TuiHost {
 public:
  explicit Host(Context& context) : context_(context), node_(context, "viz_tui") {}
  Context& context() override { return context_; }
  Node& node() override { return node_; }
  void add_tab(const std::string& title, ftxui::Component tab) override {
    titles.push_back(title);
    tabs.push_back(std::move(tab));
  }

  std::vector<std::string> titles;
  ftxui::Components tabs;

 private:
  Context& context_;
  Node node_;
};

// 탭이 먼저 키를 받고, 탭이 안 쓴 키만 전역(q, 1~9)으로 처리한다.
class Shell final : public ftxui::ComponentBase {
 public:
  Shell(Host& host, Context& context, std::string robot, std::function<void()> quit)
      : host_(host), context_(context), robot_(std::move(robot)), quit_(std::move(quit)) {
    bar_ = ftxui::Toggle(&host_.titles, &selected_);
    Add(ftxui::Container::Vertical({bar_, ftxui::Container::Tab(host_.tabs, &selected_)}));
  }

  ftxui::Element OnRender() override {
    using namespace ftxui;
    const auto* network = context_.peer_network();
    const bool connected = network != nullptr && !network->peer_endpoints().empty();
    auto header = hbox({
        text(" srf ") | bold | inverted,
        text(connected ? " ● 연결됨 " : " ○ 연결 안 됨 ") | color(connected ? Color::Green : Color::Red),
        text(robot_) | dim,
        filler(),
        text("1-9 탭 · q 종료 ") | dim,
    });
    return vbox({header, bar_->Render(), separator(), host_.tabs[selected_]->Render() | flex});
  }

  bool OnEvent(ftxui::Event event) override {
    if (ComponentBase::OnEvent(event)) {
      return true;
    }
    if (event == ftxui::Event::Character('q')) {
      quit_();
      return true;
    }
    if (event.is_character() && event.character().size() == 1) {
      const int index = event.character()[0] - '1';
      if (index >= 0 && index < 9 && index < static_cast<int>(host_.tabs.size())) {
        selected_ = index;
        return true;
      }
    }
    return false;
  }

 private:
  Host& host_;
  Context& context_;
  std::string robot_;
  std::function<void()> quit_;
  ftxui::Component bar_;
  int selected_ = 0;
};

}  // namespace

bool parse_viz_tui_options(int argc, char** argv, VizTuiOptions& options, bool& help, std::string& error) {
  help = false;
  try {
    const srf::Args args(argc, argv);
    if (args.help()) {
      std::printf(
          "usage: %s [--robot HOST:PORT] [--token TOKEN] [--plugins a,b]\n"
          "  탭: 1~9 · 탭 안: 화살표/Enter/마우스 · 종료: q\n",
          argv[0]);
      help = true;
      return true;
    }
    if (const auto robot = args.value("--robot")) {
      const std::size_t colon = robot->rfind(':');
      options.robot_host = robot->substr(0, colon);
      if (colon != std::string::npos) {
        const long long port = srf::strings::to_int(robot->substr(colon + 1)).value_or(0);
        if (port <= 0 || port > 65535) {
          error = "--robot 포트가 잘못됐다: " + *robot;
          return false;
        }
        options.robot_port = static_cast<std::uint16_t>(port);
      }
    }
    options.token = args.get("--token", options.token);
    if (const auto plugins = args.value("--plugins")) {
      options.plugins.clear();
      for (const auto& id : srf::strings::split(*plugins, ',')) {
        if (const auto name = srf::strings::trim(id); !name.empty()) options.plugins.push_back(name);
      }
    }
    for (const auto& list : {args.unknown(), args.positional()}) {
      if (!list.empty()) {
        error = "알 수 없는 인자: " + list.front();
        return false;
      }
    }
  } catch (const std::invalid_argument& exception) {
    error = exception.what();
    return false;
  }
  return true;
}

VizTui::VizTui(VizTuiOptions options, TuiPluginRegistry registry, Context& context)
    : options_(std::move(options)), registry_(std::move(registry)), context_(context) {}

int VizTui::run() {
  Host host(context_);
  std::vector<std::unique_ptr<ITuiPlugin>> plugins;
  for (const auto& id : options_.plugins.empty() ? registry_.ids() : options_.plugins) {
    auto plugin = registry_.create(id);
    if (!plugin) {
      std::string known;
      for (const auto& name : registry_.ids()) {
        known += " " + name;
      }
      std::fprintf(stderr, "[viz-tui] 플러그인 '%s'가 없다 (있는 것:%s)\n", id.c_str(), known.c_str());
      return 1;
    }
    plugin->initialize(host);
    plugins.push_back(std::move(plugin));
  }
  if (host.tabs.empty()) {
    std::fprintf(stderr, "[viz-tui] 탭을 붙인 플러그인이 없다\n");
    return 1;
  }

  auto screen = ftxui::ScreenInteractive::Fullscreen();
  const std::string robot = options_.robot_host + ":" + std::to_string(options_.robot_port);
  auto shell = std::make_shared<Shell>(host, context_, robot, screen.ExitLoopClosure());

  // 구독 콜백은 다른 스레드에서 온다. 화면은 0.1초마다 다시 그려 최신 값을 보여 준다.
  std::atomic<bool> running{true};
  std::thread ticker([&] {
    while (running.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      screen.PostEvent(ftxui::Event::Custom);
    }
  });
  screen.Loop(shell);
  running = false;
  ticker.join();

  host.node().shutdown();  // 플러그인이 노드로 만든 구독·타이머 정리
  for (auto& plugin : plugins) {
    plugin->shutdown();
  }
  return 0;
}

}  // namespace srf::viz_tui
