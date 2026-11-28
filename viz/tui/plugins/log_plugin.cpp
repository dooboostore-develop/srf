// log: rosout 로그를 최근 1000줄까지. 키로 수준을 거른다: d(전부) i(INFO+) w(WARN+) e(ERROR+)
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>

#include <deque>
#include <filesystem>
#include <mutex>

#include "srf/log/log.hpp"
#include "srf/msgs.hpp"
#include "srf/node.hpp"
#include "srf/viz_tui/plugins.hpp"

namespace srf::viz_tui {

namespace {

struct Lines {
  std::mutex mutex;
  std::deque<msgs::Log> logs;
};

class LogTab final : public ftxui::ComponentBase {
 public:
  explicit LogTab(TuiHost& host) {
    host.node().subscribe<msgs::Log>(
        ROSOUT_TOPIC_NAME,
        [lines = lines_](const msgs::Log& log) {
          std::lock_guard<std::mutex> lock(lines->mutex);
          lines->logs.push_back(log);
          if (lines->logs.size() > 1000) {
            lines->logs.pop_front();
          }
        },
        QOS_DEFAULT);
  }

  bool Focusable() const override { return true; }

  bool OnEvent(ftxui::Event event) override {
    for (const auto& [key, level] : {std::pair{'d', 0}, {'i', 20}, {'w', 30}, {'e', 40}}) {
      if (event == ftxui::Event::Character(key)) {
        min_level_ = level;
        return true;
      }
    }
    return false;
  }

  ftxui::Element OnRender() override {
    using namespace ftxui;
    Elements rows;
    {
      std::lock_guard<std::mutex> lock(lines_->mutex);
      for (const auto& log : lines_->logs) {
        if (log.level < min_level_) {
          continue;
        }
        const Color tone = log.level >= 40   ? Color(Color::Red)
                           : log.level >= 30 ? Color(Color::Yellow)
                           : log.level >= 20 ? Color(Color::Default)
                                             : Color(Color::GrayDark);
        char stamp[24];
        std::snprintf(stamp, sizeof(stamp), "%.3f", log.stamp);
        rows.push_back(hbox({
            text(std::string(" ") + stamp + " ") | dim,
            text(std::string(log_level_name(static_cast<LogLevel>(log.level))).substr(0, 5)) | color(tone) |
                size(WIDTH, EQUAL, 6),
            text(log.name + " ") | color(Color::Cyan),
            text(log.msg) | color(tone) | flex,
            text(" " + std::filesystem::path(log.file).filename().string() + ":" + std::to_string(log.line) + " ") |
                dim,
        }));
      }
    }
    if (rows.empty()) {
      rows.push_back(text(" 로그가 없다") | dim);
    }
    rows.back() |= focus;  // 항상 마지막 줄이 보이게
    static constexpr const char* kNames[] = {"전부", "", "INFO+", "WARN+", "ERROR+"};
    return vbox({
        hbox({text(" rosout ") | bold, text(std::string("· ") + kNames[min_level_ / 10] + " · d/i/w/e로 거르기") | dim}),
        separator(),
        vbox(std::move(rows)) | yframe | flex,
    });
  }

 private:
  std::shared_ptr<Lines> lines_ = std::make_shared<Lines>();
  int min_level_ = 0;
};

class LogPlugin final : public TuiPlugin {
 public:
  LogPlugin() : TuiPlugin({"log", "로그"}) {}
  void initialize(TuiHost& host) override { host.add_tab("로그", std::make_shared<LogTab>(host)); }
};

}  // namespace

std::unique_ptr<ITuiPlugin> make_log_plugin() { return std::make_unique<LogPlugin>(); }

}  // namespace srf::viz_tui
