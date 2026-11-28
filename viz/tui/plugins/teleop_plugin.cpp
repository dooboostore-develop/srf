// teleop: 키보드 주행. viz/qt 텔레옵과 같이 cmd_vel_teleop(twist_mux teleop 우선순위)로 0.1초마다 보낸다.
//   w/s 전진·후진 속도 ± · a/d 회전 ± · 스페이스 정지
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>

#include <atomic>
#include <cmath>

#include "srf/msgs.hpp"
#include "srf/node.hpp"
#include "srf/viz_tui/plugins.hpp"

namespace srf::viz_tui {

namespace {

constexpr double kLinearStep = 0.05;   // m/s
constexpr double kAngularStep = 0.2;   // rad/s
constexpr double kLinearMax = 0.5;
constexpr double kAngularMax = 2.0;

// 타이머(실행기 스레드)와 키 입력(화면 스레드)이 같이 쓴다.
struct Command {
  std::atomic<double> linear{0.0};
  std::atomic<double> angular{0.0};
  std::atomic<bool> moving{false};  // 0이 되면 정지 명령을 한 번 보내고 멈춘다
};

class TeleopTab final : public ftxui::ComponentBase {
 public:
  explicit TeleopTab(TuiHost& host) {
    host.node().create_timer(0.1, [command = command_, &node = host.node()] {
      const double linear = command->linear.load();
      const double angular = command->angular.load();
      const bool moving = linear != 0.0 || angular != 0.0;
      if (!moving && !command->moving.exchange(false)) {
        return;
      }
      command->moving = moving;
      msgs::Twist twist;
      twist.linear.x = linear;
      twist.angular.z = angular;
      node.publish("cmd_vel_teleop", twist, QOS_COMMAND);
    });
  }

  bool Focusable() const override { return true; }

  bool OnEvent(ftxui::Event event) override {
    const auto step = [](std::atomic<double>& value, double delta, double limit) {
      const double next = std::clamp(std::round((value.load() + delta) * 100.0) / 100.0, -limit, limit);
      value = next;
    };
    if (event == ftxui::Event::Character('w') || event == ftxui::Event::ArrowUp) {
      step(command_->linear, kLinearStep, kLinearMax);
    } else if (event == ftxui::Event::Character('s') || event == ftxui::Event::ArrowDown) {
      step(command_->linear, -kLinearStep, kLinearMax);
    } else if (event == ftxui::Event::Character('a') || event == ftxui::Event::ArrowLeft) {
      step(command_->angular, kAngularStep, kAngularMax);
    } else if (event == ftxui::Event::Character('d') || event == ftxui::Event::ArrowRight) {
      step(command_->angular, -kAngularStep, kAngularMax);
    } else if (event == ftxui::Event::Character(' ') || event == ftxui::Event::Character('x')) {
      command_->linear = 0.0;
      command_->angular = 0.0;
    } else {
      return false;
    }
    return true;
  }

  ftxui::Element OnRender() override {
    using namespace ftxui;
    const double linear = command_->linear.load();
    const double angular = command_->angular.load();
    const auto bar = [](double value, double limit) {
      return gauge(static_cast<float>(std::abs(value) / limit)) | color(value >= 0 ? Color::Green : Color::Yellow);
    };
    char line[64];
    std::snprintf(line, sizeof(line), "%+.2f m/s", linear);
    const std::string linear_text = line;
    std::snprintf(line, sizeof(line), "%+.2f rad/s", angular);
    const std::string angular_text = line;
    const bool moving = linear != 0.0 || angular != 0.0;
    return vbox({
               text(" 키보드 주행 → cmd_vel_teleop") | bold,
               text(" w/s(↑↓) 속도 · a/d(←→) 회전 · 스페이스 정지") | dim,
               separator(),
               hbox({text(" 전진 ") , text(linear_text) | size(WIDTH, EQUAL, 14), bar(linear, kLinearMax) | flex}),
               hbox({text(" 회전 "), text(angular_text) | size(WIDTH, EQUAL, 14), bar(angular, kAngularMax) | flex}),
               separator(),
               text(moving ? " ▶ 보내는 중 (0.1초마다)" : " ■ 정지") | color(moving ? Color::Green : Color::GrayDark),
           }) |
           (Focused() ? border : borderLight);
  }

 private:
  std::shared_ptr<Command> command_ = std::make_shared<Command>();
};

class TeleopPlugin final : public TuiPlugin {
 public:
  TeleopPlugin() : TuiPlugin({"teleop", "주행"}) {}
  void initialize(TuiHost& host) override { host.add_tab("주행", std::make_shared<TeleopTab>(host)); }
};

}  // namespace

std::unique_ptr<ITuiPlugin> make_teleop_plugin() { return std::make_unique<TeleopPlugin>(); }

}  // namespace srf::viz_tui
