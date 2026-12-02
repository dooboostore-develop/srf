// resources: 이 장비의 CPU · RAM · swap · GPU · 온도 (ResourceMonitor 노드가 diagnostics 로 낸다). 최근 60초는 블록 그래프로.
#include <ftxui/component/component.hpp>
#include <ftxui/dom/elements.hpp>

#include <algorithm>
#include <chrono>
#include <deque>
#include <mutex>
#include <optional>

#include "srf/msgs.hpp"
#include "srf/node.hpp"
#include "srf/nodes/resource_monitor.hpp"
#include "srf/viz_tui/plugins.hpp"

namespace srf::viz_tui {

namespace {

using Clock = std::chrono::steady_clock;
constexpr std::size_t kHistory = 60;

// 구독 콜백(다른 스레드)과 화면이 같이 본다.
struct State {
  std::mutex mutex;
  std::optional<nodes::ResourceSample> latest;
  std::deque<double> cpu, mem;
  Clock::time_point at{};
};

ftxui::Color tone(double percent) {
  return percent >= 90 ? ftxui::Color(ftxui::Color::Red) : percent >= 70 ? ftxui::Color(ftxui::Color::Yellow) : ftxui::Color(ftxui::Color::Green);
}

std::string blocks(const std::deque<double>& values) {
  static const char* kBlocks[] = {"▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
  std::string out;
  for (const double v : values) out += kBlocks[std::clamp(static_cast<int>(v / 100.0 * 7.999), 0, 7)];
  return out;
}

std::string number(double value, const char* format = "%.0f") {
  char text[32];
  std::snprintf(text, sizeof(text), format, value);
  return text;
}

ftxui::Element row(const std::string& label, double percent, const std::string& value) {
  using namespace ftxui;
  return hbox({text(" " + label) | size(WIDTH, EQUAL, 7), gauge(static_cast<float>(std::clamp(percent, 0.0, 100.0) / 100.0)) | color(tone(percent)) | flex,
               text(" " + value) | size(WIDTH, EQUAL, 26)});
}

class ResourcesTab final : public ftxui::ComponentBase {
 public:
  explicit ResourcesTab(TuiHost& host) {
    host.node().subscribe<msgs::DiagnosticArray>(
        "diagnostics",
        [state = state_](const msgs::DiagnosticArray& array) {
          const auto sample = nodes::parse_resources(array);
          if (!sample) return;  // 다른 노드의 diagnostics
          std::lock_guard<std::mutex> lock(state->mutex);
          state->latest = *sample;
          state->at = Clock::now();
          const auto push = [](std::deque<double>& list, double v) {
            if (v < 0) return;
            list.push_back(v);
            if (list.size() > kHistory) list.pop_front();
          };
          push(state->cpu, sample->cpu);
          push(state->mem, sample->mem_percent);
        },
        QOS_DEFAULT);
  }

  ftxui::Element OnRender() override {
    using namespace ftxui;
    std::optional<nodes::ResourceSample> s;
    std::deque<double> cpu, mem;
    bool stale = false;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      s = state_->latest;
      cpu = state_->cpu;
      mem = state_->mem;
      stale = Clock::now() - state_->at > std::chrono::seconds(4);
    }
    if (!s) return text(" Resources 없음 (로봇에 resource_monitor 노드가 없거나 아직 안 왔다)") | dim;

    Elements rows;
    rows.push_back(hbox({text(" " + s->host + " ") | bold, text(s->message) | color(stale ? Color(Color::Red) : s->level >= 1 ? Color(Color::Yellow) : Color(Color::Green)),
                         text(stale ? "  끊김" : "") | color(Color::Red)}));
    rows.push_back(separator());
    if (s->cpu >= 0) rows.push_back(row("CPU", s->cpu, number(s->cpu) + " %"));
    if (!s->cores.empty()) {
      std::deque<double> cores(s->cores.begin(), s->cores.end());
      rows.push_back(hbox({text(" 코어") | size(WIDTH, EQUAL, 7), text(blocks(cores)) | color(tone(s->cpu)), text("  " + std::to_string(s->cores.size()) + "개") | dim}));
    }
    if (s->mem_percent >= 0) rows.push_back(row("RAM", s->mem_percent, number(s->mem_used_mb) + " / " + number(s->mem_total_mb) + " MB"));
    if (s->swap_total_mb > 0) rows.push_back(row("Swap", 100.0 * s->swap_used_mb / s->swap_total_mb, number(s->swap_used_mb) + " / " + number(s->swap_total_mb) + " MB"));
    if (s->has_gpu && s->gpu_percent >= 0) {
      rows.push_back(row("GPU", s->gpu_percent, number(s->gpu_percent) + " % · " + number(s->gpu_temperature) + "°C"));
      if (s->gpu_mem_total_mb > 0) rows.push_back(row("VRAM", 100.0 * s->gpu_mem_used_mb / s->gpu_mem_total_mb, number(s->gpu_mem_used_mb) + " / " + number(s->gpu_mem_total_mb) + " MB"));
    }
    rows.push_back(separator());
    rows.push_back(hbox({text(" CPU 최근 60초 ") | dim, text(blocks(cpu)) | color(Color::Green)}));
    rows.push_back(hbox({text(" RAM 최근 60초 ") | dim, text(blocks(mem)) | color(Color::Yellow)}));
    std::string detail;
    if (s->temperature >= 0) detail += " 온도 " + number(s->temperature, "%.1f") + "°C";
    if (s->process_cpu >= 0) detail += " · 이 프로세스 CPU " + number(s->process_cpu, "%.1f") + "% (코어 1개=100)";
    if (s->process_rss_mb >= 0) detail += " · RSS " + number(s->process_rss_mb) + " MB";
    if (!s->load_avg.empty()) detail += " · load " + s->load_avg;
    if (s->has_gpu) detail += " · " + s->gpu_name;
    rows.push_back(text(detail) | dim);
    return vbox(std::move(rows));
  }

 private:
  std::shared_ptr<State> state_ = std::make_shared<State>();
};

class ResourcesPlugin final : public TuiPlugin {
 public:
  ResourcesPlugin() : TuiPlugin({"resources", "자원"}) {}
  void initialize(TuiHost& host) override { host.add_tab("자원", std::make_shared<ResourcesTab>(host)); }
};

}  // namespace

std::unique_ptr<ITuiPlugin> make_resources_plugin() { return std::make_unique<ResourcesPlugin>(); }

}  // namespace srf::viz_tui
